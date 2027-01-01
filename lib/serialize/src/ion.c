/*
 * ion.c - Amazon Ion 1.0, the binary encoding (amazon-ion.github.io/ion-docs): the
 * reader and the codec's table; the writer is ion_emit.c. C89.
 *
 * A version marker, then values, each a byte with its type and its length in it
 * (D-142). The names of a struct, and symbols, are numbers in a table: nine that Ion
 * has itself and those of the symbol table that the document begins with. A decimal,
 * which is what Ion makes of 1.5, is read as JSON reads the same number. A
 * timestamp is its text (D-326). Blobs, clobs and S-expressions are refused by their
 * names; annotations are read past, and so is padding. Infinity and NaN are text, typed
 * by the contract (D-62). A later duplicate name wins.
 *
 * Every value is placed by the byte it starts at, "<name>, byte <n>", counted from 0.
 * Strings and names are slices of the document.
 *
 * The containers that are open are held in a table and not on the call stack, each by
 * the byte it ends at, which nothing in it may pass.
 */

#include "codecs_internal.h"
#include "binscan_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "ion_internal.h"
#include "number_internal.h"
#include "window_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_ION

/* The types of a value: the high four bits of its first byte. */
enum {
    ION_NULL       = 0,
    ION_BOOL       = 1,
    ION_INT        = 2,
    ION_NEGATIVE   = 3,
    ION_FLOAT      = 4,
    ION_DECIMAL    = 5,
    ION_TIMESTAMP  = 6,
    ION_SYMBOL     = 7,
    ION_STRING     = 8,
    ION_CLOB       = 9,
    ION_BLOB       = 10,
    ION_LIST       = 11,
    ION_SEXP       = 12,
    ION_STRUCT     = 13,
    ION_ANNOTATION = 14
};

#define ION_TOP (~(size_t)0)     /* where the document ends: its bytes say it */
#define ION_NO_TEXT (~(size_t)0) /* the length of a symbol that has none */
#define ION_SYSTEM 10u           /* the first symbol of a document's own */
#define ION_TABLE 3u             /* $ion_symbol_table */
#define ION_IMPORTS 6u
#define ION_SYMBOLS 7u
#define ION_LENGTHMAX (((cf_u64)1 << 63) - 1u)

/* The first byte of a value, and its length. */
typedef struct ion_head {
    size_t   start;
    cf_u64   len;
    unsigned type;
    cf_bool  null;
    cf_bool  pad; /* bytes that are no value */
} ion_head;

typedef struct ion_level {
    size_t  end;
    cf_bool list;
} ion_level;

typedef struct ion_scan {
    cfi_bin    b;
    unsigned   numbers; /* CF_NUMBERS_* the sink asked for */
    int        depth;   /* of `level`, -1 at the top */
    cfi_seen   symbols; /* from ION_SYSTEM on */
    ion_level* level;   /* b.most of them, the sink's */
} ion_scan;

static size_t ion_at(const ion_scan* s) {
    return cfi_view_at(&s->b.v);
}

static cf_bool ion_bad(ion_scan* s, size_t start, const char* what) {
    return cfi_bin_fail(&s->b, start, CF_REASON_SYNTAX, what);
}

static cf_bool ion_kind(ion_scan* s, size_t start, const char* what) {
    return cfi_bin_fail(&s->b, start, CF_REASON_UNSUPPORTED, what);
}

static cf_bool ion_longer(ion_scan* s, size_t start) {
    return ion_bad(s, start, "a value longer than what holds it");
}

/* ------------------------------------------------------------------ *
 * Heads
 * ------------------------------------------------------------------ */

/* An unsigned number of seven bits a byte, the last marked, before `end`. */
static cf_bool ion_varuint(ion_scan* s, size_t start, size_t end, cf_u64* out) {
    cf_u64   v = 0u;
    unsigned c = 0u;

    while (c < 0x80u) {
        if (ion_at(s) >= end) {
            return ion_longer(s, start);
        }
        if (!cfi_bin_next(&s->b, start, &c)) {
            return CF_FALSE;
        }
        if (v > (ION_LENGTHMAX >> 7)) {
            return cfi_bin_fail(&s->b, start, CF_REASON_TOO_LONG,
                                "a length or a symbol past 63 bits");
        }
        v = (v << 7) | (cf_u64)(c & 0x7Fu);
    }
    *out = v;
    return CF_TRUE;
}

/* Whether a type has a value of this length: `low` is the low four bits. */
static cf_bool ion_length_is_said(ion_scan* s, const ion_head* h, unsigned low) {
    cf_bool ok = CF_TRUE;

    switch (h->type) {
    case ION_BOOL:
        ok = ((low <= 1u) || (low == 15u)) ? CF_TRUE : CF_FALSE;
        break;
    case ION_FLOAT:
        ok = ((low == 0u) || (low == 4u) || (low == 8u) || (low == 15u)) ? CF_TRUE
                                                                         : CF_FALSE;
        break;
    case ION_ANNOTATION:
        if (low == 0u) {
            return ion_bad(s, h->start, "a version marker inside a value");
        }
        ok = ((low >= 3u) && (low != 15u)) ? CF_TRUE : CF_FALSE;
        break;
    case 15u:
        return ion_bad(s, h->start, "a value of the reserved type 15");
    default:
        break;
    }
    return (ok != CF_FALSE)
               ? CF_TRUE
               : ion_bad(s, h->start, "a length that values of the type do not have");
}

/* A value's first byte and its length, which nothing past `end` belongs to. */
static cf_bool ion_header(ion_scan* s, size_t end, ion_head* h) {
    unsigned c = 0u;
    unsigned low;

    h->start = ion_at(s);
    h->type  = 0u;
    h->null  = CF_FALSE;
    h->pad   = CF_FALSE;
    h->len   = 0u;
    if (h->start >= end) {
        return ion_longer(s, h->start);
    }
    if (!cfi_bin_next(&s->b, h->start, &c)) {
        return CF_FALSE;
    }
    low     = c & 15u;
    h->type = c >> 4;
    h->null = (low == 15u) ? CF_TRUE : CF_FALSE;
    h->pad  = ((h->type == (unsigned)ION_NULL) && (low != 15u)) ? CF_TRUE : CF_FALSE;
    if (!ion_length_is_said(s, h, low)) {
        return CF_FALSE;
    }
    if (h->type == (unsigned)ION_BOOL) {
        h->len = 0u; /* `low` is its value */
    } else if ((low == 14u) || ((h->type == (unsigned)ION_STRUCT) && (low == 1u))) {
        if (!ion_varuint(s, h->start, end, &h->len)) {
            return CF_FALSE;
        }
        if ((low == 1u) && (h->len == 0u)) {
            return ion_bad(s, h->start, "a sorted struct with nothing in it");
        }
    } else if (low != 15u) {
        h->len = (cf_u64)low;
    } else {
        /* a null */
    }
    if (h->len > (cf_u64)(end - ion_at(s))) {
        return ion_longer(s, h->start);
    }
    if ((h->type == (unsigned)ION_BOOL) && (h->null == CF_FALSE)) {
        h->len = (cf_u64)low;
    }
    return CF_TRUE;
}

/* The next `n` bytes, read past. */
static cf_bool ion_skip(ion_scan* s, size_t start, cf_u64 n) {
    cf_u64 left = n;

    while (left != 0u) {
        size_t part;

        if (!cfi_view_has(&s->b.v, 1u)) {
            return cfi_bin_fail(&s->b, start, CF_REASON_TRUNCATED,
                                "the document ends inside a value");
        }
        part = cfi_view_left(&s->b.v);
        if ((cf_u64)part > left) {
            part = (size_t)left;
        }
        s->b.v.p = &s->b.v.p[part];
        left -= (cf_u64)part;
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Symbols
 * ------------------------------------------------------------------ */

static const char* const ion_system[ION_SYSTEM] = {
    NULL,      "$ion",    "$ion_1_0", "$ion_symbol_table",       "name", "version",
    "imports", "symbols", "max_id",   "$ion_shared_symbol_table"};

/* Whether the table has the symbol. */
static cf_bool ion_known(ion_scan* s, size_t start, cf_u64 sid) {
    if (s->symbols.lost != CF_FALSE) {
        return cfi_bin_fail(&s->b, start, CF_REASON_STORAGE,
                            "an Ion document with symbols of its own needs work "
                            "storage of its sink, which lends none");
    }
    if (sid < ((cf_u64)s->symbols.n + (cf_u64)ION_SYSTEM)) {
        return CF_TRUE;
    }
    return cfi_bin_fail_u(&s->b, start, CF_REASON_SYNTAX,
                          "a symbol that no table defines, number", sid);
}

/* A symbol's text. */
static cf_bool ion_symbol(ion_scan* s, size_t start, cf_u64 sid, const char** p,
                          size_t* n) {
    if (!ion_known(s, start, sid)) {
        return CF_FALSE;
    }
    if (sid >= (cf_u64)ION_SYSTEM) {
        cfi_seen_get(&s->b, &s->symbols, (size_t)(sid - (cf_u64)ION_SYSTEM), p, n);
    } else {
        *p = ion_system[(size_t)sid];
        *n = (*p != NULL) ? strlen(*p) : ION_NO_TEXT;
    }
    return (*n != ION_NO_TEXT)
               ? cfi_bin_share(&s->b, start, *n)
               : ion_kind(s, start,
                          "a symbol without a text, which a configuration does not "
                          "hold");
}

/* The annotations of a wrapper, whose own head was read: past them to the head of
   the value they are on, which has to end where the wrapper does. `first` is the
   first of them. */
static cf_bool ion_unwrap(ion_scan* s, ion_head* h, cf_u64* first) {
    const size_t start = h->start;
    const size_t end   = ion_at(s) + (size_t)h->len;
    cf_u64       size  = 0u;
    cf_bool      any   = CF_FALSE;
    size_t       stop;

    if (!ion_varuint(s, start, end, &size)) {
        return CF_FALSE;
    }
    if ((size == 0u) || (size >= (cf_u64)(end - ion_at(s)))) {
        return ion_bad(s, start, "annotations without a value, or without any");
    }
    stop = ion_at(s) + (size_t)size;
    while (ion_at(s) < stop) {
        cf_u64 sid = 0u;

        if (!ion_varuint(s, start, stop, &sid) || !ion_known(s, start, sid)) {
            return CF_FALSE;
        }
        if (any == CF_FALSE) {
            *first = sid;
            any    = CF_TRUE;
        }
    }
    if (!ion_header(s, end, h)) {
        return CF_FALSE;
    }
    if ((h->type == (unsigned)ION_ANNOTATION) || (h->pad != CF_FALSE)) {
        return ion_bad(s, start, "annotations on annotations, or on padding");
    }
    if ((h->type != (unsigned)ION_BOOL) && ((ion_at(s) + (size_t)h->len) != end)) {
        return ion_bad(s, start, "annotations longer than their value");
    }
    if ((h->type == (unsigned)ION_BOOL) && (ion_at(s) != end)) {
        return ion_bad(s, start, "annotations longer than their value");
    }
    h->start = start;
    return CF_TRUE;
}

/* The bytes that a value has after its head. */
static cf_u64 ion_body(const ion_head* h) {
    return (h->type == (unsigned)ION_BOOL) ? 0u : h->len;
}

/* The list of a symbol table's own texts. What is no string is a symbol without a
   text, as the specification has it. */
static cf_bool ion_add_symbols(ion_scan* s, const ion_head* list) {
    const size_t end = ion_at(s) + (size_t)list->len;

    while (ion_at(s) < end) {
        const char* p     = NULL;
        size_t      n     = 0u;
        cf_u64      first = 0u;
        ion_head    h;

        if (!ion_header(s, end, &h) ||
            ((h.type == (unsigned)ION_ANNOTATION) && !ion_unwrap(s, &h, &first))) {
            return CF_FALSE;
        }
        if ((h.type == (unsigned)ION_STRING) && (h.null == CF_FALSE)) {
            if (!cfi_bin_text(&s->b, h.start, h.len, &s->b.text, CF_FALSE, &p, &n)) {
                return CF_FALSE;
            }
            cfi_seen_keep(&s->b, &s->symbols, p, n);
        } else {
            if (!ion_skip(s, h.start, ion_body(&h))) {
                return CF_FALSE;
            }
            if (h.pad == CF_FALSE) {
                cfi_seen_keep(&s->b, &s->symbols, (const char*)s->b.v.base, 0u);
                if (s->symbols.lost == CF_FALSE) {
                    s->symbols.is[s->symbols.n - 1u].n = ION_NO_TEXT;
                }
            }
        }
    }
    return CF_TRUE;
}

/* A symbol table's imports: the table before it, or none. */
static cf_bool ion_imports(ion_scan* s, const ion_head* h, cf_bool* append) {
    const size_t end = ion_at(s) + (size_t)ion_body(h);

    if ((h->type == (unsigned)ION_SYMBOL) && (h->len != 0u) && (h->len <= 8u)) {
        cf_u64 sid = 0u;

        if (!cfi_bin_big(&s->b, h->start, (size_t)h->len, &sid)) {
            return CF_FALSE;
        }
        *append = (sid == (cf_u64)ION_TABLE) ? CF_TRUE : CF_FALSE;
        return CF_TRUE;
    }
    if (h->type != (unsigned)ION_LIST) {
        return ion_skip(s, h->start, ion_body(h));
    }
    while (ion_at(s) < end) {
        cf_u64   first = 0u;
        ion_head item;

        if (!ion_header(s, end, &item) || ((item.type == (unsigned)ION_ANNOTATION) &&
                                           !ion_unwrap(s, &item, &first))) {
            return CF_FALSE;
        }
        if ((item.type == (unsigned)ION_STRUCT) && (item.null == CF_FALSE)) {
            return ion_kind(s, item.start,
                            "a shared symbol table, which this reader does not read");
        }
        if (!ion_skip(s, item.start, ion_body(&item))) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* A symbol table of the document, its struct's head read: its texts take the place of
   those before, or join them. */
static cf_bool ion_symbol_table(ion_scan* s, const ion_head* table) {
    const size_t end     = ion_at(s) + (size_t)table->len;
    const size_t before  = s->symbols.n;
    cf_bool      append  = CF_FALSE;
    cf_bool      imports = CF_FALSE;
    cf_bool      symbols = CF_FALSE;

    while (ion_at(s) < end) {
        const size_t start = ion_at(s);
        cf_u64       sid   = 0u;
        cf_u64       first = 0u;
        cf_bool      ok;
        ion_head     h;

        if (!ion_varuint(s, start, end, &sid) || !ion_known(s, start, sid) ||
            !ion_header(s, end, &h) ||
            ((h.type == (unsigned)ION_ANNOTATION) && !ion_unwrap(s, &h, &first))) {
            return CF_FALSE;
        }
        if ((h.pad == CF_FALSE) && (sid == (cf_u64)ION_IMPORTS)) {
            if (imports != CF_FALSE) {
                return ion_bad(s, start, "a symbol table with two imports");
            }
            imports = CF_TRUE;
            ok      = ion_imports(s, &h, &append);
        } else if ((h.pad == CF_FALSE) && (sid == (cf_u64)ION_SYMBOLS)) {
            if (symbols != CF_FALSE) {
                return ion_bad(s, start, "a symbol table with two lists of symbols");
            }
            symbols = CF_TRUE;
            ok = (h.type == (unsigned)ION_LIST) ? ion_add_symbols(s, &h)
                                                : ion_skip(s, h.start, ion_body(&h));
        } else {
            ok = ion_skip(s, h.start, ion_body(&h));
        }
        if (ok == CF_FALSE) {
            return CF_FALSE;
        }
    }
    if ((append == CF_FALSE) && (before != 0u) && (s->symbols.lost == CF_FALSE)) {
        (void)memmove(s->symbols.is, &s->symbols.is[before],
                      (s->symbols.n - before) * sizeof s->symbols.is[0]);
        s->symbols.n -= before;
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Numbers
 * ------------------------------------------------------------------ */

/* The magnitude of `n` bytes, 64 bits of it at the most. */
static cf_bool ion_magnitude(ion_scan* s, size_t start, cf_u64 n, const char* what,
                             cf_u64* out) {
    cf_u64 v    = 0u;
    cf_u64 left = n;

    while (left != 0u) {
        unsigned c = 0u;

        if (!cfi_bin_next(&s->b, start, &c)) {
            return CF_FALSE;
        }
        if ((v >> 56) != 0u) {
            return cfi_bin_fail(&s->b, start, CF_REASON_NUMBER_RANGE, what);
        }
        v = (v << 8) | (cf_u64)c;
        --left;
    }
    *out = v;
    return CF_TRUE;
}

static cf_bool ion_int(ion_scan* s, const ion_head* h, cf_value* v) {
    static const char what[] =
        "an integer past 64 bits signed, which a configuration does not hold";
    const cf_u64 most = ~(cf_u64)0 >> 1;
    cf_u64       u    = 0u;

    if (!ion_magnitude(s, h->start, h->len, what, &u)) {
        return CF_FALSE;
    }
    if (h->type == (unsigned)ION_INT) {
        if (u > most) {
            return cfi_bin_fail(&s->b, h->start, CF_REASON_NUMBER_RANGE, what);
        }
        cf_value_int(v, (cf_i64)u);
    } else {
        if (u == 0u) {
            return ion_bad(s, h->start, "a negative zero as an integer");
        }
        if ((u - 1u) > most) {
            return cfi_bin_fail(&s->b, h->start, CF_REASON_NUMBER_RANGE, what);
        }
        cf_value_int(v, -(cf_i64)(u - 1u) - 1);
    }
    return CF_TRUE;
}

/* The exponent of a decimal, or an offset in minutes: seven bits a byte, the last
   marked, the first with a sign. One past what any real has is as good as any other.
   `minus` is its sign, which a zero has too. */
static cf_bool ion_exponent(ion_scan* s, size_t start, size_t end, cf_i64* e,
                            cf_bool* sign) {
    cf_i64   v     = 0;
    cf_bool  minus = CF_FALSE;
    cf_bool  first = CF_TRUE;
    unsigned c     = 0u;

    while (c < 0x80u) {
        if (ion_at(s) >= end) {
            return ion_longer(s, start);
        }
        if (!cfi_bin_next(&s->b, start, &c)) {
            return CF_FALSE;
        }
        if (first != CF_FALSE) {
            minus = ((c & 0x40u) != 0u) ? CF_TRUE : CF_FALSE;
            v     = (cf_i64)(c & 0x3Fu);
            first = CF_FALSE;
        } else if (v < 100000) {
            v = (v * 128) + (cf_i64)(c & 0x7Fu);
        } else {
            /* past any real already */
        }
    }
    *sign = minus;
    *e    = (minus != CF_FALSE) ? -v : v;
    return CF_TRUE;
}

/* A field of a timestamp, or its last. */
static cf_bool ion_field(ion_scan* s, size_t start, size_t end, int* out) {
    cf_u64 v = 0u;

    if (!ion_varuint(s, start, end, &v)) {
        return CF_FALSE;
    }
    *out = (v > 9999u) ? 10000 : (int)v;
    return CF_TRUE;
}

/* The fraction of a second, as a decimal: a sum of nanoseconds under a second. */
static cf_bool ion_fraction(ion_scan* s, size_t start, size_t end, cf_u32* out) {
    static const char what[] = "a timestamp's fraction that is not under a second";
    cf_i64            e      = 0;
    cf_u64            u      = 0u;
    cf_bool           minus  = CF_FALSE;

    if (!ion_exponent(s, start, end, &e, &minus)) {
        return CF_FALSE;
    }
    if (ion_at(s) < end) {
        const size_t n = end - ion_at(s); /* 1 at least */

        if ((n - 1u) > 7u) {
            return cfi_bin_fail(&s->b, start, CF_REASON_NUMBER_RANGE,
                                "a timestamp finer than a nanosecond, which a "
                                "configuration does not hold");
        }
        if (!cfi_bin_big(&s->b, start, n, &u)) {
            return CF_FALSE;
        }
        if ((u >> ((8u * (unsigned)n) - 1u)) != 0u) {
            return ion_bad(s, start, "a timestamp's fraction with a sign");
        }
    }
    while ((u != 0u) && (e < -9) && ((u % 10u) == 0u)) {
        u /= 10u;
        ++e;
    }
    if (u == 0u) {
        *out = 0u;
        return CF_TRUE;
    }
    if (e >= 0) {
        return ion_bad(s, start, what);
    }
    if (e < -9) {
        return cfi_bin_fail(&s->b, start, CF_REASON_NUMBER_RANGE,
                            "a timestamp finer than a nanosecond, which a "
                            "configuration does not hold");
    }
    while ((e > -9) && (u < 1000000000u)) {
        u *= 10u;
        --e;
    }
    if ((e != -9) || (u > 999999999u)) {
        return ion_bad(s, start, what);
    }
    *out = (cf_u32)u;
    return CF_TRUE;
}

/* A timestamp: its offset, and its parts in UTC, as many as it is precise to. As a text
   it stands in its own offset. */
static cf_bool ion_timestamp(ion_scan* s, const ion_head* h, const char* name,
                             size_t nlen) {
    const size_t end    = ion_at(s) + (size_t)h->len;
    cf_i64       offset = 0;
    cf_i64       at     = 0;
    cf_bool      minus  = CF_FALSE;
    int          part[6];
    size_t       n;
    char         t[CF_DATETIME_TEXT_MAX];
    size_t       len;
    cf_datetime  d;

    (void)memset(&d, 0, sizeof d);
    (void)memset(part, 0, sizeof part);
    if (!ion_exponent(s, h->start, end, &offset, &minus)) {
        return CF_FALSE;
    }
    for (n = 0; (n < 6u) && (ion_at(s) < end); ++n) {
        if (!ion_field(s, h->start, end, &part[n])) {
            return CF_FALSE;
        }
    }
    if ((n == 6u) && (ion_at(s) < end) &&
        !ion_fraction(s, h->start, end, &d.nanosecond)) {
        return CF_FALSE;
    }
    if ((n == 1u) || (n == 2u)) {
        return ion_kind(s, h->start,
                        "a timestamp of a year or a month alone, which is no date");
    }
    d.has    = CF_DATETIME_DATE | CF_DATETIME_TIME | CF_DATETIME_OFFSET;
    d.year   = part[0];
    d.month  = part[1];
    d.day    = part[2];
    d.hour   = part[3];
    d.minute = part[4];
    d.second = part[5];
    if ((n == 4u) || (d.year == 0) || (d.second > 59) || (offset > 1439) ||
        (offset < -1439) || !cf_datetime_to_unix(&d, &at)) {
        return ion_bad(s, h->start, "a timestamp that is no date and time");
    }
    if (n == 3u) {
        d.has = CF_DATETIME_DATE;
    } else {
        if (!cf_datetime_from_unix(at + (offset * 60), d.nanosecond, &d)) {
            return ion_bad(s, h->start, "a timestamp that is no date and time");
        }
        d.offset = (int)offset;
        if ((minus != CF_FALSE) && (offset == 0)) {
            d.has |= CF_DATETIME_NO_ZONE;
        }
    }
    len = cf_datetime_format(&d, t, sizeof t);
    return cfi_bin_date(&s->b, h->start, t, len, name, nlen);
}

#if CF_WITH_REAL
/* A decimal: an exponent, and an integer with its sign in the first bit. It is read
   as JSON's reader has the same digits (D-142). */
static cf_bool ion_decimal(ion_scan* s, const ion_head* h, const char* name,
                           size_t nlen) {
    static const char range[] =
        "a decimal out of a real's range, which a configuration does not hold";
    const size_t end = ion_at(s) + (size_t)h->len;
    char         t[64];
    cf_i64       e     = 0;
    cf_bool      minus = CF_FALSE;
    cf_u64       u     = 0u;
    unsigned     flags = 0u;
    double       d     = 0.0;
    size_t       n     = 0u;
    cf_bool      ok;

    if (h->len != 0u) {
        cf_u64 left;

        if (!ion_exponent(s, h->start, end, &e, &minus)) {
            return CF_FALSE;
        }
        left = (cf_u64)(end - ion_at(s));
        if (left != 0u) {
            unsigned c    = 0u;
            cf_u64   rest = 0u;

            if (!cfi_bin_next(&s->b, h->start, &c)) {
                return CF_FALSE;
            }
            if (c >= 0x80u) {
                t[n] = '-';
                ++n;
            }
            if (left > 8u) {
                return cfi_bin_fail(&s->b, h->start, CF_REASON_NUMBER_RANGE,
                                    "a decimal of more than 63 bits, which a "
                                    "configuration does not hold");
            }
            if (!ion_magnitude(s, h->start, left - 1u, range, &rest)) {
                return CF_FALSE;
            }
            u = ((cf_u64)(c & 0x7Fu) << (8u * (unsigned)(left - 1u))) | rest;
        }
    }
    n += cf_u64_to_text(u, &t[n], sizeof(t) - n);
    t[n] = 'e';
    ++n;
    n += cf_i64_to_text(e, &t[n], sizeof(t) - n);
    ok = cf_text_to_f64_flags(t, n, &d, NULL, &flags);
    if (((flags & CF_F64_UNDERFLOW) != 0u) &&
        ((s->numbers & CF_NUMBERS_NO_UNDERFLOW) != 0u)) {
        return cfi_bin_fail(&s->b, h->start, CF_REASON_NUMBER_RANGE,
                            CFI_UNDERFLOW_TEXT);
    }
    if (ok == CF_FALSE) {
        return cfi_bin_fail(&s->b, h->start, CF_REASON_NUMBER_RANGE, range);
    }
    return cfi_bin_real(&s->b, h->start, d, name, nlen);
}

static cf_bool ion_float(ion_scan* s, const ion_head* h, const char* name,
                         size_t nlen) {
    cf_u64 bits = 0u;

    if ((h->len != 0u) && !cfi_bin_big(&s->b, h->start, (size_t)h->len, &bits)) {
        return CF_FALSE;
    }
    return cfi_bin_real(&s->b, h->start,
                        (h->len == 4u) ? cf_f64_from_f32_bits((cf_u32)bits)
                                       : cf_f64_from_bits(bits),
                        name, nlen);
}
#endif

/* ------------------------------------------------------------------ *
 * Values
 * ------------------------------------------------------------------ */

static cf_bool ion_open(ion_scan* s, const ion_head* h, const char* name, size_t nlen) {
    const cf_doc_sink* out  = s->b.out;
    const cf_bool      list = (h->type == (unsigned)ION_LIST) ? CF_TRUE : CF_FALSE;
    cf_bool            opened;

    if ((s->depth + 1) >= s->b.most) {
        return cfi_bin_deep(&s->b, h->start);
    }
    opened = (list != CF_FALSE) ? out->begin_array(out->ctx, name, nlen)
                                : out->begin_table(out->ctx, name, nlen);
    if (!opened) {
        return cfi_bin_refused(&s->b, h->start, name, nlen);
    }
    ++s->depth;
    s->level[s->depth].end  = ion_at(s) + (size_t)h->len;
    s->level[s->depth].list = list;
    return CF_TRUE;
}

/* A value whose head was read, and which is no padding and no wrapper. */
static cf_bool ion_value(ion_scan* s, const ion_head* h, const char* name,
                         size_t nlen) {
    const char* p   = NULL;
    size_t      n   = 0u;
    cf_u64      sid = 0u;
    cf_value    v;

    if (h->null != CF_FALSE) {
        cf_value_null(&v);
        return cfi_bin_emit(&s->b, h->start, name, nlen, &v, CF_FALSE);
    }
    switch (h->type) {
    case ION_BOOL:
        cf_value_bool(&v, (h->len != 0u) ? CF_TRUE : CF_FALSE);
        break;
    case ION_INT:
    case ION_NEGATIVE:
        if (!ion_int(s, h, &v)) {
            return CF_FALSE;
        }
        break;
#if CF_WITH_REAL
    case ION_FLOAT:
        return ion_float(s, h, name, nlen);
    case ION_DECIMAL:
        return ion_decimal(s, h, name, nlen);
#else
    case ION_FLOAT:
    case ION_DECIMAL:
        return ion_kind(s, h->start, "this build has no floating point support");
#endif
    case ION_SYMBOL:
        if (!ion_magnitude(s, h->start, h->len, "a symbol past 64 bits", &sid) ||
            !ion_symbol(s, h->start, sid, &p, &n)) {
            return CF_FALSE;
        }
        cf_value_text(&v, p, n);
        break;
    case ION_STRING:
        if (!cfi_bin_text(&s->b, h->start, h->len, &s->b.text, CF_FALSE, &p, &n)) {
            return CF_FALSE;
        }
        cf_value_text(&v, p, n);
        break;
    case ION_LIST:
    case ION_STRUCT:
        return ion_open(s, h, name, nlen);
    case ION_TIMESTAMP:
        if (h->len < 2u) {
            return ion_bad(s, h->start, "a length that values of the type do not have");
        }
        return ion_timestamp(s, h, name, nlen);
    case ION_CLOB:
    case ION_BLOB:
        return ion_kind(s, h->start,
                        "a byte string, which a configuration has no type for");
    default:
        return ion_kind(s, h->start,
                        "an S-expression, which a configuration has no type for");
    }
    return cfi_bin_emit(&s->b, h->start, name, nlen, &v, CF_FALSE);
}

/* What the container that is open holds next. */
static cf_bool ion_item(ion_scan* s) {
    const ion_level* l     = &s->level[s->depth];
    const char*      key   = NULL;
    size_t           klen  = 0u;
    cf_u64           sid   = 0u;
    cf_u64           first = 0u;
    const size_t     start = ion_at(s);
    ion_head         h;

    if ((l->list == CF_FALSE) && !ion_varuint(s, start, l->end, &sid)) {
        return CF_FALSE;
    }
    if (!ion_header(s, l->end, &h)) {
        return CF_FALSE;
    }
    if (h.pad != CF_FALSE) {
        return ion_skip(s, h.start, h.len); /* whatever its name */
    }
    if ((l->list == CF_FALSE) && !ion_symbol(s, start, sid, &key, &klen)) {
        return CF_FALSE;
    }
    if ((h.type == (unsigned)ION_ANNOTATION) && !ion_unwrap(s, &h, &first)) {
        return CF_FALSE;
    }
    return ion_value(s, &h, key, klen);
}

/* What the top value holds, to its end. */
static cf_bool ion_items(ion_scan* s) {
    while (s->depth >= 0) {
        if (ion_at(s) >= s->level[s->depth].end) {
            --s->depth;
            if (!s->b.out->end(s->b.out->ctx)) {
                return cfi_bin_unrecorded(&s->b);
            }
        } else if (!ion_item(s)) {
            return CF_FALSE;
        } else {
            /* the next */
        }
    }
    return CF_TRUE;
}

/* The version marker at the cursor, its first byte seen: the symbols begin anew. */
static cf_bool ion_marker(ion_scan* s) {
    const size_t         start = ion_at(s);
    const unsigned char* p;

    if (!cfi_view_has(&s->b.v, 4u) && !cfi_view_ended(&s->b.v)) {
        return CF_FALSE;
    }
    p = s->b.v.p;
    if ((cfi_view_left(&s->b.v) < 4u) || (p[0] != 0xE0u) || (p[3] != 0xEAu)) {
        return ion_bad(s, start,
                       "an Ion document begins with its version marker, e0 01 00 ea");
    }
    if ((p[1] != 1u) || (p[2] != 0u)) {
        (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                           "%s, byte %zu: an Ion version of %u.%u", s->b.name, start,
                           (unsigned)p[1], (unsigned)p[2]);
        cf_error_place_at(s->b.err, CF_REASON_UNSUPPORTED, 0, 0, start);
        return CF_FALSE;
    }
    s->b.v.p = &p[4];
    if (s->symbols.lost == CF_FALSE) {
        s->symbols.n    = 0u;
        s->symbols.used = 0u;
    }
    return CF_TRUE;
}

/* The next value of the top, its head read: padding, markers and symbol tables are
   behind it. CF_FALSE with no value: *none, or the error. */
static cf_bool ion_next_top(ion_scan* s, ion_head* h, cf_bool* none) {
    while (cfi_view_has(&s->b.v, 1u) != CF_FALSE) {
        cf_u64 first = 0u;

        if (*s->b.v.p == 0xE0u) {
            if (!ion_marker(s)) {
                return CF_FALSE;
            }
            continue;
        }
        if (!ion_header(s, ION_TOP, h) ||
            ((h->type == (unsigned)ION_ANNOTATION) && !ion_unwrap(s, h, &first))) {
            return CF_FALSE;
        }
        if (h->pad != CF_FALSE) {
            if (!ion_skip(s, h->start, h->len)) {
                return CF_FALSE;
            }
        } else if ((first == (cf_u64)ION_TABLE) && (h->type == (unsigned)ION_STRUCT) &&
                   (h->null == CF_FALSE)) {
            if (!ion_symbol_table(s, h)) {
                return CF_FALSE;
            }
        } else {
            return CF_TRUE;
        }
    }
    *none = CF_TRUE;
    return CF_FALSE;
}

/* The document, its bytes at the cursor: a marker, and one struct among what stands
   for no value. */
static cf_bool ion_document(ion_scan* s) {
    cf_bool  none = CF_FALSE;
    ion_head h;

    s->depth   = -1;
    s->numbers = cfi_sink_numbers(s->b.out);
    (void)memset(&s->symbols, 0, sizeof s->symbols);
    s->level = (ion_level*)cfi_bin_levels(&s->b, sizeof *s->level);
    if (s->level == NULL) {
        return CF_FALSE;
    }
    if (cfi_view_has(&s->b.v, 1u) && !ion_marker(s)) {
        return CF_FALSE;
    }
    if (!ion_next_top(s, &h, &none)) {
        if ((none == CF_FALSE) || !cfi_view_ended(&s->b.v)) {
            return CF_FALSE;
        }
        (void)cf_error_set(s->b.err, CF_E_SOURCE, NULL, s->b.name,
                           "%s: the document is empty", s->b.name);
        cf_error_place_at(s->b.err, CF_REASON_EMPTY, 0, 0, 0);
        return CF_FALSE;
    }
    if ((h.type != (unsigned)ION_STRUCT) || (h.null != CF_FALSE)) {
        return cfi_bin_fail(&s->b, h.start, CF_REASON_TOP_LEVEL,
                            "a configuration is a mapping at the top, and this is "
                            "another value");
    }
    if (!ion_open(s, &h, NULL, 0u) || !ion_items(s)) {
        return CF_FALSE;
    }
    if (ion_next_top(s, &h, &none) != CF_FALSE) {
        return cfi_bin_fail(&s->b, h.start, CF_REASON_TRAILING,
                            "data after the document");
    }
    return (none != CF_FALSE) ? cfi_bin_end(&s->b) : CF_FALSE;
}

static cf_bool ion_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    ion_scan s;

    cfi_bin_blob(&s.b, in, out, "Ion", "<ion>", err);
    return ion_document(&s);
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool ion_decode_stream(const cf_codec* self, cf_feed* in,
                                 const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    ion_scan   s;

    (void)self;
    if (!cfi_bin_feed(&s.b, &w, in, out, "Ion", err)) {
        return CF_FALSE;
    }
    return ion_document(&s);
}
#define ION_STREAM ion_decode_stream
#else
#define ION_STREAM NULL
#endif

#if CF_WITH_EMIT
const cf_codec cf_codec_ion = {sizeof(cf_codec),
                               "ion",
                               ".ion;.10n",
                               CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                   CF_CODEC_ARRAYS | CF_CODEC_BINARY,
                               ion_decode,
                               cfi_ion_encoder,
                               sizeof(ion_enc),
                               NULL,
                               NULL,
                               ION_STREAM,
                               NULL};
#else
const cf_codec cf_codec_ion = {sizeof(cf_codec),
                               "ion",
                               ".ion;.10n",
                               CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS |
                                   CF_CODEC_BINARY,
                               ion_decode,
                               NULL,
                               0,
                               NULL,
                               NULL,
                               ION_STREAM,
                               NULL};
#endif

#endif /* CF_WITH_ION */
