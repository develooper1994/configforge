/*
 * bencode.c - Bencode, BitTorrent's encoding (BEP 3): the reader and the codec's
 * table; the writer is bencode_emit.c. C89.
 *
 * An integer is `i`, its digits and `e`; a byte string its length, `:` and its bytes;
 * a list `l`, its items and `e`; a dictionary `d`, a string and a value for each
 * member and `e` (D-142). The format has no text, only bytes: a string is read as text
 * where it is UTF-8 and refused where it is not. A number is written in one way alone,
 * so -0 and a leading zero are refused. The keys of a dictionary should be in order;
 * those of real files are not always, and are read as they stand. A later duplicate
 * wins.
 *
 * Every value is placed by the byte it starts at, "<name>, byte <n>", counted from 0.
 * Strings and keys are slices of the document. The containers that are open are held
 * in a table and not on the call stack.
 */

#include "bencode_internal.h"
#include "codecs_internal.h"
#include "digits_internal.h"
#include "binscan_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "window_internal.h"

#include <stddef.h>

#if CF_WITH_BENCODE

typedef struct be_scan {
    cfi_bin  b;
    int      depth; /* of `array`, -1 before the top */
    cf_bool* array; /* whether the container of that depth is a list */
    cf_bool  own[CF_MAX_DEPTH];
} be_scan;

static size_t be_at(const be_scan* s) {
    return cfi_view_at(&s->b.v);
}

/* The digits of a number, the first of which is `c`, up to a byte that is none: that
   byte in `c`, all of them read past. */
static cf_bool be_digits(be_scan* s, size_t start, unsigned* c, cf_u64* n) {
    cf_bool more = CF_TRUE;

    *n = 0u;
    while (more != CF_FALSE) {
        if (!digits_put(n, *c - (unsigned)'0', 10u)) {
            return cfi_bin_fail(&s->b, start, CF_REASON_NUMBER_RANGE,
                                "a number past 64 bits");
        }
        if (!cfi_bin_next(&s->b, start, c)) {
            return CF_FALSE;
        }
        more = (cf_is_digit((int)*c) != 0) ? CF_TRUE : CF_FALSE;
        if ((more != CF_FALSE) && (*n == 0u)) {
            return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX,
                                "a number that is not canonical, with a leading zero");
        }
    }
    return CF_TRUE;
}

/* i<digits>e, its `i` read. */
static cf_bool be_int(be_scan* s, size_t start, const char* name, size_t nlen) {
    const cf_u64 most  = ~(cf_u64)0 >> 1;
    cf_u64       n     = 0u;
    cf_bool      minus = CF_FALSE;
    unsigned     c     = 0u;
    cf_value     v;

    if (!cfi_bin_next(&s->b, start, &c)) {
        return CF_FALSE;
    }
    if (c == (unsigned)'-') {
        minus = CF_TRUE;
        if (!cfi_bin_next(&s->b, start, &c)) {
            return CF_FALSE;
        }
    }
    if (!cf_is_digit((int)c)) {
        return cfi_bin_marker(&s->b, start, "an integer without digits, but with",
                              (char)(unsigned char)c);
    }
    if (!be_digits(s, start, &c, &n)) {
        return CF_FALSE;
    }
    if (c != (unsigned)'e') {
        return cfi_bin_marker(&s->b, start, "an integer that ends with",
                              (char)(unsigned char)c);
    }
    if ((minus != CF_FALSE) && (n == 0u)) {
        return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX,
                            "a number that is not canonical, a negative zero");
    }
    if (n > (most + ((minus != CF_FALSE) ? 1u : 0u))) {
        return cfi_bin_fail(&s->b, start, CF_REASON_NUMBER_RANGE,
                            "an integer past 64 bits signed, which a configuration "
                            "does not hold");
    }
    if (minus != CF_FALSE) {
        cf_value_int(&v, -(cf_i64)(n - 1u) - 1);
    } else {
        cf_value_int(&v, (cf_i64)n);
    }
    return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
}

/* <length>:<bytes>, the length's first digit read as `c`. */
static cf_bool be_text(be_scan* s, size_t start, unsigned c, cfi_gather* g,
                       cf_bool kept, const char** p, size_t* len) {
    cf_u64   n    = 0u;
    unsigned last = c;

    if (!be_digits(s, start, &last, &n)) {
        return CF_FALSE;
    }
    if (last != (unsigned)':') {
        return cfi_bin_marker(&s->b, start, "a string's length that ends with",
                              (char)(unsigned char)last);
    }
    return cfi_bin_text(&s->b, start, n, g, kept, p, len);
}

/* A container opens, its letter read. */
static cf_bool be_open(be_scan* s, size_t start, cf_bool array, const char* name,
                       size_t nlen) {
    const cf_doc_sink* out = s->b.out;
    cf_bool            opened;

    if ((s->depth + 1) >= s->b.most) {
        return cfi_bin_deep(&s->b, start);
    }
    opened = (array != CF_FALSE) ? out->begin_array(out->ctx, name, nlen)
                                 : out->begin_table(out->ctx, name, nlen);
    if (!opened) {
        return cfi_bin_refused(&s->b, start, name, nlen);
    }
    ++s->depth;
    s->array[s->depth] = array;
    return CF_TRUE;
}

/* The value that begins with `c`, read. */
static cf_bool be_value(be_scan* s, size_t start, unsigned c, const char* name,
                        size_t nlen) {
    const char* p   = NULL;
    size_t      len = 0;
    cf_value    v;

    if (c == (unsigned)'i') {
        return be_int(s, start, name, nlen);
    }
    if ((c == (unsigned)'l') || (c == (unsigned)'d')) {
        return be_open(s, start, (c == (unsigned)'l') ? CF_TRUE : CF_FALSE, name, nlen);
    }
    if (!cf_is_digit((int)c)) {
        return cfi_bin_marker(&s->b, start, "a value that begins with",
                              (char)(unsigned char)c);
    }
    if (!be_text(s, start, c, &s->b.text, CF_FALSE, &p, &len)) {
        return CF_FALSE;
    }
    cf_value_text(&v, p, len);
    return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
}

/* The next item of the container that is open, or its end. */
static cf_bool be_item(be_scan* s) {
    const char* key   = NULL;
    size_t      klen  = 0;
    size_t      start = be_at(s);
    unsigned    c     = 0u;

    if (!cfi_bin_next(&s->b, start, &c)) {
        return CF_FALSE;
    }
    if (c == (unsigned)'e') {
        --s->depth;
        return (s->b.out->end(s->b.out->ctx)) ? CF_TRUE : cfi_bin_unrecorded(&s->b);
    }
    if (s->array[s->depth] == CF_FALSE) {
        if (!cf_is_digit((int)c)) {
            return cfi_bin_marker(
                &s->b, start, "a dictionary's key is a string, and this begins with",
                (char)(unsigned char)c);
        }
        if (!be_text(s, start, c, &s->b.key, CF_TRUE, &key, &klen)) {
            return CF_FALSE;
        }
        start = be_at(s);
        if (!cfi_bin_next(&s->b, start, &c)) {
            return CF_FALSE;
        }
        if (c == (unsigned)'e') {
            return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX,
                                "a dictionary with a key and no value");
        }
    }
    return be_value(s, start, c, key, klen);
}

/* The document, its bytes at the cursor: a dictionary. */
static cf_bool be_document(be_scan* s) {
    s->depth = -1;
    s->array = (cf_bool*)cfi_bin_room(&s->b, s->own, sizeof *s->array);
    if (s->array == NULL) {
        return CF_FALSE;
    }
    if (!cfi_view_has(&s->b.v, 1u)) {
        if (!cfi_view_ended(&s->b.v)) {
            return CF_FALSE;
        }
        (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                           "%s: the document is empty", s->b.name);
        cf_error_place_at(s->b.err, CF_REASON_EMPTY, 0, 0, 0);
        return CF_FALSE;
    }
    if (*s->b.v.p != (unsigned char)'d') {
        (void)cfi_bin_marker(
            &s->b, 0u,
            "a configuration is a dictionary at the top, and this begins with",
            (char)*s->b.v.p);
        cf_error_place_at(s->b.err, CF_REASON_TOP_LEVEL, 0, 0, 0);
        return CF_FALSE;
    }
    s->b.v.p = &s->b.v.p[1];
    if (!be_open(s, 0u, CF_FALSE, NULL, 0u)) {
        return CF_FALSE;
    }
    while (s->depth >= 0) {
        if (!be_item(s)) {
            return CF_FALSE;
        }
    }
    return cfi_bin_end(&s->b);
}

static cf_bool be_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    be_scan s;

    cfi_bin_blob(&s.b, in, out, "Bencode", "<bencode>", err);
    return be_document(&s);
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool be_decode_stream(const cf_codec* self, cf_feed* in,
                                const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    be_scan    s;

    (void)self;
    if (!cfi_bin_feed(&s.b, &w, in, out, "Bencode", err)) {
        return CF_FALSE;
    }
    return be_document(&s);
}
#define BE_STREAM be_decode_stream
#else
#define BE_STREAM NULL
#endif

#if CF_WITH_EMIT
const cf_codec cf_codec_bencode = {sizeof(cf_codec),
                                   "bencode",
                                   ".torrent;.bencode",
                                   CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_ARRAYS |
                                       CF_CODEC_BINARY,
                                   be_decode,
                                   cfi_bencode_encoder,
                                   sizeof(be_enc),
                                   NULL,
                                   NULL,
                                   BE_STREAM,
                                   NULL};
#else
const cf_codec cf_codec_bencode = {sizeof(cf_codec),
                                   "bencode",
                                   ".torrent;.bencode",
                                   CF_CODEC_READ | CF_CODEC_ARRAYS | CF_CODEC_BINARY,
                                   be_decode,
                                   NULL,
                                   0,
                                   NULL,
                                   NULL,
                                   BE_STREAM,
                                   NULL};
#endif

#endif /* CF_WITH_BENCODE */
