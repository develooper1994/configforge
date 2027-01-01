/*
 * bplist.c - Apple's binary property list, bplist00, read. C89.
 *
 * The document is a table of objects that name each other by number (D-143): a header
 * of eight bytes, the objects, a table of where each begins, and a trailer of 32 bytes
 * that says how wide the numbers of both are, how many objects there are and which is
 * the top. It is read from its end, so a stream of it is gathered whole.
 *
 * The objects are a graph, and are read as the tree it stands for. Writers keep equal
 * values once, so an object may be reached often; a hostile file makes much of that.
 * What is reached is held to BP_FACTOR times the objects there are, and the bytes of
 * the strings to as many times the document's, as YAML's aliases are. An object inside
 * itself is refused.
 *
 * A date is its text (D-326). Data, UIDs and sets are refused by name. Every value is
 * placed by the byte its object starts at, "<name>, byte <n>", counted from 0. A string
 * of ASCII is a slice of the document; one of UTF-16 is made UTF-8 in the sink's work
 * storage.
 */

#include "codecs_internal.h"
#include "plist_internal.h"
#include "binscan_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_encoding.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "window_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_PLIST

#define BP_HEAD 8u
#define BP_TRAILER 32u
#define BP_FACTOR ((size_t)64u)
#define BP_FLOOR 4096u
#define BP_BYTES_FLOOR ((size_t)1048576u)

/* An open container: its references, `n` of them or `n` of keys and `n` of values. */
typedef struct bp_level {
    size_t  refs; /* the first one's offset */
    size_t  n;
    size_t  i; /* the next item */
    cf_bool array;
} bp_level;

typedef struct bp_scan {
    cfi_bin   b;
    size_t    table;    /* the offset of the table of offsets, where the objects end */
    size_t    off_size; /* the bytes of an offset */
    size_t    ref_size; /* and of a reference */
    size_t    objects;
    size_t    reached; /* objects, one as often as it is reached */
    size_t    reach_max;
    size_t    bytes; /* of the strings that were reached */
    size_t    bytes_max;
    int       depth; /* of `level`, -1 before the top */
    bp_level* level; /* b.most of them, the sink's */
} bp_scan;

/* A big-endian number of `n` bytes, 1 to 8, at `off`: they are there. */
static cf_u64 bp_big(const bp_scan* s, size_t off, size_t n) {
    cf_u64 x = 0u;
    size_t i;

    for (i = 0u; i < n; ++i) {
        x = (x << 8) | (cf_u64)s->b.v.base[off + i];
    }
    return x;
}

static cf_bool bp_trailer_fail(bp_scan* s, size_t at, const char* what) {
    (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                       "%s, byte %zu: a property list with a bad trailer: %s",
                       s->b.name, at, what);
    cf_error_place_at(s->b.err, CF_REASON_SYNTAX, 0, 0, at);
    return CF_FALSE;
}

/* The header and the trailer, and the number of the object at the top. */
static cf_bool bp_open(bp_scan* s, size_t* top) {
    const size_t n = (size_t)(s->b.v.end - s->b.v.base);
    size_t       at;
    cf_u64       objects;
    cf_u64       table;
    cf_u64       first;

    if (n == 0u) {
        (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                           "%s: the document is empty", s->b.name);
        cf_error_place_at(s->b.err, CF_REASON_EMPTY, 0, 0, 0);
        return CF_FALSE;
    }
    if ((n < BP_HEAD) || (memcmp(s->b.v.base, "bplist", 6u) != 0)) {
        return cfi_bin_fail(
            &s->b, 0u, CF_REASON_SYNTAX,
            "a binary property list begins with bplist00, and this does "
            "not");
    }
    if (memcmp(s->b.v.base, "bplist00", BP_HEAD) != 0) {
        return cfi_bin_fail(&s->b, 6u, CF_REASON_UNSUPPORTED,
                            "a version of the binary property list that is not 00");
    }
    if (n < (BP_HEAD + BP_TRAILER)) {
        return cfi_bin_fail(&s->b, n, CF_REASON_TRUNCATED,
                            "a property list cut before its trailer");
    }
    at          = n - BP_TRAILER;
    s->off_size = (size_t)s->b.v.base[at + 6u];
    s->ref_size = (size_t)s->b.v.base[at + 7u];
    objects     = bp_big(s, at + 8u, 8u);
    first       = bp_big(s, at + 16u, 8u);
    table       = bp_big(s, at + 24u, 8u);
    if ((s->off_size < 1u) || (s->off_size > 8u)) {
        return bp_trailer_fail(s, at + 6u, "an offset is 1 to 8 bytes");
    }
    if ((s->ref_size < 1u) || (s->ref_size > 8u)) {
        return bp_trailer_fail(s, at + 7u, "a reference is 1 to 8 bytes");
    }
    if ((table < (cf_u64)BP_HEAD) || (table > (cf_u64)at)) {
        return bp_trailer_fail(s, at + 24u, "its table of offsets is outside of it");
    }
    if (objects > (cf_u64)((at - (size_t)table) / s->off_size)) {
        return bp_trailer_fail(s, at + 8u, "more objects than its table has room for");
    }
    if (first >= objects) {
        return bp_trailer_fail(s, at + 16u, "its top is no object of it");
    }
    s->table     = (size_t)table;
    s->objects   = (size_t)objects;
    s->reach_max = (s->objects < ((~(size_t)0 - BP_FLOOR) / BP_FACTOR))
                       ? ((s->objects * BP_FACTOR) + BP_FLOOR)
                       : ~(size_t)0;
    s->bytes_max = (n < ((~(size_t)0 - BP_BYTES_FLOOR) / BP_FACTOR))
                       ? ((n * BP_FACTOR) + BP_BYTES_FLOOR)
                       : ~(size_t)0;
    s->b.v.end   = &s->b.v.base[s->table];
    *top         = (size_t)first;
    return CF_TRUE;
}

/* Goes to object number `ref`, which the bytes at `from` name: its marker, read past.
 */
static cf_bool bp_goto(bp_scan* s, size_t from, cf_u64 ref, size_t* start,
                       unsigned* marker) {
    cf_u64 off;

    if (ref >= (cf_u64)s->objects) {
        return cfi_bin_fail_u(&s->b, from, CF_REASON_SYNTAX,
                              "a reference to an object that is not there, number",
                              ref);
    }
    ++s->reached;
    if (s->reached > s->reach_max) {
        return cfi_bin_fail_u(&s->b, from, CF_REASON_BUDGET,
                              "objects that share each other more than", s->reach_max);
    }
    off = bp_big(s, s->table + ((size_t)ref * s->off_size), s->off_size);
    if ((off < (cf_u64)BP_HEAD) || (off >= (cf_u64)s->table)) {
        return cfi_bin_fail_u(&s->b, s->table + ((size_t)ref * s->off_size),
                              CF_REASON_SYNTAX, "an object outside of the document, at",
                              off);
    }
    *start   = (size_t)off;
    s->b.v.p = &s->b.v.base[*start];
    return cfi_bin_next(&s->b, *start, marker);
}

/* A count: the marker's low half, or 15 and an integer after it. */
static cf_bool bp_count(bp_scan* s, size_t start, unsigned marker, cf_u64* n) {
    unsigned more = 0u;

    *n = (cf_u64)(marker & 0x0Fu);
    if (*n != 15u) {
        return CF_TRUE;
    }
    if (!cfi_bin_next(&s->b, start, &more)) {
        return CF_FALSE;
    }
    if ((more < 0x10u) || (more > 0x13u)) {
        return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX,
                            "a count that is no integer");
    }
    return cfi_bin_big(&s->b, start, (size_t)1u << (more & 3u), n);
}

/* The bytes of strings that are read, one as often as it is. */
static cf_bool bp_spend(bp_scan* s, size_t start, size_t n) {
    if (n > (s->bytes_max - s->bytes)) {
        return cfi_bin_fail_u(&s->b, start, CF_REASON_BUDGET,
                              "strings shared to more bytes than", s->bytes_max);
    }
    s->bytes += n;
    return CF_TRUE;
}

/* The text of a string, its marker read. */
static cf_bool bp_text(bp_scan* s, size_t start, unsigned marker, cfi_gather* g,
                       const char** p, size_t* len) {
    cf_u64 n   = 0u;
    size_t bad = 0u;

    if (!bp_count(s, start, marker, &n)) {
        return CF_FALSE;
    }
    if ((marker >> 4) == 5u) {
        size_t i;

        if (!cfi_bin_fits(&s->b, start, n, 1u, "bytes") ||
            !bp_spend(s, start, (size_t)n)) {
            return CF_FALSE;
        }
        *p   = (const char*)s->b.v.p;
        *len = (size_t)n;
        for (i = 0u; i < *len; ++i) {
            if (s->b.v.p[i] >= 0x80u) {
                return cfi_bin_fail(&s->b, start, CF_REASON_UTF8,
                                    "a string of ASCII with a byte that is not");
            }
        }
        return CF_TRUE;
    }
    if (!cfi_bin_fits(&s->b, start, n, 2u, "units of two bytes") ||
        !bp_spend(s, start, (size_t)n * 2u)) {
        return CF_FALSE;
    }
    if ((n > (cf_u64)((~(size_t)0 - 1u) / 3u)) ||
        !cf_sink_grow(s->b.out, &g->p, &g->cap, 0u, ((size_t)n * 3u) + 1u)) {
        return cf_error_set(s->b.err, CF_E_MEMORY, NULL, s->b.name,
                            "no room to decode a string of UTF-16 in a property list");
    }
    *p   = g->p;
    *len = cf_encoding_recode((unsigned)CF_ENCODING_UTF16BE, (const char*)s->b.v.p,
                              (size_t)n * 2u, g->p, (size_t)n * 3u, &bad);
    if (*len == ~(size_t)0) {
        return cfi_bin_fail(&s->b, start, CF_REASON_UTF8,
                            "a string that is not UTF-16");
    }
    return CF_TRUE;
}

/* A container opens, its marker read. */
static cf_bool bp_begin(bp_scan* s, size_t start, unsigned marker, const char* name,
                        size_t nlen) {
    const cf_doc_sink* out   = s->b.out;
    const cf_bool      array = ((marker >> 4) == 0x0Au) ? CF_TRUE : CF_FALSE;
    cf_u64             n     = 0u;
    size_t             refs;
    cf_bool            opened;
    int                i;

    if ((s->depth + 1) >= s->b.most) {
        return cfi_bin_deep(&s->b, start);
    }
    if (!bp_count(s, start, marker, &n) ||
        !cfi_bin_fits(&s->b, start, n,
                      (array != CF_FALSE) ? s->ref_size : (s->ref_size * 2u),
                      "items")) {
        return CF_FALSE;
    }
    refs = cfi_view_at(&s->b.v);
    for (i = 0; (n != 0u) && (i <= s->depth); ++i) {
        if (s->level[i].refs == refs) {
            return cfi_bin_fail(&s->b, start, CF_REASON_DEPTH,
                                "a property list with an object inside itself");
        }
    }
    opened = (array != CF_FALSE) ? out->begin_array(out->ctx, name, nlen)
                                 : out->begin_table(out->ctx, name, nlen);
    if (!opened) {
        return cfi_bin_refused(&s->b, start, name, nlen);
    }
    ++s->depth;
    s->level[s->depth].refs  = refs;
    s->level[s->depth].n     = (size_t)n;
    s->level[s->depth].i     = 0u;
    s->level[s->depth].array = array;
    return CF_TRUE;
}

/* An integer of 2^k bytes: those of 8 and 16 are signed, the shorter are not. */
static cf_bool bp_int(bp_scan* s, size_t start, unsigned k, cf_value* v) {
    const cf_u64 half = ~(cf_u64)0 >> 1;
    cf_u64       high = 0u;
    cf_u64       bits = 0u;

    if ((k == 4u) && !cfi_bin_big(&s->b, start, 8u, &high)) {
        return CF_FALSE;
    }
    if (!cfi_bin_big(&s->b, start, (k == 4u) ? 8u : ((size_t)1u << k), &bits)) {
        return CF_FALSE;
    }
    if (k == 3u) {
        high = (bits > half) ? ~(cf_u64)0 : 0u;
    }
    if ((high == 0u) && (bits <= half)) {
        cf_value_int(v, (cf_i64)bits);
    } else if ((high == ~(cf_u64)0) && (bits > half)) {
        cf_value_int(v, -(cf_i64)(~bits) - 1);
    } else {
        return cfi_bin_fail(&s->b, start, CF_REASON_NUMBER_RANGE,
                            "an integer past 64 bits signed, which a configuration "
                            "does not hold");
    }
    return CF_TRUE;
}

/* What the marker says of a value that a configuration has no type for, or NULL. */
static const char* bp_foreign(unsigned marker) {
    const char* what = NULL;

    if ((marker >> 4) == 4u) {
        what = "data, which a configuration has no type for";
    } else if ((marker >> 4) == 8u) {
        what = "a UID, which a configuration has no type for";
    } else if (((marker >> 4) == 0x0Bu) || ((marker >> 4) == 0x0Cu)) {
        what = "a set, which a configuration has no type for";
    } else {
        /* none of those */
    }
    return what;
}

/* A date: the seconds since 2001 as a double, read by its bits, so that a build without
   reals has it too. To the microsecond, which is what the double holds of our time. */
static cf_bool bp_date(bp_scan* s, size_t start, const char* name, size_t nlen) {
    const cf_u64 one  = 1u;
    cf_u64       bits = 0u;
    cf_u64       m;
    cf_u64       micro;
    cf_i64       whole;
    unsigned     e;
    unsigned     shift;

    if (!cfi_bin_big(&s->b, start, 8u, &bits)) {
        return CF_FALSE;
    }
    e = (unsigned)(bits >> 52) & 0x7FFu;
    m = (bits & ((one << 52) - 1u)) | (one << 52);
    if (e > 1063u) { /* 2^41 seconds and more, or none at all */
        return cfi_bin_fail(&s->b, start, CF_REASON_NUMBER_RANGE,
                            "a date outside the years 0 to 9999");
    }
    shift = 1075u - e;
    whole = (shift < 64u) ? (cf_i64)(m >> shift) : 0;
    if (shift < 64u) {
        m &= (one << shift) - 1u;
    }
    /* The fraction in 43 bits, so that a million of it is below 2^63. */
    if (shift > 43u) {
        m     = ((shift - 43u) < 64u) ? (m >> (shift - 43u)) : 0u;
        shift = 43u;
    }
    micro = ((m * 1000000u) + (one << (shift - 1u))) >> shift;
    if ((bits >> 63) != 0u) {
        whole = -whole;
        if (micro != 0u) {
            --whole;
            micro = 1000000u - micro;
        }
    } else if (micro == 1000000u) {
        ++whole;
        micro = 0u;
    } else {
        /* as it is */
    }
    return cfi_bin_datetime(&s->b, start, whole + 978307200, (cf_u32)micro * 1000u,
                            name, nlen);
}

/* The object at `start`, its marker read, as the value of `name`. */
static cf_bool bp_value(bp_scan* s, size_t start, unsigned marker, const char* name,
                        size_t nlen) {
    const unsigned kind = marker >> 4;
    const char*    what = bp_foreign(marker);
    const char*    p    = NULL;
    size_t         len  = 0u;
    cf_value       v;

    if (what != NULL) {
        return cfi_bin_fail(&s->b, start, CF_REASON_UNSUPPORTED, what);
    }
    if ((kind == 0x0Au) || (kind == 0x0Du)) {
        return bp_begin(s, start, marker, name, nlen);
    }
    if (marker == 0x33u) {
        return bp_date(s, start, name, nlen);
    }
    if ((marker == 0x22u) || (marker == 0x23u)) {
        cf_u64 bits = 0u;

        if (!cfi_bin_big(&s->b, start, (marker == 0x22u) ? 4u : 8u, &bits)) {
            return CF_FALSE;
        }
#if CF_WITH_REAL
        return cfi_bin_real(&s->b, start,
                            (marker == 0x22u) ? cf_f64_from_f32_bits((cf_u32)bits)
                                              : cf_f64_from_bits(bits),
                            name, nlen);
#else
        return cfi_bin_fail(&s->b, start, CF_REASON_UNSUPPORTED,
                            "this build has no floating point support");
#endif
    }
    if (marker == 0x00u) {
        cf_value_null(&v);
    } else if ((marker == 0x08u) || (marker == 0x09u)) {
        cf_value_bool(&v, (marker == 0x09u) ? CF_TRUE : CF_FALSE);
    } else if ((marker >= 0x10u) && (marker <= 0x14u)) {
        if (!bp_int(s, start, marker & 7u, &v)) {
            return CF_FALSE;
        }
    } else if ((kind == 5u) || (kind == 6u)) {
        if (!bp_text(s, start, marker, &s->b.text, &p, &len)) {
            return CF_FALSE;
        }
        cf_value_text(&v, p, len);
    } else {
        return cfi_bin_fail_u(&s->b, start, CF_REASON_SYNTAX, "an unused marker,",
                              (cf_u64)marker);
    }
    return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
}

/* The next item of the container that is open. */
static cf_bool bp_item(bp_scan* s) {
    bp_level*   l      = &s->level[s->depth];
    size_t      at     = l->refs + (l->i * s->ref_size);
    const char* key    = NULL;
    size_t      klen   = 0u;
    size_t      start  = 0u;
    unsigned    marker = 0u;

    if (l->array == CF_FALSE) {
        if (!bp_goto(s, at, bp_big(s, at, s->ref_size), &start, &marker)) {
            return CF_FALSE;
        }
        if (((marker >> 4) != 5u) && ((marker >> 4) != 6u)) {
            return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX,
                                "a dictionary's key that is not a string");
        }
        if (!bp_text(s, start, marker, &s->b.key, &key, &klen)) {
            return CF_FALSE;
        }
        at += l->n * s->ref_size;
    }
    ++l->i;
    if (!bp_goto(s, at, bp_big(s, at, s->ref_size), &start, &marker)) {
        return CF_FALSE;
    }
    return bp_value(s, start, marker, key, klen);
}

static cf_bool bp_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    bp_scan  s;
    size_t   top    = 0u;
    size_t   start  = 0u;
    unsigned marker = 0u;

    cfi_bin_blob(&s.b, in, out, "property list", "<bplist>", err);
    s.depth   = -1;
    s.reached = 0u;
    s.bytes   = 0u;
    s.level   = (bp_level*)cfi_bin_levels(&s.b, sizeof *s.level);
    if (s.level == NULL) {
        return CF_FALSE;
    }
    if (!bp_open(&s, &top) || !bp_goto(&s, 0u, (cf_u64)top, &start, &marker)) {
        return CF_FALSE;
    }
    if ((marker >> 4) != 0x0Du) {
        return cfi_bin_fail(&s.b, start, CF_REASON_TOP_LEVEL,
                            "a configuration is a dictionary at the top, and this is "
                            "another value");
    }
    if (!bp_begin(&s, start, marker, NULL, 0u)) {
        return CF_FALSE;
    }
    while (s.depth >= 0) {
        if (s.level[s.depth].i < s.level[s.depth].n) {
            if (!bp_item(&s)) {
                return CF_FALSE;
            }
        } else {
            --s.depth;
            if (!out->end(out->ctx)) {
                return cfi_bin_unrecorded(&s.b);
            }
        }
    }
    return CF_TRUE;
}

#if CF_WITH_EMIT
const cf_codec cf_codec_bplist = {sizeof(cf_codec),
                                  "bplist",
                                  ".bplist",
                                  CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                      CF_CODEC_ARRAYS | CF_CODEC_BINARY,
                                  bp_decode,
                                  cfi_bplist_encoder,
                                  sizeof(bp_enc),
                                  NULL,
                                  NULL,
                                  NULL,
                                  NULL};
#else
const cf_codec cf_codec_bplist = {sizeof(cf_codec),
                                  "bplist",
                                  ".bplist",
                                  CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS |
                                      CF_CODEC_BINARY,
                                  bp_decode,
                                  NULL,
                                  0,
                                  NULL,
                                  NULL,
                                  NULL,
                                  NULL};
#endif

#endif /* CF_WITH_PLIST */
