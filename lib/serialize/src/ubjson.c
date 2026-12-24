/*
 * ubjson.c - Universal Binary JSON, draft 12 (ubjson.org), read; ubjson_emit.c writes
 * it. C89.
 *
 * JSON's own binary twin (D-142): each value is a marker, one ASCII letter, and its
 * bytes, the numbers big-endian. A container ends with the marker JSON ends it with,
 * or says its count first ("#"), and with a count the type of all of its items ("$"),
 * which then stand without their markers. The high-precision number is refused by its
 * name; the no-op is read past. Infinity and NaN are text, typed by the contract
 * (D-62). A later duplicate key wins.
 *
 * Every value is placed by the byte it starts at, "<name>, byte <n>", counted from 0.
 * Strings and keys are slices of the document.
 *
 * The containers that are open are held in a table and not on the call stack. A count
 * is held to the bytes that are left; an item of a container of nulls or booleans
 * takes none, so those are held to UB_BARE_MAX in a document.
 */

#include "binscan_internal.h"
#include "ubjson_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "window_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_UBJSON

#define UB_BARE_MAX 65536u

/* An open container. Every byte here is CF_MAX_DEPTH in a frame. */
typedef struct ub_level {
    cf_u64        left;  /* the items to come, when it said its count */
    cf_u64        count; /* that count */
    size_t        start; /* where it begins */
    unsigned char head;  /* from there to its first item */
    unsigned char unit;  /* the fewest bytes an item takes, 0 without a count */
    char          type;  /* of every item, 0 when each says its own */
    char          ends;  /* its closing marker, 0 with a count */
    cf_bool       array;
} ub_level;

typedef struct ub_scan {
    cfi_bin  b;
    int      depth; /* of `level`, -1 before the top */
    cf_u64   bare;  /* the items that took no byte */
    ub_level level[CF_MAX_DEPTH];
} ub_scan;

static size_t ub_at(const ub_scan* s) {
    return cfi_view_at(&s->b.v);
}

static cf_bool ub_short(ub_scan* s, size_t start, const char* what) {
    return cfi_bin_fail(&s->b, start, CF_REASON_TRUNCATED, what);
}

/* "<name>, byte <n>: <what> 'x'", for a marker that has no place here. */
static cf_bool ub_marker(ub_scan* s, size_t start, const char* what, char marker) {
    const unsigned char c     = (unsigned char)marker;
    const cf_bool       shown = ((c > 0x20u) && (c < 0x7Fu)) ? CF_TRUE : CF_FALSE;

    if (shown != CF_FALSE) {
        (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                           "%s, byte %zu: %s '%S'", s->b.name, start, what, &marker,
                           (size_t)1);
    } else {
        (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                           "%s, byte %zu: %s of byte %u", s->b.name, start, what,
                           (unsigned)c);
    }
    cf_error_place_at(s->b.err, CF_REASON_SYNTAX, 0, 0, start);
    return CF_FALSE;
}

/* The bytes of a number of this type, 0 for what is no number. */
static size_t ub_width(char type) {
    size_t n = 0;

    switch (type) {
    case 'i':
    case 'U':
        n = 1u;
        break;
    case 'I':
        n = 2u;
        break;
    case 'l':
    case 'd':
        n = 4u;
        break;
    case 'L':
    case 'D':
        n = 8u;
        break;
    default:
        break;
    }
    return n;
}

/* The fewest bytes that a value of `type` takes after its marker. */
static size_t ub_least(char type) {
    size_t n = ub_width(type);

    if (type == 'S') {
        n = 2u; /* the length's marker and the length */
    } else if ((type == 'C') || (type == '[') || (type == '{')) {
        n = 1u;
    } else {
        /* a number's width; a null's and a boolean's 0 */
    }
    return n;
}

/* The next marker, read past. */
static cf_bool ub_next(ub_scan* s, size_t start, char* marker) {
    if (!cfi_view_has(&s->b.v, 1u)) {
        return ub_short(s, start, "the document ends inside a value");
    }
    *marker  = (char)*s->b.v.p;
    s->b.v.p = &s->b.v.p[1];
    return CF_TRUE;
}

/* The next n bytes, at most 8, big-endian. */
static cf_bool ub_bits(ub_scan* s, size_t start, size_t n, cf_u64* bits) {
    cf_u64 v = 0u;
    size_t i;

    if (!cfi_view_has(&s->b.v, n)) {
        return ub_short(s, start, "the document ends inside a value");
    }
    for (i = 0; i < n; ++i) {
        v = (v << 8) | (cf_u64)s->b.v.p[i];
    }
    s->b.v.p = &s->b.v.p[n];
    *bits    = v;
    return CF_TRUE;
}

/* An integer of `type`: a uint8, or two's complement of its width. */
static cf_bool ub_int(ub_scan* s, size_t start, char type, cf_i64* i) {
    const size_t n    = ub_width(type);
    cf_u64       bits = 0u;

    if (!ub_bits(s, start, n, &bits)) {
        return CF_FALSE;
    }
    if ((type != 'U') && ((bits >> ((8u * n) - 1u)) != 0u)) {
        const cf_u64 mask = ~(cf_u64)0 >> (64u - (8u * n));

        *i = -(cf_i64)(~bits & mask) - 1;
    } else {
        *i = (cf_i64)bits;
    }
    return CF_TRUE;
}

/* A length or a count: an integer with its marker, and not below zero. */
static cf_bool ub_length(ub_scan* s, size_t start, cf_u64* n) {
    const size_t at     = ub_at(s);
    char         marker = '\0';
    cf_i64       i      = 0;

    if (!ub_next(s, start, &marker)) {
        return CF_FALSE;
    }
    if ((ub_width(marker) == 0u) || (marker == 'd') || (marker == 'D')) {
        return ub_marker(s, at, "a length that is no integer, but", marker);
    }
    if (!ub_int(s, start, marker, &i)) {
        return CF_FALSE;
    }
    if (i < 0) {
        return cfi_bin_fail(&s->b, at, CF_REASON_SYNTAX, "a negative length");
    }
    *n = (cf_u64)i;
    return CF_TRUE;
}

/* Reads past the no-ops, where a value could begin; whether a byte is there. */
static cf_bool ub_noops(ub_scan* s) {
    while (cfi_view_has(&s->b.v, 1u)) {
        if (*s->b.v.p != (unsigned char)'N') {
            return CF_TRUE;
        }
        s->b.v.p = &s->b.v.p[1];
    }
    return CF_FALSE;
}

/* The type of every item, after a '$'. */
static cf_bool ub_type(ub_scan* s, size_t start, char* type) {
    const size_t at   = ub_at(s);
    char         mark = '\0';

    if (!ub_next(s, start, type)) {
        return CF_FALSE;
    }
    if ((*type == '\0') ||
        (strchr("ZTFiUIlLdDCSH[{", (int)(unsigned char)*type) == NULL)) {
        return ub_marker(s, at, "a container of an unknown type", *type);
    }
    if (*type == 'H') {
        return cfi_bin_fail(&s->b, at, CF_REASON_UNSUPPORTED,
                            "high-precision numbers, which a configuration has no type "
                            "for");
    }
    if (!ub_next(s, start, &mark)) {
        return CF_FALSE;
    }
    return (mark == '#') ? CF_TRUE
                         : cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX,
                                        "a container type without a count");
}

/* What a container says of its items before the first: nothing, a count, or a type
   and a count. The count is held to the bytes that are left. */
static cf_bool ub_counted(ub_scan* s, ub_level* l) {
    size_t least = 1u; /* a marker */

    if (!cfi_view_has(&s->b.v, 1u)) {
        return ub_short(s, l->start, "the document ends inside a container");
    }
    if ((*s->b.v.p != (unsigned char)'$') && (*s->b.v.p != (unsigned char)'#')) {
        return CF_TRUE;
    }
    if (*s->b.v.p == (unsigned char)'$') {
        s->b.v.p = &s->b.v.p[1];
        if (!ub_type(s, l->start, &l->type)) {
            return CF_FALSE;
        }
        least = ub_least(l->type);
    } else {
        s->b.v.p = &s->b.v.p[1];
    }
    if (!ub_length(s, l->start, &l->count)) {
        return CF_FALSE;
    }
    if ((least == 0u) && (l->array != CF_FALSE)) {
        /* The items take no byte, so nothing else bounds them. */
        if (l->count > ((cf_u64)UB_BARE_MAX - s->bare)) {
            (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                               "%s, byte %zu: a count of %U items that take no byte, "
                               "past %u in a document",
                               s->b.name, l->start, l->count, UB_BARE_MAX);
            cf_error_place_at(s->b.err, CF_REASON_TOO_LONG, 0, 0, l->start);
            return CF_FALSE;
        }
        s->bare += l->count;
    }
    if (l->array == CF_FALSE) {
        least += 2u; /* a key's length and its marker */
    }
    l->unit = (unsigned char)least;
    l->ends = '\0';
    l->left = l->count;
    l->head = (unsigned char)(ub_at(s) - l->start);
    return (least == 0u) ? CF_TRUE
                         : cfi_bin_fits(&s->b, l->start, l->count, least, "items");
}

/* A container opens, its marker read: the sink hears of it once what it says of
   itself holds. */
static cf_bool ub_open(ub_scan* s, size_t start, cf_bool array, const char* name,
                       size_t nlen) {
    const cf_doc_sink* out = s->b.out;
    ub_level           l;
    cf_bool            opened;

    (void)memset(&l, 0, sizeof l);
    l.start = start;
    l.array = array;
    l.ends  = (array != CF_FALSE) ? ']' : '}';
    if ((s->depth + 1) >= CF_MAX_DEPTH) {
        return cfi_bin_deep(&s->b, start);
    }
    opened = (array != CF_FALSE) ? out->begin_array(out->ctx, name, nlen)
                                 : out->begin_table(out->ctx, name, nlen);
    if (!opened) {
        return cfi_bin_refused(&s->b, start, name, nlen);
    }
    if (!ub_counted(s, &l)) {
        return CF_FALSE;
    }
    ++s->depth;
    s->level[s->depth] = l;
    return CF_TRUE;
}

/* The value of `type`, its marker read or said by its container. */
static cf_bool ub_value(ub_scan* s, size_t start, char type, const char* name,
                        size_t nlen) {
    const char* p    = NULL;
    size_t      len  = 0;
    cf_u64      bits = 0u;
    cf_i64      i    = 0;
    cf_value    v;

    switch (type) {
    case 'Z':
        cf_value_null(&v);
        break;
    case 'T':
    case 'F':
        cf_value_bool(&v, (type == 'T') ? CF_TRUE : CF_FALSE);
        break;
    case 'i':
    case 'U':
    case 'I':
    case 'l':
    case 'L':
        if (!ub_int(s, start, type, &i)) {
            return CF_FALSE;
        }
        cf_value_int(&v, i);
        break;
    case 'd':
    case 'D':
        if (!ub_bits(s, start, ub_width(type), &bits)) {
            return CF_FALSE;
        }
#if CF_WITH_REAL
        return cfi_bin_real(&s->b, start,
                            (type == 'd') ? cf_f64_from_f32_bits((cf_u32)bits)
                                          : cf_f64_from_bits(bits),
                            name, nlen);
#else
        return cfi_bin_fail(&s->b, start, CF_REASON_UNSUPPORTED,
                            "this build has no floating point support");
#endif
    case 'C':
        if (!cfi_bin_text(&s->b, start, 1u, &s->b.text, CF_FALSE, &p, &len)) {
            return CF_FALSE;
        }
        cf_value_text(&v, p, len);
        break;
    case 'S':
        if (!ub_length(s, start, &bits) ||
            !cfi_bin_text(&s->b, start, bits, &s->b.text, CF_FALSE, &p, &len)) {
            return CF_FALSE;
        }
        cf_value_text(&v, p, len);
        break;
    case '[':
    case '{':
        return ub_open(s, start, (type == '[') ? CF_TRUE : CF_FALSE, name, nlen);
    case 'H':
        return cfi_bin_fail(
            &s->b, start, CF_REASON_UNSUPPORTED,
            "a high-precision number, which a configuration has no type "
            "for");
    default:
        return ub_marker(s, start, "an unknown marker", type);
    }
    return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
}

/* Whether the container that is open ends here; its end read. */
static cf_bool ub_ends(ub_scan* s, cf_bool* ended) {
    const ub_level* l = &s->level[s->depth];

    *ended = CF_FALSE;
    if (l->ends == '\0') {
        *ended = (l->left == 0u) ? CF_TRUE : CF_FALSE;
    } else if (!ub_noops(s)) {
        return ub_short(s, l->start, "the document ends inside a container");
    } else if ((char)*s->b.v.p == l->ends) {
        s->b.v.p = &s->b.v.p[1];
        *ended   = CF_TRUE;
    } else {
        /* an item */
    }
    return CF_TRUE;
}

/* The item that is next in the container that is open: its key, its marker, its
   value. */
static cf_bool ub_item(ub_scan* s) {
    ub_level*   l    = &s->level[s->depth];
    const char* key  = NULL;
    size_t      klen = 0;
    char        type = l->type;
    size_t      start;

    if (l->ends == '\0') {
        --l->left;
    }
    if (l->array == CF_FALSE) {
        cf_u64 n = 0u;

        if (type == '\0') {
            (void)ub_noops(s);
        }
        start = ub_at(s);
        if (!ub_length(s, start, &n) ||
            !cfi_bin_text(&s->b, start, n, &s->b.key, CF_TRUE, &key, &klen)) {
            return CF_FALSE;
        }
    }
    if (type == '\0') {
        (void)ub_noops(s);
        start = ub_at(s);
        if (!ub_next(s, start, &type)) {
            return CF_FALSE;
        }
    } else {
        start = ub_at(s);
    }
    return ub_value(s, start, type, key, klen);
}

/* The items, to the end of the top. */
static cf_bool ub_items(ub_scan* s) {
    while (s->depth >= 0) {
        cf_bool ended;

        if (!ub_ends(s, &ended)) {
            return CF_FALSE;
        }
        if (ended != CF_FALSE) {
            --s->depth;
            if (!s->b.out->end(s->b.out->ctx)) {
                return cfi_bin_unrecorded(&s->b);
            }
        } else if (!ub_item(s)) {
            return CF_FALSE;
        } else {
            /* the next */
        }
    }
    return CF_TRUE;
}

/* A stream that ended inside: the outermost container that counted more than there
   was is what the document in memory is refused for. */
static cf_bool ub_recount(ub_scan* s) {
    int i;

    for (i = 0; (s->b.v.cut != CF_FALSE) && (i <= s->depth); ++i) {
        const ub_level* l    = &s->level[i];
        const size_t    left = s->b.v.total - (l->start + (size_t)l->head);

        if ((l->unit != 0u) && (l->count > (cf_u64)(left / (size_t)l->unit))) {
            return cfi_bin_over(&s->b, l->start, l->count, "items", left);
        }
    }
    return CF_FALSE;
}

/* The document, its bytes at the cursor: an object. */
static cf_bool ub_document(ub_scan* s) {
    size_t start;
    char   marker = '\0';

    s->depth = -1;
    s->bare  = 0u;
    if (!ub_noops(s)) {
        if (!cfi_view_ended(&s->b.v)) {
            return CF_FALSE;
        }
        (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                           "%s: the document is empty", s->b.name);
        cf_error_place_at(s->b.err, CF_REASON_EMPTY, 0, 0, 0);
        return CF_FALSE;
    }
    start = ub_at(s);
    if (!ub_next(s, start, &marker)) {
        return CF_FALSE;
    }
    if (marker != '{') {
        (void)ub_marker(s, start,
                        "a configuration is an object at the top, and this begins with",
                        marker);
        cf_error_place_at(s->b.err, CF_REASON_TOP_LEVEL, 0, 0, start);
        return CF_FALSE;
    }
    if (!ub_open(s, start, CF_FALSE, NULL, 0u) || !ub_items(s)) {
        return ub_recount(s);
    }
    return cfi_bin_end(&s->b);
}

static cf_bool ub_decode_with(const cf_blob* in, const cf_doc_sink* out,
                              cf_bool writeback, cf_error* err) {
    ub_scan s;

    cfi_bin_blob(&s.b, in, out, "UBJSON", "<ubjson>", err);
    s.b.writeback = writeback;
    return ub_document(&s);
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool ub_decode_stream(const cf_codec* self, cf_feed* in,
                                const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    ub_scan    s;

    (void)self;
    return (cfi_bin_feed(&s.b, &w, in, out, "UBJSON", err) && ub_document(&s))
               ? CF_TRUE
               : CF_FALSE;
}
#define UB_STREAM ub_decode_stream
#else
#define UB_STREAM NULL
#endif

static cf_bool ub_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    return ub_decode_with(in, out, CF_FALSE, err);
}

#if CF_WITH_EMIT
cf_bool cfi_ubjson_decode_writeback(const cf_blob* in, const cf_doc_sink* out,
                                    cf_error* err) {
    return ub_decode_with(in, out, CF_TRUE, err);
}

const cf_codec cf_codec_ubjson = {sizeof(cf_codec),
                                  "ubjson",
                                  ".ubj;.ubjson",
                                  CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                      CF_CODEC_ARRAYS | CF_CODEC_BINARY,
                                  ub_decode,
                                  cfi_ubjson_encoder,
                                  sizeof(ub_enc),
                                  NULL,
                                  NULL,
                                  UB_STREAM};

#else /* read only */

const cf_codec cf_codec_ubjson = {sizeof(cf_codec),
                                  "ubjson",
                                  ".ubj;.ubjson",
                                  CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS |
                                      CF_CODEC_BINARY,
                                  ub_decode,
                                  NULL,
                                  0,
                                  NULL,
                                  NULL,
                                  UB_STREAM};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_UBJSON */
