/*
 * smile.c - Smile, Jackson's binary JSON, format version 0 (FasterXML's
 * smile-format-specification), read; smile_emit.c writes it. C89.
 *
 * Four bytes that say what it is, then one value in tokens: the first byte of each
 * has its class in the top three bits, and names have classes of their own (D-142).
 * A name, or a text of 64 bytes or fewer, may come back as its number in a table of
 * those that were seen, which is emptied when it has 1024. Integers past 64 bits,
 * decimals and byte strings are refused by their names. Infinity and NaN are text,
 * typed by the contract (D-62). A later duplicate key wins.
 *
 * Every value is placed by the byte it starts at, "<name>, byte <n>", counted from 0.
 * Strings and keys are slices of the document.
 *
 * The containers that are open are held in a table and not on the call stack. The
 * two tables of shared strings are in the sink's work storage and grow as strings
 * arrive, so that a document without them asks for none.
 */

#include "binscan_internal.h"
#include "smile_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "window_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_SMILE

#define SM_SHARED_MAX 1024u /* the strings of a table */
#define SM_SHARED_SIZE 64u  /* the longest of the texts; a name is of any length */
#define SM_END 0xFCu        /* of a string with no length */

/* A string that was seen: where in the document, or in the pool of a stream's. */
typedef struct sm_seen {
    size_t at;
    size_t n;
} sm_seen;

typedef struct sm_table {
    sm_seen*   seen;
    size_t     n;
    size_t     cap;
    cfi_gather pool; /* a stream's strings, which its window does not keep */
    size_t     used;
    cf_bool    on;
    cf_bool    lost; /* the sink lends nothing to keep them in */
} sm_table;

typedef struct sm_scan {
    cfi_bin  b;
    int      depth; /* of `array`, -1 before the top */
    sm_table names;
    sm_table texts;
    char     array[CF_MAX_DEPTH]; /* whether each open container is one */
} sm_scan;

static size_t sm_at(const sm_scan* s) {
    return cfi_view_at(&s->b.v);
}

static cf_bool sm_short(sm_scan* s, size_t start, const char* what) {
    return cfi_bin_fail(&s->b, start, CF_REASON_TRUNCATED, what);
}

/* The next byte, read past. */
static cf_bool sm_next(sm_scan* s, size_t start, unsigned* c) {
    if (!cfi_view_has(&s->b.v, 1u)) {
        return sm_short(s, start, "the document ends inside a value");
    }
    *c       = (unsigned)*s->b.v.p;
    s->b.v.p = &s->b.v.p[1];
    return CF_TRUE;
}

/* "<name>, byte <n>: <what> <x>" */
static cf_bool sm_number(sm_scan* s, size_t start, int reason, const char* what,
                         unsigned x) {
    (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name, "%s, byte %zu: %s %u",
                       s->b.name, start, what, x);
    cf_error_place_at(s->b.err, reason, 0, 0, start);
    return CF_FALSE;
}

static cf_bool sm_kind(sm_scan* s, size_t start, const char* what) {
    return cfi_bin_fail(&s->b, start, CF_REASON_UNSUPPORTED, what);
}

/* ------------------------------------------------------------------ *
 * Shared strings
 * ------------------------------------------------------------------ */

static void* sm_reserve(const sm_scan* s, size_t n) {
    const cf_doc_sink* out = s->b.out;

    return ((out->size >=
             (offsetof(cf_doc_sink, reserve_work) + sizeof out->reserve_work)) &&
            (out->reserve_work != NULL))
               ? out->reserve_work(out->ctx, n)
               : NULL;
}

/* Room for one string more of `n` bytes. */
static cf_bool sm_room(const sm_scan* s, sm_table* t, size_t n) {
    if (t->n == t->cap) {
        const size_t cap  = (t->cap == 0u) ? 32u : (t->cap * 2u);
        sm_seen*     more = (sm_seen*)sm_reserve(s, cap * sizeof *more);

        if (more == NULL) {
            return CF_FALSE;
        }
        if (t->n != 0u) {
            (void)memcpy(more, t->seen, t->n * sizeof *more);
        }
        t->seen = more;
        t->cap  = cap;
    }
    if (cfi_streamed(s->b.v.w) && ((t->pool.cap - t->used) < n)) {
        const size_t cap  = (t->pool.cap * 2u) + n + 512u;
        char*        more = (char*)sm_reserve(s, cap);

        if (more == NULL) {
            return CF_FALSE;
        }
        if (t->used != 0u) {
            (void)memcpy(more, t->pool.p, t->used);
        }
        t->pool.p   = more;
        t->pool.cap = cap;
    }
    return CF_TRUE;
}

/* A string of the document joins its table, which a full one empties first. */
static void sm_keep(const sm_scan* s, sm_table* t, const char* p, size_t n) {
    if ((t->on == CF_FALSE) || (t->lost != CF_FALSE)) {
        return;
    }
    if (t->n == SM_SHARED_MAX) {
        t->n    = 0u;
        t->used = 0u;
    }
    if (!sm_room(s, t, n)) {
        t->lost = CF_TRUE;
        return;
    }
    if (cfi_streamed(s->b.v.w)) {
        (void)memcpy(&t->pool.p[t->used], p, n);
        t->seen[t->n].at = t->used;
        t->used += n;
    } else {
        t->seen[t->n].at = (size_t)((const unsigned char*)p - s->b.v.base);
    }
    t->seen[t->n].n = n;
    ++t->n;
}

/* The string that a reference names. */
static cf_bool sm_shared(sm_scan* s, size_t start, const sm_table* t, unsigned i,
                         const char** p, size_t* n) {
    const cf_bool name = (t == &s->names) ? CF_TRUE : CF_FALSE;

    if (t->lost != CF_FALSE) {
        return cfi_bin_fail(&s->b, start, CF_REASON_STORAGE,
                            "a Smile document with shared strings needs work storage "
                            "of its sink, which lends none");
    }
    if ((size_t)i >= t->n) {
        return sm_number(s, start, CF_REASON_SYNTAX,
                         (name != CF_FALSE)
                             ? "a reference to a name that has not been seen, number"
                             : "a reference to a text that has not been seen, number",
                         i);
    }
    *p = cfi_streamed(s->b.v.w) ? &t->pool.p[t->seen[i].at]
                                : (const char*)&s->b.v.base[t->seen[i].at];
    *n = t->seen[i].n;
    return CF_TRUE;
}

/* The same by a number of ten bits, its low eight in the next byte. `least` is the
   first number that has no shorter form. */
static cf_bool sm_shared_long(sm_scan* s, size_t start, const sm_table* t,
                              unsigned high, unsigned least, const char** p,
                              size_t* n) {
    unsigned low = 0u;
    unsigned i;

    if (!sm_next(s, start, &low)) {
        return CF_FALSE;
    }
    i = (high << 8) | low;
    return (i >= least) ? sm_shared(s, start, t, i, p, n)
                        : sm_number(s, start, CF_REASON_SYNTAX,
                                    "a reference in two bytes that has a form in one, "
                                    "number",
                                    i);
}

/* ------------------------------------------------------------------ *
 * Strings and numbers
 * ------------------------------------------------------------------ */

/* A string of a length that its token says, which its table keeps. */
static cf_bool sm_sized(sm_scan* s, size_t start, size_t size, sm_table* t,
                        cfi_gather* g, const char** p, size_t* n) {
    const cf_bool name = (t == &s->names) ? CF_TRUE : CF_FALSE;

    if (!cfi_bin_text(&s->b, start, size, g, name, p, n)) {
        return CF_FALSE;
    }
    if ((name != CF_FALSE) || (size <= SM_SHARED_SIZE)) {
        sm_keep(s, t, *p, *n);
    }
    return CF_TRUE;
}

/* A stream's string to its end mark, gathered as the windows come. */
static cf_bool sm_gather(sm_scan* s, size_t start, cfi_gather* g, size_t* n) {
    size_t  have  = 0u;
    cf_bool found = CF_FALSE;

    while (found == CF_FALSE) {
        const void* at;
        size_t      part;
        cf_bool     full = CF_FALSE;

        if (!cfi_view_has(&s->b.v, 1u)) {
            return sm_short(s, start, "the document ends inside a string");
        }
        part = cfi_view_left(&s->b.v);
        at   = memchr(s->b.v.p, (int)SM_END, part);
        if (at != NULL) {
            part  = (size_t)((const unsigned char*)at - s->b.v.p);
            found = CF_TRUE;
        }
        have += cfi_view_gather(&s->b.v, s->b.out, g, have, (cf_u64)part, &full);
        if (full != CF_FALSE) {
            return cf_error_set(s->b.err, CF_E_MEMORY, NULL, s->b.name,
                                "no room to decode a Smile string");
        }
    }
    if (!cfi_view_has(&s->b.v, 1u)) {
        return sm_short(s, start, "the document ends inside a string");
    }
    s->b.v.p = &s->b.v.p[1]; /* the mark */
    *n       = have;
    return CF_TRUE;
}

/* A string to its end mark. */
static cf_bool sm_long(sm_scan* s, size_t start, cfi_gather* g, const char** p,
                       size_t* n) {
    if (cfi_streamed(s->b.v.w)) {
        if (!sm_gather(s, start, g, n)) {
            return CF_FALSE;
        }
        *p = g->p;
    } else {
        const void* at = memchr(s->b.v.p, (int)SM_END, cfi_view_left(&s->b.v));

        if (at == NULL) {
            return sm_short(s, start, "the document ends inside a string");
        }
        *p       = (const char*)s->b.v.p;
        *n       = (size_t)((const unsigned char*)at - s->b.v.p);
        s->b.v.p = &((const unsigned char*)at)[1];
    }
    if (!cf_text_is_utf8(*p, *n)) {
        return cfi_bin_fail(&s->b, start, CF_REASON_UTF8, "a string that is not UTF-8");
    }
    return CF_TRUE;
}

/* A zigzag integer of `most` bytes at the most and `bits` bits: seven in each byte,
   six in the last, which is marked. */
static cf_bool sm_vint(sm_scan* s, size_t start, unsigned most, unsigned bits,
                       cf_i64* i) {
    cf_u64   z = 0u;
    unsigned c = 0u;
    unsigned n = 0u;
    cf_u64   half;

    do {
        const unsigned width = (n == (most - 1u)) ? 6u : 7u;

        if (!sm_next(s, start, &c)) {
            return CF_FALSE;
        }
        ++n;
        if ((n == most) && (c < 0x80u)) {
            break;
        }
        if (c >= 0x80u) {
            if ((z >> (bits - 6u)) != 0u) {
                break;
            }
            z    = (z << 6) | (cf_u64)(c & 0x3Fu);
            half = z >> 1;
            *i   = ((z & 1u) != 0u) ? (-(cf_i64)half - 1) : (cf_i64)half;
            return CF_TRUE;
        }
        if ((z >> (bits - width)) != 0u) {
            break;
        }
        z = (z << 7) | (cf_u64)c;
    } while (n < most);
    return cfi_bin_fail(&s->b, start, CF_REASON_NUMBER_RANGE,
                        "an integer longer than its type");
}

#if CF_WITH_REAL
/* `n` bytes of seven bits; what the first has over the number's width is no part of
   it. */
static cf_bool sm_real(sm_scan* s, size_t start, size_t n, const char* name,
                       size_t nlen) {
    cf_u64   bits = 0u;
    unsigned all  = 0u;
    size_t   i;

    if (!cfi_view_has(&s->b.v, n)) {
        return sm_short(s, start, "the document ends inside a value");
    }
    for (i = 0; i < n; ++i) {
        all |= (unsigned)s->b.v.p[i];
        bits = ((bits & (~(cf_u64)0 >> 7)) << 7) | (cf_u64)(s->b.v.p[i] & 0x7Fu);
    }
    s->b.v.p = &s->b.v.p[n];
    if (all >= 0x80u) {
        return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX,
                            "a number with a byte past 7f in it");
    }
    return cfi_bin_real(&s->b, start,
                        (n == 5u) ? cf_f64_from_f32_bits((cf_u32)(bits & 0xFFFFFFFFu))
                                  : cf_f64_from_bits(bits),
                        name, nlen);
}
#endif

/* ------------------------------------------------------------------ *
 * Values
 * ------------------------------------------------------------------ */

static cf_bool sm_open(sm_scan* s, size_t start, cf_bool array, const char* name,
                       size_t nlen) {
    const cf_doc_sink* out = s->b.out;
    cf_bool            opened;

    if ((s->depth + 1) >= CF_MAX_DEPTH) {
        return cfi_bin_deep(&s->b, start);
    }
    opened = (array != CF_FALSE) ? out->begin_array(out->ctx, name, nlen)
                                 : out->begin_table(out->ctx, name, nlen);
    if (!opened) {
        return cfi_bin_refused(&s->b, start, name, nlen);
    }
    ++s->depth;
    s->array[s->depth] = (array != CF_FALSE) ? (char)1 : (char)0;
    return CF_TRUE;
}

static cf_bool sm_text(sm_scan* s, size_t start, const char* name, size_t nlen,
                       const char* p, size_t n) {
    cf_value v;

    cf_value_text(&v, p, n);
    return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
}

static cf_bool sm_int(sm_scan* s, size_t start, const char* name, size_t nlen,
                      cf_i64 i) {
    cf_value v;

    cf_value_int(&v, i);
    return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
}

static cf_bool sm_unused(sm_scan* s, size_t start, unsigned c) {
    return sm_number(s, start, CF_REASON_SYNTAX, "a byte that begins nothing here,", c);
}

/* Tokens 20 to 3f: the values without a string. */
static cf_bool sm_simple(sm_scan* s, size_t start, unsigned c, const char* name,
                         size_t nlen) {
    cf_i64   i = 0;
    cf_value v;

    switch (c) {
    case 0x20u:
        return sm_text(s, start, name, nlen, "", 0u);
    case 0x21u:
        cf_value_null(&v);
        return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
    case 0x22u:
    case 0x23u:
        cf_value_bool(&v, (c == 0x23u) ? CF_TRUE : CF_FALSE);
        return cfi_bin_emit(&s->b, start, name, nlen, &v, CF_FALSE);
    case 0x24u:
        return (sm_vint(s, start, 5u, 32u, &i) && sm_int(s, start, name, nlen, i))
                   ? CF_TRUE
                   : CF_FALSE;
    case 0x25u:
        return (sm_vint(s, start, 10u, 64u, &i) && sm_int(s, start, name, nlen, i))
                   ? CF_TRUE
                   : CF_FALSE;
    case 0x26u:
        return cfi_bin_fail(&s->b, start, CF_REASON_NUMBER_RANGE,
                            "a big integer, past 64 bits signed");
    case 0x28u:
    case 0x29u:
#if CF_WITH_REAL
        return sm_real(s, start, (c == 0x28u) ? 5u : 10u, name, nlen);
#else
        return sm_kind(s, start, "this build has no floating point support");
#endif
    case 0x2Au:
        return sm_kind(s, start,
                       "a big decimal, which a configuration has no type for");
    default:
        return sm_unused(s, start, c);
    }
}

/* Tokens e0 to ff: long strings, references, containers. */
static cf_bool sm_marked(sm_scan* s, size_t start, unsigned c, const char* name,
                         size_t nlen) {
    const char* p = NULL;
    size_t      n = 0u;

    if ((c == 0xF8u) || (c == 0xFAu)) {
        return sm_open(s, start, (c == 0xF8u) ? CF_TRUE : CF_FALSE, name, nlen);
    }
    if ((c == 0xE0u) || (c == 0xE4u)) {
        return (sm_long(s, start, &s->b.text, &p, &n) &&
                sm_text(s, start, name, nlen, p, n))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if ((c >= 0xECu) && (c <= 0xEFu)) {
        return (sm_shared_long(s, start, &s->texts, c & 3u, 31u, &p, &n) &&
                sm_text(s, start, name, nlen, p, n))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if ((c == 0xE8u) || (c == 0xFDu)) {
        return sm_kind(s, start,
                       "a byte string, which a configuration has no type for");
    }
    return sm_unused(s, start, c);
}

/* The value whose first byte `c` was read. */
static cf_bool sm_value(sm_scan* s, size_t start, unsigned c, const char* name,
                        size_t nlen) {
    const char*  p   = NULL;
    size_t       n   = 0u;
    const size_t low = (size_t)(c & 0x1Fu);
    cf_bool      ok;

    switch (c >> 5) {
    case 0u:
        if (c == 0u) {
            return sm_unused(s, start, c);
        }
        ok = sm_shared(s, start, &s->texts, c - 1u, &p, &n);
        break;
    case 1u:
        return sm_simple(s, start, c, name, nlen);
    case 2u:
        ok = sm_sized(s, start, low + 1u, &s->texts, &s->b.text, &p, &n);
        break;
    case 3u:
        ok = sm_sized(s, start, low + 33u, &s->texts, &s->b.text, &p, &n);
        break;
    case 4u:
        ok = sm_sized(s, start, low + 2u, &s->texts, &s->b.text, &p, &n);
        break;
    case 5u:
        ok = sm_sized(s, start, low + 34u, &s->texts, &s->b.text, &p, &n);
        break;
    case 6u:
        return sm_int(s, start, name, nlen,
                      ((c & 1u) != 0u) ? (-(cf_i64)(low >> 1) - 1)
                                       : (cf_i64)(low >> 1));
    default:
        return sm_marked(s, start, c, name, nlen);
    }
    return ((ok != CF_FALSE) && sm_text(s, start, name, nlen, p, n)) ? CF_TRUE
                                                                     : CF_FALSE;
}

/* The name whose first byte `c` was read. */
static cf_bool sm_name(sm_scan* s, size_t start, unsigned c, const char** p,
                       size_t* n) {
    if ((c >= 0x40u) && (c <= 0x7Fu)) {
        return sm_shared(s, start, &s->names, c - 0x40u, p, n);
    }
    if ((c >= 0x80u) && (c <= 0xF7u)) {
        const size_t size = (c < 0xC0u) ? ((size_t)c - 0x7Fu) : ((size_t)c - 0xBEu);

        return sm_sized(s, start, size, &s->names, &s->b.key, p, n);
    }
    if ((c >= 0x30u) && (c <= 0x33u)) {
        return sm_shared_long(s, start, &s->names, c & 3u, 64u, p, n);
    }
    if (c == 0x34u) {
        if (!sm_long(s, start, &s->b.key, p, n)) {
            return CF_FALSE;
        }
        sm_keep(s, &s->names, *p, *n);
        return CF_TRUE;
    }
    if (c == 0x20u) {
        *p = "";
        *n = 0u;
        return CF_TRUE;
    }
    return sm_unused(s, start, c);
}

/* The tokens, to the end of the top. */
static cf_bool sm_items(sm_scan* s) {
    while (s->depth >= 0) {
        const cf_bool array = (s->array[s->depth] != (char)0) ? CF_TRUE : CF_FALSE;
        size_t        start = sm_at(s);
        const char*   key   = NULL;
        size_t        klen  = 0u;
        unsigned      c     = 0u;

        if (!sm_next(s, start, &c)) {
            return CF_FALSE;
        }
        if (c == ((array != CF_FALSE) ? 0xF9u : 0xFBu)) {
            --s->depth;
            if (!s->b.out->end(s->b.out->ctx)) {
                return cfi_bin_unrecorded(&s->b);
            }
        } else {
            if (array == CF_FALSE) {
                if (!sm_name(s, start, c, &key, &klen)) {
                    return CF_FALSE;
                }
                start = sm_at(s);
                if (!sm_next(s, start, &c)) {
                    return CF_FALSE;
                }
            }
            if (!sm_value(s, start, c, key, klen)) {
                return CF_FALSE;
            }
        }
    }
    return CF_TRUE;
}

/* The four bytes a document begins with. */
static cf_bool sm_header(sm_scan* s) {
    unsigned flags;

    if (!cfi_view_has(&s->b.v, 1u)) {
        if (!cfi_view_ended(&s->b.v)) {
            return CF_FALSE;
        }
        (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                           "%s: the document is empty", s->b.name);
        cf_error_place_at(s->b.err, CF_REASON_EMPTY, 0, 0, 0);
        return CF_FALSE;
    }
    if (!cfi_view_has(&s->b.v, 4u) && !cfi_view_ended(&s->b.v)) {
        return CF_FALSE;
    }
    if ((cfi_view_left(&s->b.v) < 4u) || (memcmp(s->b.v.p, ":)\n", 3u) != 0)) {
        return cfi_bin_fail(&s->b, 0u, CF_REASON_SYNTAX,
                            "a Smile document begins with 3a 29 0a and a byte of "
                            "flags");
    }
    flags = (unsigned)s->b.v.p[3];
    if ((flags >> 4) != 0u) {
        return sm_number(s, 3u, CF_REASON_UNSUPPORTED, "a Smile version of",
                         flags >> 4);
    }
    if ((flags & 8u) != 0u) {
        return cfi_bin_fail(&s->b, 3u, CF_REASON_SYNTAX, "a flag that has no meaning");
    }
    s->names.on = ((flags & 1u) != 0u) ? CF_TRUE : CF_FALSE;
    s->texts.on = ((flags & 2u) != 0u) ? CF_TRUE : CF_FALSE;
    s->b.v.p    = &s->b.v.p[4];
    return CF_TRUE;
}

/* The document, its bytes at the cursor: the header, an object, and the mark of the
   end, which may be there. */
static cf_bool sm_document(sm_scan* s) {
    size_t   start;
    unsigned c = 0u;

    s->depth = -1;
    (void)memset(&s->names, 0, sizeof s->names);
    (void)memset(&s->texts, 0, sizeof s->texts);
    if (!sm_header(s)) {
        return CF_FALSE;
    }
    start = sm_at(s);
    if (!sm_next(s, start, &c)) {
        return CF_FALSE;
    }
    if (c != 0xFAu) {
        return cfi_bin_fail(&s->b, start, CF_REASON_TOP_LEVEL,
                            (c == 0xF8u)
                                ? "a configuration is an object at the top, and this "
                                  "is an array"
                                : "a configuration is an object at the top, and this "
                                  "is another value");
    }
    if (!sm_open(s, start, CF_FALSE, NULL, 0u) || !sm_items(s)) {
        return CF_FALSE;
    }
    if (cfi_view_has(&s->b.v, 1u) && (*s->b.v.p == 0xFFu)) {
        s->b.v.p = &s->b.v.p[1];
    }
    return cfi_bin_end(&s->b);
}

static cf_bool sm_decode_with(const cf_blob* in, const cf_doc_sink* out,
                              cf_bool writeback, cf_error* err) {
    sm_scan s;

    cfi_bin_blob(&s.b, in, out, "Smile", "<smile>", err);
    s.b.writeback = writeback;
    return sm_document(&s);
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool sm_decode_stream(const cf_codec* self, cf_feed* in,
                                const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    sm_scan    s;

    (void)self;
    return (cfi_bin_feed(&s.b, &w, in, out, "Smile", err) && sm_document(&s))
               ? CF_TRUE
               : CF_FALSE;
}
#define SM_STREAM sm_decode_stream
#else
#define SM_STREAM NULL
#endif

static cf_bool sm_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    return sm_decode_with(in, out, CF_FALSE, err);
}

#if CF_WITH_EMIT
cf_bool cfi_smile_decode_writeback(const cf_blob* in, const cf_doc_sink* out,
                                   cf_error* err) {
    return sm_decode_with(in, out, CF_TRUE, err);
}

const cf_codec cf_codec_smile = {sizeof(cf_codec),
                                 "smile",
                                 ".smile;.sml",
                                 CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                     CF_CODEC_ARRAYS | CF_CODEC_BINARY,
                                 sm_decode,
                                 cfi_smile_encoder,
                                 sizeof(sm_enc),
                                 NULL,
                                 NULL,
                                 SM_STREAM};

#else /* read only */

const cf_codec cf_codec_smile = {sizeof(cf_codec),
                                 "smile",
                                 ".smile;.sml",
                                 CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS |
                                     CF_CODEC_BINARY,
                                 sm_decode,
                                 NULL,
                                 0,
                                 NULL,
                                 NULL,
                                 SM_STREAM};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_SMILE */
