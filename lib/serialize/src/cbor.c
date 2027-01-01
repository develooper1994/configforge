/*
 * cbor.c - CBOR (RFC 8949), read and written. C89.
 *
 * The JSON data model in binary. A configuration is a map with text keys
 * at the top; inside it maps, arrays, integers, floats of every width,
 * text strings, booleans and null. Maps and arrays and text strings may
 * have their lengths or be streamed (an indefinite length); both are read.
 *
 * What a configuration cannot hold is refused by name, never guessed at:
 * byte strings, tags other than 0 (a date and time), 1 (seconds since
 * the epoch), 32 (a URI) and 55799 (self-described CBOR, read past),
 * undefined and the other simple values, a map key that is not text, an
 * integer past the 64-bit signed range. Infinity and NaN are the text
 * "inf", "-inf" and "nan", typed by the contract as TOML's are (D-62).
 *
 * Every value is placed by the byte it starts at, "<name>, byte <n>",
 * counted from 0 as dd and cmp count - the place a hex dump of the file
 * shows it. The map's keys are not copied: a definite key is a slice of
 * the document.
 *
 * Read as a stream (M-6), the scan's bytes are a window over the feed, and
 * where it wants more than are there it asks for them: one reader, which a
 * document in memory never makes ask. What outlives the window - a key until
 * its value begins, a text longer than the window - is gathered in a buffer
 * used again. A count that says more than the window can show is believed
 * until the input ends, and then refused where the whole read refuses it.
 *
 * Written here rather than taken from a library: the grammar is a page,
 * and a library would not say which byte a value came from.
 */

#include "codecs_internal.h"
#include "doc_sink_internal.h"
#include "lazy_internal.h"
#include "window_internal.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_numeric.h"
#include "cbor_internal.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_CBOR

#ifdef CF_CBOR_PROJECTION_PILOT
#include "cbor-projection-pilot.h"
#endif

typedef struct cbor_scan {
    cfi_view           v;
    const char*        name;
    const cf_doc_sink* out;
    cf_error*          err;
    int                depth;
    int                most; /* the levels it allows, the document the first */
    cf_bool            writeback;
    unsigned char*     wbase;   /* in situ: the caller's writable `base`, else NULL */
    cfi_gather         keep[2]; /* a stream's texts and keys, by CBOR_VALUE */
#ifdef CF_CBOR_PROJECTION_PILOT
    cf_cbor_ignore_chunked_text ignore_chunked_text;
    size_t                      text_cap;
#endif
    cfi_place place;
} cbor_scan;

/* One data item's head: its major type, the argument it carries, and
   whether it is a break (major 7, additional information 31) or has an
   indefinite length (the same information on major 2 to 5). */
typedef struct cbor_head {
    unsigned major;
    unsigned info;
    cf_u64   arg;
    cf_bool  indef;
    cf_bool  brk;
    size_t   off;
} cbor_head;

/* Where a text string's bytes go: the caller's local buffer or the
   sink's text storage for a value, the sink's work storage for a key. */
enum { CBOR_VALUE = 0, CBOR_KEY = 1 };

static size_t cbor_left(const cbor_scan* s) {
    return cfi_view_left(&s->v);
}

static size_t cbor_at(const cbor_scan* s) {
    return cfi_view_at(&s->v);
}

/* "<name>, byte <n>: <what>" */
static cf_bool cbor_fail(cbor_scan* s, size_t off, int reason, const char* what) {
    (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name, "%s, byte %zu: %s", s->name,
                       off, what);
    cf_error_place_at(s->err, reason, 0, 0, off);
    return CF_FALSE;
}

/* The document ends inside the item at `off`. */
static cf_bool cbor_short(cbor_scan* s, size_t off) {
    if (!cfi_view_ended(&s->v)) {
        return CF_FALSE;
    }
    return cbor_fail(s, off, CF_REASON_TRUNCATED,
                     "the document ends inside a data item");
}

/* What a head begins, for the messages that say what was found. */
static const char* cbor_kind(unsigned major, unsigned info) {
    switch (major) {
    case 0:
        return "an unsigned integer";
    case 1:
        return "a negative integer";
    case 2:
        return "a byte string";
    case 3:
        return "a text string";
    case 4:
        return "an array";
    case 5:
        return "a map";
    case 6:
        return "a tag";
    default:
        break;
    }
    return ((info >= 25u) && (info <= 27u)) ? "a float" : "a simple value";
}

/* What follows the first byte of a head, when that does not have the argument: with
   everything RFC 8949 section 3 makes not well-formed refused here. */
static cf_bool cbor_head_more(cbor_scan* s, cbor_head* h) {
    if (h->info <= 27u) {
        size_t nb;
        size_t i;
        nb = (size_t)1 << (h->info - 24u);
        if (!cfi_view_has(&s->v, nb)) {
            return cbor_short(s, h->off);
        }
        for (i = 0; i < nb; ++i) {
            h->arg = (h->arg << 8) | (cf_u64)*s->v.p++;
        }
        if ((h->major == 7u) && (h->info == 24u) && (h->arg < 32u)) {
            return cbor_fail(s, h->off, CF_REASON_SYNTAX,
                             "not well-formed: a two-byte simple value "
                             "below 32");
        }
        return CF_TRUE;
    }
    if (h->info != 31u) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: not well-formed: additional information %u "
                           "is reserved",
                           s->name, h->off, h->info);
        cf_error_place_at(s->err, CF_REASON_SYNTAX, 0, 0, h->off);
        return CF_FALSE;
    }
    if (h->major == 7u) {
        h->brk = CF_TRUE;
        return CF_TRUE;
    }
    if ((h->major == 0u) || (h->major == 1u) || (h->major == 6u)) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: not well-formed: major type %u has no "
                           "indefinite length",
                           s->name, h->off, h->major);
        cf_error_place_at(s->err, CF_REASON_SYNTAX, 0, 0, h->off);
        return CF_FALSE;
    }
    h->indef = CF_TRUE;
    return CF_TRUE;
}

/* One head, advancing past it: most are a byte. */
CF_IN_PLACE cf_bool cbor_head_near(cbor_scan* s, cbor_head* h) {
    unsigned b;

    h->off   = cbor_at(s);
    h->arg   = 0;
    h->indef = CF_FALSE;
    h->brk   = CF_FALSE;
    if (!cfi_view_has(&s->v, 1u)) {
        (void)cbor_short(s, h->off);
        return CF_FALSE;
    }
    b        = *s->v.p++;
    h->major = b >> 5;
    h->info  = b & 31u;
    if (h->info < 24u) {
        h->arg = h->info;
        return CF_TRUE;
    }
    return cbor_head_more(s, h);
}

/* The same, where a call a head is not what counts. */
static cf_bool cbor_head_read(cbor_scan* s, cbor_head* h) {
    return cbor_head_near(s, h);
}

/* The sink refused something named, or not named. */
static cf_bool cbor_refused(cbor_scan* s, size_t off, const char* name, size_t nlen) {
    if (name == NULL) {
        return cbor_fail(s, off, CF_REASON_STORAGE, "the value could not be recorded");
    }
    (void)cf_error_set(s->err, CF_E_KEY, NULL, s->name,
                       "%s, byte %zu: '%S' is not a valid key", s->name, off, name,
                       nlen);
    cf_error_place_at(s->err, CF_REASON_KEY, 0, 0, off);
    return CF_FALSE;
}

/* In the loop that asks, for a number is not much more than this call. */
CF_IN_PLACE cf_bool cbor_give(cbor_scan* s, size_t start, const char* name, size_t nlen,
                              const cf_value* v, cf_bool textual) {
    return (s->out->scalar(s->out->ctx, name, nlen, v, textual,
                           cfi_place_at(&s->place, s->name, start)) != CF_FALSE)
               ? CF_TRUE
               : cbor_refused(s, start, name, nlen);
}

static cf_bool cbor_emit(cbor_scan* s, size_t start, const char* name, size_t nlen,
                         const cf_value* v, cf_bool textual) {
    return cbor_give(s, start, name, nlen, v, textual);
}

/* The number that begins at the cursor, and past it: where it began in *at. False, with
   nothing done, for what is none, a float of fewer bytes, and one near the document's
   end or past what a value holds, which cbor_item reads or refuses. */
CF_INLINE cf_bool cbor_near(cbor_scan* s, size_t* at, cf_value* v) {
    const unsigned char* const p = s->v.p;
    cf_u64                     arg;
    unsigned                   b;
    size_t                     w = 0u;

    if (cfi_view_left(&s->v) < 9u) {
        return CF_FALSE;
    }
    b = *p;
#if CF_WITH_REAL
    if (b == 0xFBu) {
        arg = cfi_big_at(&p[1], 8u);
        if (((arg >> 52) & 0x7FFu) == 0x7FFu) {
            return CF_FALSE; /* not finite */
        }
        *at = cbor_at(s);
        cf_value_real(v, cf_f64_from_bits(arg));
        s->v.p = &p[9];
        return CF_TRUE;
    }
#endif
    if ((b >= 0x40u) || ((b & 31u) > 27u)) {
        return CF_FALSE;
    }
    arg = b & 31u;
    if (arg >= 24u) {
        /* Eight bytes whatever its width is, which only moves them. */
        w   = (size_t)1 << (arg - 24u);
        arg = cfi_big_at(&p[1], 8u) >> (64u - (8u * w));
        if (arg > (cf_u64)CF_I64_MAX) {
            return CF_FALSE;
        }
    }
    arg ^=
        (cf_u64)0 - (cf_u64)(b >> 5); /* a negative one is -1 - arg, all bits turned */
    *at     = cbor_at(s);
    v->type = CF_TYPE_INT;
    (void)memcpy(&v->u.i, &arg, sizeof arg);
    s->v.p = &p[1u + w];
    return CF_TRUE;
}

/* A text string that says more bytes than the `left` there are. */
static cf_bool cbor_long(cbor_scan* s, const cbor_head* h, size_t left) {
    if (!cfi_view_ended(&s->v)) {
        return CF_FALSE;
    }
    (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                       "%s, byte %zu: a length of %U, and %zu bytes are left", s->name,
                       h->off, h->arg, left);
    cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, h->off);
    return CF_FALSE;
}

/* A text string's head is read; its definite length is checked against
   what is left before anything is read, and its bytes are UTF-8. */
static cf_bool cbor_definite(cbor_scan* s, const cbor_head* h, const char** p,
                             size_t* n) {
    if (h->arg > (cf_u64)cbor_left(s)) {
        cfi_view_fill(&s->v, h->arg);
        if (h->arg > (cf_u64)cbor_left(s)) {
            (void)cbor_long(s, h, cbor_left(s));
            return CF_FALSE;
        }
    }
    *n = (size_t)h->arg;
    *p = (const char*)s->v.p;
    if (!cfi_view_utf8(&s->v, *n)) {
        return cbor_fail(s, h->off, CF_REASON_UTF8, "a text string that is not UTF-8");
    }
    s->v.p += *n;
    return CF_TRUE;
}

/* Whether the head `c` is a chunk's. */
static cf_bool cbor_chunk_ok(cbor_scan* s, const cbor_head* c) {
    if ((c->major != 3u) || c->indef) {
        return cbor_fail(s, c->off, CF_REASON_SYNTAX,
                         "not well-formed: a chunk of an indefinite-length "
                         "string is a definite-length string of its type");
    }
    return CF_TRUE;
}

/* The chunks of an indefinite-length text string, to the break: each is
   a definite-length text string, UTF-8 by itself (RFC 8949 section
   3.2.3). `total` is their length together; with `into` not NULL they
   are copied there as well, and s->v.p is left past the break either way. */
static cf_bool cbor_chunks(cbor_scan* s, size_t* total, char* into) {
    size_t sum = 0;

    for (;;) {
        cbor_head   c;
        const char* p = NULL; /* set by the read below: -Os cannot see it */
        size_t      n = 0;

        if (!cbor_head_read(s, &c)) {
            return CF_FALSE;
        }
        if (c.brk != CF_FALSE) {
            break;
        }
        if (!cbor_chunk_ok(s, &c)) {
            return CF_FALSE;
        }
        if (!cbor_definite(s, &c, &p, &n)) {
            return CF_FALSE;
        }
        if (into != NULL) {
            /* memmove: in situ, `into` is the string's own bytes, behind
               the chunk just read (each chunk has a head of a byte or more) */
            (void)memmove(into + sum, p, n);
        }
        sum += n;
    }
    *total = sum;
    return CF_TRUE;
}

/* The bytes of one definite-length string of a stream, after the `have` that
   `g` holds. */
static cf_bool cbor_take(cbor_scan* s, const cbor_head* h, cfi_gather* g, size_t have) {
    cf_bool full = CF_FALSE;
    size_t  got;

    got = cfi_view_gather(&s->v, s->out, g, have, h->arg, &full);
    if (full != CF_FALSE) {
        return cf_error_set(s->err, CF_E_MEMORY, NULL, s->name,
                            "no room to decode a CBOR text string");
    }
    if ((cf_u64)got < h->arg) {
        return cbor_long(s, h, got);
    }
    if (!cf_text_is_utf8(g->p + have, got)) {
        return cbor_fail(s, h->off, CF_REASON_UTF8, "a text string that is not UTF-8");
    }
    return CF_TRUE;
}

/* A stream's text string that a slice of the window cannot be: a key, one of
   chunks, one longer than the window. */
static cf_bool cbor_gathered(cbor_scan* s, const cbor_head* h, int which,
                             const char** p, size_t* n) {
    cfi_gather* g    = &s->keep[which];
    size_t      have = 0;
    cbor_head   c;

    if (!h->indef) {
        if (!cbor_take(s, h, g, 0u)) {
            return CF_FALSE;
        }
        have = (size_t)h->arg;
    } else {
        for (;;) {
            if (!cbor_head_read(s, &c)) {
                return CF_FALSE;
            }
            if (c.brk && (have != 0u)) {
                break;
            }
            if (c.brk != CF_FALSE) {
                c.arg = 0u; /* a string of nothing still has its buffer */
                if (!cbor_take(s, &c, g, 0u)) {
                    return CF_FALSE;
                }
                break;
            }
            if (!cbor_chunk_ok(s, &c) || !cbor_take(s, &c, g, have)) {
                return CF_FALSE;
            }
            have += (size_t)c.arg;
        }
    }
    g->p[have] = '\0';
    *p         = g->p;
    *n         = have;
    return CF_TRUE;
}

/* A text string whose head is read: a slice of the document when it has
   a length, else gathered. `local` (cap bytes, with a terminator) takes
   a short value; anything longer, and every key, goes to the sink. */
static cf_bool cbor_string(cbor_scan* s, const cbor_head* h, int which, char* local,
                           size_t cap, const char** p, size_t* n) {
    const unsigned char* start;
    size_t               total = 0;
    char*                buf;

    if (cfi_streamed(s->v.w) &&
        (h->indef || (which == CBOR_KEY) || (h->arg > (cf_u64)CF_STREAM_WINDOW))) {
        return cbor_gathered(s, h, which, p, n);
    }
    if (!h->indef) {
        return cbor_definite(s, h, p, n);
    }
    start = s->v.p;
    if (!cbor_chunks(s, &total, NULL)) {
        return CF_FALSE;
    }
    if ((which == CBOR_VALUE) && (s->wbase != NULL)) {
        /* In situ (D-181): gathered over its own bytes, from its first
           chunk's head on; the NUL lands on a head or the break, both read. */
        buf = (char*)(s->wbase + (start - s->v.base));
    } else if ((which == CBOR_VALUE) && (total < cap)) {
        buf = local;
    } else if (which == CBOR_VALUE) {
        if (!cfi_doc_sink_has_text(s->out)) {
            return cbor_fail(s, h->off, CF_REASON_STORAGE,
                             "an indefinite-length text string needs sink "
                             "text storage");
        }
        buf = s->out->reserve_text(s->out->ctx, total + 1u);
        if (buf == NULL) {
            return cf_error_set(s->err, CF_E_MEMORY, NULL, s->name,
                                "no room to decode a CBOR text string");
        }
    } else {
        /* A key must outlive the value's own parse, so it is kept where
           the decode keeps its work. */
        if (!cfi_doc_sink_has_work(s->out)) {
            return cbor_fail(s, h->off, CF_REASON_STORAGE,
                             "an indefinite-length map key needs sink work "
                             "storage");
        }
        buf = (char*)s->out->reserve_work(s->out->ctx, total + 1u);
        if (buf == NULL) {
            return cf_error_set(s->err, CF_E_MEMORY, NULL, s->name,
                                "no room to decode a CBOR text string");
        }
    }
    s->v.p = start;
    if (!cbor_chunks(s, &total, buf)) {
        return CF_FALSE;
    }
    buf[total] = '\0';
    *p         = buf;
    *n         = total;
    return CF_TRUE;
}

/* The same, where most are: a string with a length, in a document in memory. */
CF_INLINE cf_bool cbor_text(cbor_scan* s, const cbor_head* h, int which, char* local,
                            size_t cap, const char** p, size_t* n) {
    return (!h->indef && !cfi_streamed(s->v.w))
               ? cbor_definite(s, h, p, n)
               : cbor_string(s, h, which, local, cap, p, n);
}

static cf_bool cbor_text_value(cbor_scan* s, const cbor_head* h, size_t start,
                               const char* name, size_t nlen) {
    char        local[256];
    const char* p = NULL;
    size_t      n = 0;
    cf_value    v;

#ifdef CF_CBOR_PROJECTION_PILOT
    if (h->indef && s->ignore_chunked_text != NULL &&
        s->ignore_chunked_text(s->out->ctx, name, nlen)) {
        const unsigned char* before = s->v.p;
        if (!cbor_chunks(s, &n, NULL)) {
            return CF_FALSE;
        }
        /* Keep the negotiated storage limit and requirement. The private
           sink does not need an event or a successful temporary allocation
           for this value. Keys use the unmodified materializing path. */
        if (n < sizeof local || (n < s->text_cap && cfi_doc_sink_has_text(s->out))) {
            return CF_TRUE;
        }
        s->v.p = before;
    }
#endif
    if (!cbor_text(s, h, CBOR_VALUE, local, sizeof local, &p, &n)) {
        return CF_FALSE;
    }
    cf_value_text(&v, p, n);
    /* Typed: CBOR said this is a text string, as JSON does. */
    return cbor_emit(s, start, name, nlen, &v, CF_FALSE);
}

#if CF_WITH_REAL

/* A float of any width, by its bit pattern. Infinity and NaN are text,
   as TOML's are. */
static cf_bool cbor_float(cbor_scan* s, const cbor_head* h, size_t start,
                          const char* name, size_t nlen) {
    double   d;
    cf_u64   bits;
    cf_value v;

    if (h->info == 25u) {
        d = cf_f64_from_f16_bits((cf_u32)h->arg);
    } else if (h->info == 26u) {
        d = cf_f64_from_f32_bits((cf_u32)h->arg);
    } else {
        d = cf_f64_from_bits(h->arg);
    }
    bits = cf_f64_bits(d);
    if (((bits >> 52) & 0x7FFu) == 0x7FFu) {
        const char* t = "nan";

        if (s->writeback) {
            cf_error_set(s->err, CF_E_CAPABILITY, NULL, s->name,
                         "%s, byte %zu: cannot write back a non-finite CBOR number",
                         s->name, h->off);
            cf_error_place_at(s->err, CF_REASON_UNSUPPORTED, 0, 0, h->off);
            return CF_FALSE;
        }
        if ((bits & (((cf_u64)1 << 52) - 1u)) == 0) {
            t = ((bits >> 63) != 0) ? "-inf" : "inf";
        }
        cf_value_text(&v, t, strlen(t));
        return cbor_emit(s, start, name, nlen, &v, CF_TRUE);
    }
    cf_value_real(&v, d);
    return cbor_emit(s, start, name, nlen, &v, CF_FALSE);
}

#endif /* CF_WITH_REAL */

static cf_bool cbor_item(cbor_scan* s, const char* name, size_t nlen);

/* A map or an array that counts more than the `left` bytes there are: a pair
   is two bytes at least, an item one. */
static cf_bool cbor_count(cbor_scan* s, const cbor_head* h, size_t left) {
    if (h->arg <= (cf_u64)((h->major == 5u) ? (left / 2u) : left)) {
        return CF_TRUE;
    }
    (void)cf_error_set(
        s->err, CF_E_SOURCE, NULL, s->name,
        (h->major == 5u) ? "%s, byte %zu: a map of %U pairs, and %zu bytes are left"
                         : "%s, byte %zu: an array of %U items, and %zu bytes are left",
        s->name, h->off, h->arg, left);
    cf_error_place_at(s->err, CF_REASON_TRUNCATED, 0, 0, h->off);
    return CF_FALSE;
}

/* A container's count, before its first entry. A stream shows what a window
   holds: a count of more is cbor_recount's when the input ends too soon. */
static cf_bool cbor_counted(cbor_scan* s, const cbor_head* h) {
    if (h->indef != CF_FALSE) {
        return CF_TRUE;
    }
    if (cfi_streamed(s->v.w) && (h->arg > (cf_u64)(cbor_left(s) / 2u))) {
        cfi_view_fill(&s->v,
                      (h->arg > (cf_u64)CF_STREAM_WINDOW) ? h->arg : (h->arg * 2u));
        if (cbor_left(s) >= (size_t)CF_STREAM_WINDOW) {
            return CF_TRUE;
        }
        if (cfi_window_failed(s->v.w) != CF_FALSE) {
            return CF_FALSE;
        }
    }
    return cbor_count(s, h, cbor_left(s));
}

/* A container that was refused, its entries beginning at `body`: when a stream
   ended inside it and it counted more than there was, that is the refusal, as
   the whole read has it. */
static void cbor_recount(cbor_scan* s, const cbor_head* h, size_t body) {
    if (s->v.cut && !h->indef) {
        (void)cbor_count(s, h, s->v.total - body);
    }
}

/* A map or an array's entry: one level deeper, as the flattener and every
   other reader count them. */
static cf_bool cbor_enter(cbor_scan* s, size_t start) {
    if (++s->depth > s->most) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: nests deeper than %d levels", s->name, start,
                           s->most);
        cf_error_place_at(s->err, CF_REASON_DEPTH, 0, 0, start);
        return CF_FALSE;
    }
    return CF_TRUE;
}

static cf_bool cbor_close(cbor_scan* s) {
    --s->depth;
    if (!s->out->end(s->out->ctx)) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s: the document could not be recorded", s->name);
        cf_error_place(s->err, CF_REASON_STORAGE, 0, 0);
        return CF_FALSE;
    }
    return CF_TRUE;
}

static cf_bool cbor_stray(cbor_scan* s, const cbor_head* h) {
    return cbor_fail(s, h->off, CF_REASON_SYNTAX,
                     "not well-formed: a break outside an "
                     "indefinite-length item");
}

/* The refusal of the head `h` where a map's key is, which is no text string. */
static void cbor_key_wrong(cbor_scan* s, const cbor_head* h) {
    if (h->brk != CF_FALSE) {
        (void)cbor_stray(s, h);
        return;
    }
    (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                       "%s, byte %zu: a map key that is %s, which a configuration "
                       "does not hold",
                       s->name, h->off, cbor_kind(h->major, h->info));
    cf_error_place_at(s->err, CF_REASON_KEY, 0, 0, h->off);
}

/* A map key's head: a text string's. */
CF_INLINE cf_bool cbor_key_head(cbor_scan* s, cbor_head* k) {
    if (!cbor_head_near(s, k)) {
        return CF_FALSE;
    }
    if (k->major != 3u) {
        cbor_key_wrong(s, k);
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* A map key, a slice of the document or gathered from chunks. */
static cf_bool cbor_key(cbor_scan* s, const char** key, size_t* klen) {
    cbor_head h;

    (void)memset(&h, 0, sizeof h);
    return (cbor_key_head(s, &h) && cbor_text(s, &h, CBOR_KEY, NULL, 0, key, klen))
               ? CF_TRUE
               : CF_FALSE;
}

/* A key that nothing follows. */
static cf_bool cbor_key_alone(cbor_scan* s) {
    return cbor_fail(s, cbor_at(s), CF_REASON_SYNTAX,
                     "not well-formed: a key with no value "
                     "before the break");
}

static cf_bool cbor_map(cbor_scan* s, const cbor_head* h, size_t start,
                        const char* name, size_t nlen) {
    cf_u64   left = h->arg;
    cf_bool  root = (s->depth == 0) ? CF_TRUE : CF_FALSE;
    cf_value v;
    size_t   at;

    if (!cbor_counted(s, h) || !cbor_enter(s, start)) {
        return CF_FALSE;
    }
    if (!s->out->begin_table(s->out->ctx, name, nlen)) {
        if (root != CF_FALSE) {
            (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name, "%s: sink refused",
                               s->name);
            cf_error_place(s->err, CF_REASON_STORAGE, 0, 0);
            return CF_FALSE;
        }
        return cbor_refused(s, start, name, nlen);
    }
    for (;;) {
        const char* key  = NULL;
        size_t      klen = 0;

        if (h->indef != CF_FALSE) {
            if (!cfi_view_has(&s->v, 1u)) {
                return cbor_short(s, cbor_at(s));
            }
            if (*s->v.p == 0xFFu) {
                ++s->v.p;
                break;
            }
        } else {
            if (left == 0u) {
                break;
            }
            --left;
        }
        if (!cbor_key(s, &key, &klen)) {
            return CF_FALSE;
        }
        if (h->indef && cfi_view_has(&s->v, 1u) && (*s->v.p == 0xFFu)) {
            return cbor_key_alone(s);
        }
        if (cbor_near(s, &at, &v)) {
            if (!cbor_give(s, at, key, klen, &v, CF_FALSE)) {
                return CF_FALSE;
            }
        } else if (!cbor_item(s, key, klen)) {
            return CF_FALSE;
        } else {
            /* the item is read */
        }
    }
    return cbor_close(s);
}

static cf_bool cbor_array(cbor_scan* s, const cbor_head* h, size_t start,
                          const char* name, size_t nlen) {
    cf_u64   left = h->arg;
    cf_value v;
    size_t   at;

    if (!cbor_counted(s, h) || !cbor_enter(s, start)) {
        return CF_FALSE;
    }
    if (!s->out->begin_array(s->out->ctx, name, nlen)) {
        return cbor_refused(s, start, name, nlen);
    }
    for (;;) {
        if (h->indef != CF_FALSE) {
            if (!cfi_view_has(&s->v, 1u)) {
                return cbor_short(s, cbor_at(s));
            }
            if (*s->v.p == 0xFFu) {
                ++s->v.p;
                break;
            }
        } else {
            if (left == 0u) {
                break;
            }
            --left;
        }
        if (cbor_near(s, &at, &v)) {
            if (!cbor_give(s, at, NULL, 0u, &v, CF_FALSE)) {
                return CF_FALSE;
            }
        } else if (!cbor_item(s, NULL, 0u)) {
            return CF_FALSE;
        } else {
            /* the item is read */
        }
    }
    return cbor_close(s);
}

/* What a head, with its tags behind it, is: the value. */
static cf_bool cbor_value(cbor_scan* s, const cbor_head* h, size_t start,
                          const char* name, size_t nlen) {
    const size_t body = cbor_at(s);
    cf_value     v;

    switch (h->major) {
    case 0:
    case 1:
        if (h->arg > (cf_u64)CF_I64_MAX) {
            return cbor_fail(s, h->off, CF_REASON_NUMBER_RANGE,
                             "an integer past the 64-bit signed range, which "
                             "a configuration does not hold");
        }
        v.type = CF_TYPE_INT; /* cf_value_int, without the call */
        v.u.i  = (h->major == 0u) ? (cf_i64)h->arg : (-(cf_i64)h->arg - 1);
        return cbor_emit(s, start, name, nlen, &v, CF_FALSE);
    case 2:
        return cbor_fail(s, h->off, CF_REASON_UNSUPPORTED,
                         "a byte string, which a configuration does not hold");
    case 3:
        return cbor_text_value(s, h, start, name, nlen);
    case 4:
        if (cbor_array(s, h, start, name, nlen) != CF_FALSE) {
            return CF_TRUE;
        }
        cbor_recount(s, h, body);
        return CF_FALSE;
    case 5:
        if (cbor_map(s, h, start, name, nlen) != CF_FALSE) {
            return CF_TRUE;
        }
        cbor_recount(s, h, body);
        return CF_FALSE;
    default:
        break;
    }
    /* Major 7. */
    switch (h->info) {
    case 20:
        cf_value_bool(&v, CF_FALSE);
        return cbor_emit(s, start, name, nlen, &v, CF_FALSE);
    case 21:
        cf_value_bool(&v, CF_TRUE);
        return cbor_emit(s, start, name, nlen, &v, CF_FALSE);
    case 22:
        cf_value_null(&v);
        return cbor_emit(s, start, name, nlen, &v, CF_FALSE);
    case 23:
        return cbor_fail(s, h->off, CF_REASON_UNSUPPORTED,
                         "undefined, which a configuration does not hold");
    case 25:
    case 26:
    case 27:
#if CF_WITH_REAL
        return cbor_float(s, h, start, name, nlen);
#else
        return cbor_fail(s, h->off, CF_REASON_UNSUPPORTED,
                         "this build has no floating point support");
#endif
    default:
        break;
    }
    (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                       "%s, byte %zu: simple value %u, which a configuration does not "
                       "hold",
                       s->name, h->off, (unsigned)h->arg);
    cf_error_place_at(s->err, CF_REASON_UNSUPPORTED, 0, 0, h->off);
    return CF_FALSE;
}

/* From a tag's head, or a break's, to the head of what the tags are for. A run of tags
   is a loop, not recursion. 55799 is read past; 0, 1 and 32 are read as their content,
   which is checked against the tag; any other tag is refused by its number before its
   content is read. */
static cf_bool cbor_tagged(cbor_scan* s, cbor_head* h) {
    cf_u64  tag    = 0;
    cf_bool tagged = CF_FALSE;

    while (h->major == 6u) {
        if (h->arg == 55799u) {
            if (!cbor_head_read(s, h)) {
                return CF_FALSE;
            }
            continue;
        }
        if (tagged != CF_FALSE) {
            (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                               "%s, byte %zu: tag %U holds a tag, and must hold %s",
                               s->name, h->off, tag,
                               (tag == 1u) ? "a number" : "a text string");
            cf_error_place_at(s->err, CF_REASON_SYNTAX, 0, 0, h->off);
            return CF_FALSE;
        }
        if ((s->writeback != CF_FALSE) ||
            ((h->arg != 0u) && (h->arg != 1u) && (h->arg != 32u))) {
            if ((h->arg != 0u) && (h->arg != 1u) && (h->arg != 32u)) {
                (void)cf_error_set(
                    s->err, CF_E_SOURCE, NULL, s->name,
                    "%s, byte %zu: tag %U, which this reader does not read: "
                    "it reads tags 0, 1, 32 and 55799",
                    s->name, h->off, h->arg);
            } else {
                (void)cf_error_set(
                    s->err, CF_E_CAPABILITY, NULL, s->name,
                    "%s, byte %zu: cannot write back CBOR semantic tag %U", s->name,
                    h->off, h->arg);
            }
            cf_error_place_at(s->err, CF_REASON_UNSUPPORTED, 0, 0, h->off);
            return CF_FALSE;
        }
        tagged = CF_TRUE;
        tag    = h->arg;
        if (!cbor_head_read(s, h)) {
            return CF_FALSE;
        }
    }
    if (h->brk != CF_FALSE) {
        return cbor_stray(s, h);
    }
    if (tagged != CF_FALSE) {
        cf_bool ok;

        if (tag == 1u) {
            ok = ((h->major == 0u) || (h->major == 1u) ||
                  ((h->major == 7u) && (h->info >= 25u) && (h->info <= 27u)))
                     ? CF_TRUE
                     : CF_FALSE;
        } else {
            ok = (h->major == 3u) ? CF_TRUE : CF_FALSE;
        }
        if (!ok) {
            (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                               "%s, byte %zu: tag %U holds %s, and must hold %s",
                               s->name, h->off, tag, cbor_kind(h->major, h->info),
                               (tag == 1u) ? "a number" : "a text string");
            cf_error_place_at(s->err, CF_REASON_SYNTAX, 0, 0, h->off);
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* One data item. */
static cf_bool cbor_item(cbor_scan* s, const char* name, size_t nlen) {
    const size_t start = cbor_at(s);
    cbor_head    h;

    (void)memset(&h, 0, sizeof h);
    if (!cbor_head_near(s, &h) || (((h.major == 6u) || h.brk) && !cbor_tagged(s, &h))) {
        return CF_FALSE;
    }
    return cbor_value(s, &h, start, name, nlen);
}

/* The document's map: its head. */
static cf_bool cbor_top(cbor_scan* s, cbor_head* top) {
    cbor_head h;

    if (!cfi_view_has(&s->v, 1u)) {
        if (!cfi_view_ended(&s->v)) {
            return CF_FALSE;
        }
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s: the document is empty", s->name);
        cf_error_place_at(s->err, CF_REASON_EMPTY, 0, 0, 0);
        return CF_FALSE;
    }
    /* The top: a map, after any number of 55799 tags. No byte order mark
       is skipped: EF is a CBOR simple value, not a mark. */
    for (;;) {
        if (!cbor_head_read(s, &h)) {
            return CF_FALSE;
        }
        if ((h.major == 6u) && !h.indef && (h.arg == 55799u)) {
            continue;
        }
        break;
    }
    if (h.brk != CF_FALSE) {
        return cbor_stray(s, &h);
    }
    if (h.major != 5u) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte %zu: a configuration is a map at the top, and "
                           "this is %s",
                           s->name, h.off, cbor_kind(h.major, h.info));
        cf_error_place_at(s->err, CF_REASON_TOP_LEVEL, 0, 0, h.off);
        return CF_FALSE;
    }
    *top = h;
    return CF_TRUE;
}

/* The document, its bytes at s->v.p. */
static cf_bool cbor_document(cbor_scan* s) {
    cbor_head h;
    size_t    at;

    (void)memset(&h, 0, sizeof h);
    if (!cbor_top(s, &h)) {
        return CF_FALSE;
    }
    at = cbor_at(s);
    if (!cbor_map(s, &h, 0, NULL, 0)) {
        cbor_recount(s, &h, at);
        return CF_FALSE;
    }
    if (cfi_view_has(&s->v, 1u) != CF_FALSE) {
        return cbor_fail(s, cbor_at(s), CF_REASON_TRAILING, "bytes after the document");
    }
    return (!cfi_streamed(s->v.w) || !cfi_window_failed(s->v.w)) ? CF_TRUE : CF_FALSE;
}

#ifdef CF_CBOR_PROJECTION_PILOT
static cf_bool cbor_decode_with(const cf_blob* in, const cf_doc_sink* out,
                                unsigned char* wbase, cf_bool writeback, cf_error* err,
                                cf_cbor_ignore_chunked_text ignore, size_t text_cap) {
#else
static cf_bool cbor_decode_with(const cf_blob* in, const cf_doc_sink* out,
                                unsigned char* wbase, cf_bool writeback,
                                cf_error* err) {
#endif
    cbor_scan s;

    (void)memset(&s, 0, offsetof(cbor_scan, place));
    s.v.base = (const unsigned char*)in->p;
    s.v.p    = s.v.base;
    s.v.end  = s.v.base + ((in->p != NULL) ? in->n : 0);
    s.name   = (in->name != NULL) ? in->name : "<cbor>";
    cfi_place_none(&s.place, cfi_sink_numbers(out), s.name);
    s.out       = out;
    s.err       = err;
    s.depth     = 0;
    s.most      = (int)cfi_doc_sink_depth(out);
    s.writeback = writeback;
    s.wbase     = wbase;
#ifdef CF_CBOR_PROJECTION_PILOT
    s.ignore_chunked_text = ignore;
    s.text_cap            = text_cap;
#endif
    return cbor_document(&s);
}

/* The decoder without the pilot's hook: `wbase` in situ, else NULL. */
static cf_bool cbor_decode_in(const cf_blob* in, const cf_doc_sink* out,
                              unsigned char* wbase, cf_bool writeback, cf_error* err) {
#ifdef CF_CBOR_PROJECTION_PILOT
    return cbor_decode_with(in, out, wbase, writeback, err, NULL, 0);
#else
    return cbor_decode_with(in, out, wbase, writeback, err);
#endif
}

static cf_bool cbor_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err) {
    return cbor_decode_in(in, out, NULL, CF_FALSE, err);
}

#if CF_WITH_STREAM
/* The same document from a feed. */
static cf_bool cbor_decode_stream(const cf_codec* self, cf_feed* in,
                                  const cf_doc_sink* out, cf_error* err) {
    cfi_window w;
    cbor_scan  s;

    (void)self;
    if (!cfi_window_sink(&w, in, out, err)) {
        return CF_FALSE;
    }
    (void)memset(&s, 0, sizeof s);
    s.v.base = (const unsigned char*)w.buf;
    s.v.p    = s.v.base;
    s.v.end  = s.v.base;
    s.name   = (in->name != NULL) ? in->name : "<feed>";
    s.out    = out;
    s.err    = err;
    s.most   = (int)cfi_doc_sink_depth(out);
    s.v.w    = &w;
    return cbor_document(&s);
}
#define CBOR_STREAM cbor_decode_stream
#else
#define CBOR_STREAM NULL
#endif

#ifdef CF_CBOR_PROJECTION_PILOT
cf_bool cfi_cbor_projection_pilot(const cf_blob* in, const cf_doc_sink* out,
                                  cf_error* err, cf_cbor_ignore_chunked_text ignore,
                                  size_t text_cap) {
    return cbor_decode_with(in, out, NULL, CF_FALSE, err, ignore, text_cap);
}
#endif

#if CF_WITH_INSITU
cf_bool cfi_cbor_decode_insitu(char* buf, size_t n, const char* name,
                               const cf_doc_sink* out, cf_error* err) {
    cf_blob b;

    cf_blob_mem(&b, buf, n, name);
    return cbor_decode_in(&b, out, (unsigned char*)buf, CF_FALSE, err);
}
#endif

#if CF_WITH_LAZY
/* ------------------------------------------------------------------ *
 * A lazy read (D-180): the heads by the same steps as above, with what a
 * value's head begins stepped over where cbor_item reads it.
 * ------------------------------------------------------------------ */

static void cbor_lazy_scan(cbor_scan* s, const cf_blob* in, size_t at, cf_error* err) {
    (void)memset(s, 0, offsetof(cbor_scan, place));
    s->v.base = (const unsigned char*)in->p;
    s->v.end  = s->v.base + ((in->p != NULL) ? in->n : 0);
    s->v.p    = s->v.base + at;
    s->name   = (in->name != NULL) ? in->name : "<cbor>";
    cfi_place_none(&s->place, 0u, s->name);
    s->err  = err;
    s->most = CF_MAX_DEPTH; /* an index keeps the build's levels */
}

/* Past a string's bytes. */
static cf_bool cbor_lazy_bytes(cbor_scan* s, const cbor_head* h) {
    if (h->arg > (cf_u64)cbor_left(s)) {
        return cbor_long(s, h, cbor_left(s));
    }
    s->v.p += (size_t)h->arg;
    return CF_TRUE;
}

/* Past a string of text or bytes. */
static cf_bool cbor_lazy_string(cbor_scan* s, const cbor_head* h) {
    cbor_head c = *h;

    if (!h->indef) {
        return cbor_lazy_bytes(s, h);
    }
    for (;;) {
        if (!cbor_head_read(s, &c)) {
            return CF_FALSE;
        }
        if (c.brk != CF_FALSE) {
            return CF_TRUE;
        }
        if ((c.major != h->major) || c.indef) {
            c.major = 0; /* not a chunk of this string's type */
            return cbor_chunk_ok(s, &c);
        }
        if (!cbor_lazy_bytes(s, &c)) {
            return CF_FALSE;
        }
    }
}

/* Past a member's name, which is read as any text string is. */
static cf_bool cbor_lazy_name(cbor_scan* s) {
    cbor_head   h;
    const char* p = NULL;
    size_t      n = 0;

    (void)memset(&h, 0, sizeof h);
    if (!cbor_key_head(s, &h)) {
        return CF_FALSE;
    }
    return h.indef ? cbor_chunks(s, &n, NULL) : cbor_definite(s, &h, &p, &n);
}

/* The entry the open container has next, or *done past its last. */
static cf_bool cbor_lazy_next(cbor_scan* s, cfi_lazy_level* l, cf_bool* done) {
    *done = CF_FALSE;
    if (!l->indef) {
        if (l->left == 0u) {
            *done = CF_TRUE;
        } else {
            --l->left;
        }
        return CF_TRUE;
    }
    if (cbor_left(s) == 0u) {
        return cbor_short(s, cbor_at(s));
    }
    if (*s->v.p == 0xFFu) {
        ++s->v.p;
        *done = CF_TRUE;
    }
    return CF_TRUE;
}

/* A map or an array whose head is read, open. */
static cf_bool cbor_lazy_enter(cbor_scan* s, cfi_lazy_index* ix, const cbor_head* h,
                               size_t start) {
    cfi_lazy_level* l;

    if (!cbor_counted(s, h) || !cbor_enter(s, start) ||
        !cfi_lazy_add(ix,
                      (unsigned)((h->major == 5u) ? CFI_LAZY_TABLE : CFI_LAZY_ARRAY),
                      start)) {
        return CF_FALSE;
    }
    l        = &ix->level[ix->depth];
    l->left  = h->arg;
    l->indef = h->indef;
    l->table = (h->major == 5u) ? CF_TRUE : CF_FALSE;
    return CF_TRUE;
}

/* One item: a container is left open, anything else is stepped over. */
static cf_bool cbor_lazy_item(cbor_scan* s, cfi_lazy_index* ix) {
    const size_t start = cbor_at(s);
    cbor_head    h;

    (void)memset(&h, 0, sizeof h);
    do {
        if (!cbor_head_read(s, &h)) {
            return CF_FALSE;
        }
    } while (h.major == 6u);
    if (h.brk != CF_FALSE) {
        return cbor_stray(s, &h);
    }
    if ((h.major == 4u) || (h.major == 5u)) {
        /* No one asks for a container's value, so what a tag says of it is
           looked at here. */
        s->v.p = s->v.base + start;
        return (cbor_head_read(s, &h) && cbor_tagged(s, &h) &&
                cbor_lazy_enter(s, ix, &h, start))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (!cfi_lazy_add(ix, (unsigned)CFI_LAZY_SCALAR, start)) {
        return CF_FALSE;
    }
    return ((h.major == 2u) || (h.major == 3u)) ? cbor_lazy_string(s, &h) : CF_TRUE;
}

cf_bool cfi_cbor_lazy_index(const cf_blob* in, cfi_lazy_index* ix, cf_error* err) {
    cbor_scan s;
    cbor_head h;

    (void)memset(&h, 0, sizeof h);
    cbor_lazy_scan(&s, in, 0, err);
    if (!cbor_top(&s, &h) || !cbor_lazy_enter(&s, ix, &h, 0)) {
        return CF_FALSE;
    }
    while (ix->depth != 0) {
        cfi_lazy_level* l    = &ix->level[ix->depth];
        cf_bool         done = CF_FALSE;

        if (!cbor_lazy_next(&s, l, &done)) {
            return CF_FALSE;
        }
        if (done != CF_FALSE) {
            cfi_lazy_close(ix);
            --s.depth;
            continue;
        }
        if (l->table != CF_FALSE) {
            if (!cfi_lazy_add(ix, (unsigned)CFI_LAZY_NAME, cbor_at(&s)) ||
                !cbor_lazy_name(&s)) {
                return CF_FALSE;
            }
            if (l->indef && (cbor_left(&s) != 0u) && (*s.v.p == 0xFFu)) {
                return cbor_key_alone(&s);
            }
        }
        if (!cbor_lazy_item(&s, ix)) {
            return CF_FALSE;
        }
    }
    return (cbor_left(&s) == 0u) ? CF_TRUE
                                 : cbor_fail(&s, cbor_at(&s), CF_REASON_TRAILING,
                                             "bytes after the document");
}

cf_bool cfi_cbor_lazy_named(const cf_blob* in, size_t at, const char* name, size_t n) {
    cbor_scan   s;
    cbor_head   h;
    const char* p    = NULL;
    size_t      k    = 0;
    size_t      done = 0;

    (void)memset(&h, 0, sizeof h);
    cbor_lazy_scan(&s, in, at, NULL);
    /* The name was read when the document was opened: nothing is refused. */
    if (!cbor_head_read(&s, &h)) {
        return CF_FALSE;
    }
    if (!h.indef) {
        return ((h.arg == (cf_u64)n) && (memcmp(s.v.p, name, n) == 0)) ? CF_TRUE
                                                                       : CF_FALSE;
    }
    for (;;) {
        if (!cbor_head_read(&s, &h)) {
            return CF_FALSE;
        }
        if (h.brk != CF_FALSE) {
            break;
        }
        if (!cbor_definite(&s, &h, &p, &k) || (k > (n - done)) ||
            (memcmp(name + done, p, k) != 0)) {
            return CF_FALSE;
        }
        done += k;
    }
    return (done == n) ? CF_TRUE : CF_FALSE;
}

size_t cfi_cbor_lazy_name(const cf_blob* in, size_t at, char* buf, size_t cap) {
    cbor_scan   s;
    cbor_head   h;
    const char* p = NULL;
    size_t      n = 0;

    (void)memset(&h, 0, sizeof h);
    cbor_lazy_scan(&s, in, at, NULL);
    /* As above, nothing is refused. */
    if (!cbor_head_read(&s, &h) ||
        !(h.indef ? cbor_chunks(&s, &n, NULL) : cbor_definite(&s, &h, &p, &n))) {
        return 0;
    }
    if (n < cap) {
        if (h.indef != CF_FALSE) {
            cbor_lazy_scan(&s, in, at + 1u, NULL); /* past the string's head */
            (void)cbor_chunks(&s, &n, buf);
        } else {
            (void)memcpy(buf, p, n);
        }
        buf[n] = '\0';
    }
    return n;
}

cf_bool cfi_cbor_lazy_value(const cf_blob* in, size_t at, cf_arena* ar, cf_value* v,
                            cf_error* err) {
    cbor_scan    s;
    cbor_head    h;
    cfi_lazy_got got;
    cf_doc_sink  sink;

    (void)memset(&h, 0, sizeof h);
    cfi_lazy_sink(&got, ar, &sink);
    cbor_lazy_scan(&s, in, at, NULL);
    do {
        if (!cbor_head_read(&s, &h)) {
            break;
        }
    } while (h.major == 6u);
    got.slice = ((h.major == 3u) && !h.indef) ? CF_TRUE : CF_FALSE;
    s.v.p     = s.v.base + at;
    s.err     = err;
    s.out     = &sink;
    if (!cbor_item(&s, NULL, 0)) {
        return got.full ? cf_error_set(err, CF_E_MEMORY, NULL, s.name,
                                       "no room to decode a CBOR text string")
                        : CF_FALSE;
    }
    *v = got.v;
    return CF_TRUE;
}
#endif /* CF_WITH_LAZY */

#if CF_WITH_EMIT

cf_bool cfi_cbor_decode_writeback(const cf_blob* in, const cf_doc_sink* out,
                                  cf_error* err) {
    return cbor_decode_in(in, out, NULL, CF_TRUE, err);
}

const cf_codec cf_codec_cbor = {sizeof(cf_codec),
                                "cbor",
                                ".cbor",
                                CF_CODEC_READ | CF_CODEC_WRITE | CF_CODEC_TYPED |
                                    CF_CODEC_ARRAYS | CF_CODEC_BINARY,
                                cbor_decode,
                                cfi_cbor_encoder,
                                sizeof(cbor_enc),
                                NULL,
                                NULL,
                                CBOR_STREAM,
                                NULL};

#else /* !CF_WITH_EMIT: read only */

const cf_codec cf_codec_cbor = {sizeof(cf_codec),
                                "cbor",
                                ".cbor",
                                CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS |
                                    CF_CODEC_BINARY,
                                cbor_decode,
                                NULL,
                                0,
                                NULL,
                                NULL,
                                CBOR_STREAM,
                                NULL};

#endif /* CF_WITH_EMIT */

#endif /* CF_WITH_CBOR */
