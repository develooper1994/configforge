/*
 * bson.c - BSON 1.1 (bsonspec.org), read; bson_emit.c writes it. C89.
 *
 * The JSON data model in binary, as MessagePack's (D-141, D-142): documents, arrays,
 * strings, int32 and int64, doubles, booleans and null. A document says its length
 * first and ends with a zero byte, and both have to agree; an array is a document
 * whose names are "0", "1" and so on, and has to be. What a configuration has no type
 * for - an ObjectId, a regular expression, a byte string - is refused by its name,
 * never read as something else. Infinity and NaN are text, typed by the contract
 * (D-62). A later duplicate name wins.
 *
 * Every value is placed by the byte its element starts at, "<name>, byte <n>",
 * counted from 0. Strings and names are slices of the document.
 *
 * The documents that are open are held in a table and not on the call stack: each
 * needs its end and, for an array, its next name. A document shorter than its first
 * four bytes say is refused there, with both numbers, when its bytes run out: a stream
 * cannot know it before, and a document in memory is read the same way.
 */

#include "codecs_internal.h"
#include "binscan_internal.h"
#include "bson_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "window_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_BSON

#define BS_LENGTH_MAX 0x7FFFFFFFu
#define BS_NO_ARRAY 0xFFFFFFFFu

/* An open document: where its closing zero is, and an array's next name. */
typedef struct bs_level {
    size_t last;
    cf_u32 index; /* BS_NO_ARRAY for a table */
} bs_level;

typedef struct bs_scan {
    cfi_bin   b;
    int       depth; /* of `level`, -1 before the top */
    bs_level* level; /* b.most of them, the sink's */
} bs_scan;

static size_t bs_at(const bs_scan* s) {
    return cfi_view_at(&s->b.v);
}

/* What an element type a configuration has no value for is. */
static const char* bs_kind(unsigned type) {
    static const struct {
        unsigned    type;
        const char* what;
    } kinds[] = {
        {0x05u, "a byte string, which a configuration has no type for"},
        {0x06u, "undefined, which a configuration has no type for"},
        {0x07u, "an ObjectId, which a configuration has no type for"},
        {0x0Bu, "a regular expression, which a configuration has no type for"},
        {0x0Cu, "a DBPointer, which a configuration has no type for"},
        {0x0Du, "JavaScript, which a configuration has no type for"},
        {0x0Eu, "a symbol, which a configuration has no type for"},
        {0x0Fu, "JavaScript with a scope, which a configuration has no type for"},
        {0x11u, "a timestamp, which a configuration has no type for"},
        {0x13u, "a Decimal128, which a configuration has no type for"},
        {0x7Fu, "a max key, which a configuration has no type for"},
        {0xFFu, "a min key, which a configuration has no type for"}};
    size_t i;

    for (i = 0; i < (sizeof(kinds) / sizeof(kinds[0])); ++i) {
        if (kinds[i].type == type) {
            return kinds[i].what;
        }
    }
    return NULL;
}

/* A number that is not one: "a <what> of <n>". */
static cf_bool bs_wrong(bs_scan* s, size_t start, const char* what, cf_i64 n) {
    (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name, "%s, byte %zu: %s %I",
                       s->b.name, start, what, n);
    cf_error_place_at(s->b.err, CF_REASON_SYNTAX, 0, 0, start);
    return CF_FALSE;
}

/* Whether `n` more bytes lie before the closing zero of the document that is open,
   and, up to a window of them, are there. */
static cf_bool bs_need(bs_scan* s, size_t start, size_t n) {
    if (n > (s->level[s->depth].last - bs_at(s))) {
        return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX,
                            "the element is longer than its document");
    }
    if ((n <= (size_t)CF_STREAM_WINDOW) && !cfi_view_has(&s->b.v, n)) {
        return cfi_bin_fail(&s->b, start, CF_REASON_TRUNCATED,
                            "the document ends inside an element");
    }
    return CF_TRUE;
}

/* The next n bytes, at most 8 and there, little-endian. */
static cf_u64 bs_take(bs_scan* s, size_t n) {
    cf_u64 v = 0u;
    size_t i = n;

    if (cfi_view_left(&s->b.v) >= 8u) {
        v = cfi_little_at(s->b.v.p) & (~(cf_u64)0 >> (64u - (8u * n)));
        i = 0u;
    }
    while (i > 0u) {
        --i;
        v = (v << 8) | (cf_u64)s->b.v.p[i];
    }
    s->b.v.p = &s->b.v.p[n];
    return v;
}

/* Two's complement of 32 bits, without a conversion past the signed range. */
static cf_i64 bs_signed32(cf_u64 v) {
    return ((v >> 31) != 0u) ? ((cf_i64)v - 2147483647 - 2147483647 - 2) : (cf_i64)v;
}

/* An element's name into the key, up to its zero byte: a slice of the document, or
   gathered from a stream. */
static cf_bool bs_name(bs_scan* s, size_t start, const char** key, size_t* klen) {
    const size_t limit = s->level[s->depth].last;
    size_t       have  = 0;

    for (;;) {
        size_t      left = limit - bs_at(s);
        const char* p;
        const char* zero;

        if (left == 0u) {
            return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX,
                                "the element's name has no end in its document");
        }
        if (!cfi_view_has(&s->b.v, 1u)) {
            return cfi_bin_fail(&s->b, start, CF_REASON_TRUNCATED,
                                "the document ends inside an element");
        }
        if (left > cfi_view_left(&s->b.v)) {
            left = cfi_view_left(&s->b.v);
        }
        p    = (const char*)s->b.v.p;
        zero = (const char*)memchr(p, 0, left);
        if (zero != NULL) {
            left = (size_t)(zero - p);
        }
        if (cfi_streamed(s->b.v.w) != CF_FALSE) {
            cf_bool full = CF_FALSE;

            have += cfi_view_gather(&s->b.v, s->b.out, &s->b.key, have, (cf_u64)left,
                                    &full);
            if (full != CF_FALSE) {
                return cf_error_set(s->b.err, CF_E_MEMORY, NULL, s->b.name,
                                    "no room to decode a BSON name");
            }
            *key = s->b.key.p;
        } else {
            *key     = p;
            have     = left;
            s->b.v.p = &s->b.v.p[left];
        }
        if (zero != NULL) {
            /* The zero byte: in hand, or asked for again after the gathering. */
            if (!cfi_view_has(&s->b.v, 1u)) {
                return cfi_bin_fail(&s->b, start, CF_REASON_TRUNCATED,
                                    "the document ends inside an element");
            }
            s->b.v.p = &s->b.v.p[1];
            *klen    = have;
            return cf_text_is_utf8(*key, have)
                       ? CF_TRUE
                       : cfi_bin_fail(&s->b, start, CF_REASON_UTF8,
                                      "a name that is not UTF-8");
        }
    }
}

/* An array's element has its place for a name. */
static cf_bool bs_index(bs_scan* s, size_t start, const char* key, size_t klen) {
    bs_level* l = &s->level[s->depth];
    char      want[24];

    if ((klen <= 8u) && (klen != 0u) && ((key[0] != '0') || (klen == 1u))) {
        cf_u32  n  = 0u;
        cf_bool is = CF_TRUE; /* digits and no other */
        size_t  i;

        for (i = 0u; i < klen; ++i) {
            const cf_u32 d = (cf_u32)(unsigned char)key[i] - (cf_u32)'0';

            if (d > 9u) {
                is = CF_FALSE;
            }
            n = (n * 10u) + (d & 15u);
        }
        if ((is != CF_FALSE) && (n == l->index)) {
            ++l->index;
            return CF_TRUE;
        }
    }
    (void)cf_u64_to_text((cf_u64)l->index, want, sizeof want);
    if ((strlen(want) != klen) || (memcmp(want, key, klen) != 0)) {
        (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                           "%s, byte %zu: an array element named '%S', expected %s",
                           s->b.name, start, key, klen, want);
        cf_error_place_at(s->b.err, CF_REASON_SYNTAX, 0, 0, start);
        return CF_FALSE;
    }
    ++l->index;
    return CF_TRUE;
}

static cf_bool bs_string(bs_scan* s, size_t start, const char* name, size_t nlen) {
    const char* p   = NULL;
    size_t      len = 0;
    cf_u64      n;
    cf_value    v;

    if (!bs_need(s, start, 4u)) {
        return CF_FALSE;
    }
    n = bs_take(s, 4u);
    if ((n == 0u) || (n > (cf_u64)BS_LENGTH_MAX)) {
        return bs_wrong(s, start, "a string of length", bs_signed32(n));
    }
    if (!bs_need(s, start, (size_t)n) ||
        !cfi_bin_text(&s->b, start, n - 1u, &s->b.text,
                      (n > (cf_u64)CF_STREAM_WINDOW) ? CF_TRUE : CF_FALSE, &p, &len) ||
        !bs_need(s, start, 1u)) {
        return CF_FALSE;
    }
    if (bs_take(s, 1u) != 0u) {
        return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX,
                            "a string that does not end where its length says");
    }
    cf_value_text(&v, p, len);
    return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
}

/* A document or an array opens. That the top's bytes are fewer than its length says
   is found at their end, as a stream finds it. */
static cf_bool bs_enter(bs_scan* s, size_t start, cf_bool array, const char* name,
                        size_t nlen) {
    const cf_doc_sink* out = s->b.out;
    const size_t       at  = bs_at(s);
    cf_u64             n;
    cf_bool            opened;

    if (s->depth >= 0) {
        if (!bs_need(s, start, 4u)) {
            return CF_FALSE;
        }
    } else if (!cfi_view_has(&s->b.v, 4u)) {
        return cfi_bin_fail(&s->b, start, CF_REASON_TRUNCATED,
                            "the document ends inside its length");
    } else {
        /* the top's length is there */
    }
    n = bs_take(s, 4u);
    if ((n < 5u) || (n > (cf_u64)BS_LENGTH_MAX)) {
        return bs_wrong(s, start, "a document of length", bs_signed32(n));
    }
    if ((s->depth >= 0) && ((n - 4u) > (cf_u64)(s->level[s->depth].last - bs_at(s)))) {
        return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX,
                            "the element is longer than its document");
    }
    if ((s->depth + 1) >= s->b.most) {
        return cfi_bin_deep(&s->b, start);
    }
    opened = array ? out->begin_array(out->ctx, name, nlen)
                   : out->begin_table(out->ctx, name, nlen);
    if (!opened) {
        return cfi_bin_refused(&s->b, start, name, nlen);
    }
    ++s->depth;
    s->level[s->depth].last  = at + ((size_t)n - 1u);
    s->level[s->depth].index = (array != CF_FALSE) ? 0u : (cf_u32)BS_NO_ARRAY;
    return CF_TRUE;
}

/* The value of an element of `type`, its name read. */
static cf_bool bs_value(bs_scan* s, size_t start, unsigned type, const char* name,
                        size_t nlen) {
    const char* what;
    cf_u64      n;
    cf_value    v;

    switch (type) {
    case 0x01u:
        if (!bs_need(s, start, 8u)) {
            return CF_FALSE;
        }
        n = bs_take(s, 8u);
#if CF_WITH_REAL
        return cfi_bin_bits(&s->b, start, n, name, nlen);
#else
        (void)n;
        return cfi_bin_fail(&s->b, start, CF_REASON_UNSUPPORTED,
                            "this build has no floating point support");
#endif
    case 0x02u:
        return bs_string(s, start, name, nlen);
    case 0x03u:
    case 0x04u:
        return bs_enter(s, start, (type == 0x04u) ? CF_TRUE : CF_FALSE, name, nlen);
    case 0x08u:
        if (!bs_need(s, start, 1u)) {
            return CF_FALSE;
        }
        n = bs_take(s, 1u);
        if (n > 1u) {
            return bs_wrong(s, start, "a boolean of", (cf_i64)n);
        }
        cf_value_bool(&v, (n != 0u) ? CF_TRUE : CF_FALSE);
        break;
    case 0x09u: {
        cf_i64 ms;
        cf_i64 part;

        if (!bs_need(s, start, 8u)) {
            return CF_FALSE;
        }
        n    = bs_take(s, 8u);
        ms   = ((n >> 63) != 0u) ? (-(cf_i64)(~n) - 1) : (cf_i64)n;
        part = ms % 1000;
        if (part < 0) {
            part += 1000;
        }
        return cfi_bin_datetime(&s->b, start, (ms / 1000) - (((ms % 1000) < 0) ? 1 : 0),
                                (cf_u32)part * 1000000u, name, nlen);
    }
    case 0x0Au:
        cf_value_null(&v);
        break;
    case 0x10u:
        if (!bs_need(s, start, 4u)) {
            return CF_FALSE;
        }
        cf_value_int(&v, bs_signed32(bs_take(s, 4u)));
        break;
    case 0x12u:
        if (!bs_need(s, start, 8u)) {
            return CF_FALSE;
        }
        n = bs_take(s, 8u);
        cf_value_int(&v, ((n >> 63) != 0u) ? (-(cf_i64)(~n) - 1) : (cf_i64)n);
        break;
    default:
        what = bs_kind(type);
        if (what == NULL) {
            return bs_wrong(s, start, "an unknown element type", (cf_i64)type);
        }
        return cfi_bin_fail(&s->b, start, CF_REASON_UNSUPPORTED, what);
    }
    return cfi_bin_give(&s->b, start, name, nlen, &v, CF_FALSE);
}

/* The elements, to the closing zero of the top. */
static cf_bool bs_elements(bs_scan* s) {
    while (s->depth >= 0) {
        const bs_level* l     = &s->level[s->depth];
        const size_t    start = bs_at(s);
        const char*     key   = "";
        size_t          klen  = 0;
        unsigned        type;

        if (!cfi_view_has(&s->b.v, 1u)) {
            return cfi_bin_fail(&s->b, start, CF_REASON_TRUNCATED,
                                "the document ends before its closing zero");
        }
        type = (unsigned)bs_take(s, 1u);
        if ((type == 0u) != (start == l->last)) {
            return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX,
                                "a document that does not end where its length says");
        }
        if (type == 0u) {
            --s->depth;
            if (!s->b.out->end(s->b.out->ctx)) {
                return cfi_bin_unrecorded(&s->b);
            }
            continue;
        }
        if (!bs_name(s, start, &key, &klen)) {
            return CF_FALSE;
        }
        if (l->index != (cf_u32)BS_NO_ARRAY) {
            if (!bs_index(s, start, key, klen)) {
                return CF_FALSE;
            }
            key  = NULL;
            klen = 0;
        }
        if (!bs_value(s, start, type, key, klen)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The document, its bytes at the cursor. */
static cf_bool bs_document(bs_scan* s) {
    s->depth = -1;
    s->level = (bs_level*)cfi_bin_levels(&s->b, sizeof *s->level);
    if (s->level == NULL) {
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
    if (!bs_enter(s, 0u, CF_FALSE, NULL, 0u)) {
        return CF_FALSE;
    }
    if (!bs_elements(s)) {
        /* The bytes ran out: the length at the start is what was wrong. */
        const size_t said = s->level[0].last + 1u;

        return ((s->b.v.cut != CF_FALSE) && (said > s->b.v.total))
                   ? cfi_bin_over(&s->b, 0u, (cf_u64)said, "bytes", s->b.v.total)
                   : CF_FALSE;
    }
    return cfi_bin_end(&s->b);
}

static cf_bool bs_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    bs_scan s;

    cfi_bin_blob(&s.b, in, out, "BSON", "<bson>", err);
    return bs_document(&s);
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool bs_decode_stream(const cf_codec* self, cf_feed* in,
                                const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    bs_scan    s;

    (void)self;
    if (!cfi_bin_feed(&s.b, &w, in, out, "BSON", err)) {
        return CF_FALSE;
    }
    return bs_document(&s);
}
#define BS_STREAM bs_decode_stream
#else
#define BS_STREAM NULL
#endif

#if CF_WITH_EMIT

cf_bool cfi_bson_decode_writeback(const cf_blob* in, const cf_doc_sink* out,
                                  cf_error* err) {
    bs_scan s;

    cfi_bin_blob(&s.b, in, out, "BSON", "<bson>", err);
    s.b.writeback = CF_TRUE;
    return bs_document(&s);
}

const cf_codec cf_codec_bson = {sizeof(cf_codec),
                                "bson",
                                ".bson",
                                CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                    CF_CODEC_ARRAYS | CF_CODEC_BINARY,
                                bs_decode,
                                cfi_bson_encoder,
                                sizeof(bs_enc),
                                NULL,
                                NULL,
                                BS_STREAM,
                                NULL};

#else /* !CF_WITH_EMIT: read only */

const cf_codec cf_codec_bson = {sizeof(cf_codec),
                                "bson",
                                ".bson",
                                CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS |
                                    CF_CODEC_BINARY,
                                bs_decode,
                                NULL,
                                0,
                                NULL,
                                NULL,
                                BS_STREAM,
                                NULL};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_BSON */
