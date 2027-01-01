/*
 * bplist_emit.c - the writer of Apple's binary property list, bplist00, linked only
 * where CF_WITH_EMIT is on (D-150); the codec's table is in bplist.c with the reader.
 * C89.
 *
 * A container names its members by their numbers, in as many bytes as the count of all
 * objects needs, and that is known at the end. A writer has no storage of its own, so
 * it is done in two steps and in the sink's buffer alone:
 *
 * - As the document comes, its objects are written in the order in which they end, a
 *   container behind its members with its count and no references. Only counts are
 * kept.
 * - At the end every width is known, and with it how long the document is, which is all
 *   that a sink that measures needs. Where the document has its room, the objects are
 *   moved to the end of theirs and taken from there one by one to their places, each
 *   container with the references that were missing. What is written never passes what
 *   is still to be read, for only references are added.
 *
 * Which objects a container has follows from the order: the last is the one before it,
 * and the one before a member is the one before the first that the member holds.
 *
 * Equal texts are written as often as they come: to find them needs storage.
 */

#include "configforge/cf_build_options.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "number_internal.h"
#include "plist_internal.h"
#include "sink_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_PLIST && CF_WITH_EMIT

#define BP_HEAD 8u
#define BP_TRAILER 32u
#define BP_ITEMS_MAX 0x7FFFFFFEu

/* ---- step one: the objects ----------------------------------------------------- */

/* The bytes of an integer, 1, 2, 4 or 8, as an exponent of two. */
static unsigned bp_power(cf_u64 x) {
    return (x <= 0xFFu) ? 0u : ((x <= 0xFFFFu) ? 1u : ((x <= 0xFFFFFFFFu) ? 2u : 3u));
}

/* `x` at `to` in `n` bytes, the first the highest. */
static void bp_set(char* to, cf_u64 x, size_t n) {
    cf_u64 left = x;
    size_t i;

    for (i = n; i > 0u; --i) {
        to[i - 1u] = (char)(unsigned char)(left & 0xFFu);
        left >>= 8;
    }
}

static cf_u64 bp_get(const char* p, size_t n) {
    cf_u64 x = 0u;
    size_t i;

    for (i = 0u; i < n; ++i) {
        x = (x << 8) | (cf_u64)(unsigned char)p[i];
    }
    return x;
}

static void bp_put(cf_sink* out, cf_u64 x, size_t n) {
    char b[8];

    bp_set(b, x, n);
    cfi_sink_put(out, b, n);
}

static void bp_integer(cf_sink* out, cf_u64 x) {
    const unsigned k = bp_power(x);

    cfi_sink_putc(out, (char)(unsigned char)(0x10u | k));
    bp_put(out, x, (size_t)1u << k);
}

/* A marker with its count, which is an object of its own behind it from 15 on. */
static void bp_head(cf_sink* out, unsigned kind, size_t n) {
    const unsigned low = (n < 15u) ? (unsigned)n : 15u;

    cfi_sink_putc(out, (char)(unsigned char)((kind << 4) | low));
    if (n >= 15u) {
        bp_integer(out, (cf_u64)n);
    }
}

/* A text: ASCII as it is, any other as UTF-16; with `escape`, each ${ as $${. */
static cf_bool bp_put_text(cf_sink* out, const char* p, size_t n, cf_bool escape) {
    const char* const end   = p + n;
    const size_t      extra = (escape != CF_FALSE) ? cf_text_ref_count(p, n) : 0u;
    const char*       at    = p;
    size_t            units = extra;
    cf_bool           wide  = CF_FALSE;
    size_t            i;

    for (i = 0u; i < n; ++i) {
        const unsigned char c = (unsigned char)p[i];

        /* A unit for each character, and one more for one of four bytes. */
        units += ((c & 0xC0u) != 0x80u) ? ((c >= 0xF0u) ? 2u : 1u) : 0u;
        if (c >= 0x80u) {
            wide = CF_TRUE;
        }
    }
    if (wide == CF_FALSE) {
        bp_head(out, 5u, units);
        cfi_sink_text_refs(out, p, n, extra);
        return CF_TRUE;
    }
    if (cf_text_utf8_valid(p, n) != n) {
        return CF_FALSE;
    }
    bp_head(out, 6u, units);
    while (at < end) {
        cf_u32 c = 0u;

        at += cf_text_utf8_decode(at, end, &c);
        if (c >= 0x10000u) {
            bp_put(out, (cf_u64)(0xD800u + ((c - 0x10000u) >> 10)), 2u);
            c = 0xDC00u + ((c - 0x10000u) & 0x3FFu);
        }
        bp_put(out, (cf_u64)c, 2u);
        if ((extra != 0u) && (c == 0x24u) && (at < end) && (*at == '{')) {
            bp_put(out, (cf_u64)c, 2u);
        }
    }
    return CF_TRUE;
}

/* A member of the container that is open, its key before it. */
static cf_bool bp_member(bp_enc* e, const char* name, size_t n) {
    cf_u32* const items = &e->items[e->depth];

    if ((*items >> 1) >= BP_ITEMS_MAX) {
        return CF_FALSE;
    }
    *items += 2u;
    if ((*items & 1u) == 0u) {
        if ((name == NULL) || !bp_put_text(e->out, name, n, CF_FALSE)) {
            return CF_FALSE;
        }
        ++e->objects;
        ++e->refs;
    }
    ++e->refs;
    return CF_TRUE;
}

static cf_bool bp_enc_open(bp_enc* e, const char* name, size_t n, cf_u32 array) {
    if (e->depth >= (e->most - 1)) {
        return CF_FALSE;
    }
    if (e->depth < 0) {
        e->base    = e->out->len;
        e->objects = 0u;
        e->refs    = 0u;
        cfi_sink_put(e->out, "bplist00", BP_HEAD);
    } else if (!bp_member(e, name, n)) {
        return CF_FALSE;
    } else {
        /* in its container */
    }
    ++e->depth;
    e->items[e->depth] = array;
    return CF_TRUE;
}

static cf_bool bp_enc_table(void* ctx, const char* name, size_t n) {
    return bp_enc_open((bp_enc*)ctx, name, n, 0u);
}

static cf_bool bp_enc_array(void* ctx, const char* name, size_t n) {
    return bp_enc_open((bp_enc*)ctx, name, n, 1u);
}

static cf_bool bp_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                             cf_bool textual, const cf_loc* at) {
    bp_enc* const e  = (bp_enc*)ctx;
    cf_bool       ok = CF_TRUE;

    (void)at;
    if ((e->depth < 0) || (textual == CFI_TEXTUAL_NUMBER) || !bp_member(e, name, n)) {
        return CF_FALSE; /* no form here for a number past 64 bits */
    }
    switch (v->type) {
    case CF_TYPE_TEXT:
        ok = bp_put_text(e->out, v->u.t.p, v->u.t.n,
                         ((e->head.flags & CF_ENCODE_ESCAPE_REFS) != 0u) ? CF_TRUE
                                                                         : CF_FALSE);
        break;
    case CF_TYPE_NULL:
        cfi_sink_putc(e->out, '\0');
        break;
    case CF_TYPE_BOOL:
        cfi_sink_putc(e->out, (v->u.b != CF_FALSE) ? '\x09' : '\x08');
        break;
    case CF_TYPE_INT:
        /* One below zero is its two's complement in eight bytes. */
        bp_integer(e->out, (cf_u64)v->u.i);
        break;
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        cfi_sink_putc(e->out, '\x23');
        bp_put(e->out, cf_f64_bits(v->u.r), 8u);
#else
        ok = CF_FALSE;
#endif
        break;
    }
    ++e->objects;
    return ok;
}

/* ---- step two: the references --------------------------------------------------- */

typedef struct bp_doc {
    char*  p;     /* the document */
    size_t table; /* where its offsets begin */
    size_t off;   /* the bytes of an offset */
    size_t ref;   /* and of a reference */
} bp_doc;

/* The object at `p`: its bytes without references, and of a container the members. */
static size_t bp_measure(const char* p, size_t* items) {
    const unsigned kind  = (unsigned)(unsigned char)*p >> 4;
    const unsigned low   = (unsigned)(unsigned char)*p & 15u;
    size_t         bytes = 1u;
    size_t         n     = (size_t)low;

    *items = 0u;
    if ((kind == 1u) || (kind == 2u)) {
        bytes += (size_t)1u << low;
    } else if (kind != 0u) {
        if (low == 15u) {
            const size_t width = (size_t)1u << ((unsigned)(unsigned char)p[1] & 15u);

            n = (size_t)bp_get(&p[2], width);
            bytes += 1u + width;
        }
        if (kind == 5u) {
            bytes += n;
        } else if (kind == 6u) {
            bytes += n * 2u;
        } else {
            *items = n;
        }
    } else {
        /* null, true and false are their marker */
    }
    return bytes;
}

/* The first object in the order that object `i` holds, itself when it holds none. */
static size_t bp_first(const bp_doc* d, size_t i) {
    size_t at = i;
    size_t items;

    for (;;) {
        const char* const p = &d->p[bp_get(&d->p[d->table + (at * d->off)], d->off)];
        const size_t      n = bp_measure(p, &items);

        if (items == 0u) {
            return at;
        }
        at = (size_t)bp_get(&p[n], d->ref);
    }
}

/* The references at `to` of a container of `items` members, object `i`: of a table the
   keys and then the values. */
static void bp_refer(const bp_doc* d, char* to, size_t i, size_t items, cf_bool table) {
    size_t last = i;
    size_t k;

    for (k = items; k > 0u; --k) {
        const size_t value = last - 1u;

        last = bp_first(d, value);
        if (table != CF_FALSE) {
            bp_set(&to[((items + k) - 1u) * d->ref], (cf_u64)value, d->ref);
            --last;
            bp_set(&to[(k - 1u) * d->ref], (cf_u64)last, d->ref);
        } else {
            bp_set(&to[(k - 1u) * d->ref], (cf_u64)value, d->ref);
        }
    }
}

/* The document's top has ended. */
static void bp_finish(const bp_enc* e) {
    cf_sink* const out  = e->out;
    const size_t   came = out->len - e->base;
    size_t         from;
    size_t         to = BP_HEAD;
    size_t         total;
    size_t         i;
    bp_doc         d;

    d.p     = NULL;
    d.ref   = (size_t)1u << bp_power((cf_u64)e->objects);
    d.table = came + (e->refs * d.ref);
    d.off   = (size_t)1u << bp_power((cf_u64)d.table);
    total   = d.table + (e->objects * d.off) + BP_TRAILER;
    /* As cf_sink_write: the last byte is stored when one more has room. */
    if ((out->buf != NULL) && (e->base < out->cap) && (total < (out->cap - e->base))) {
        d.p  = &out->buf[e->base];
        from = d.table - (came - BP_HEAD);
        (void)memmove(&d.p[from], &d.p[BP_HEAD], came - BP_HEAD);
        for (i = 0u; i < e->objects; ++i) {
            size_t        items = 0u;
            const cf_bool table = (((unsigned)(unsigned char)d.p[from] >> 4) == 0x0Du)
                                      ? CF_TRUE
                                      : CF_FALSE;
            const size_t  n     = bp_measure(&d.p[from], &items);

            bp_set(&d.p[d.table + (i * d.off)], (cf_u64)to, d.off);
            (void)memmove(&d.p[to], &d.p[from], n);
            from += n;
            to += n;
            bp_refer(&d, &d.p[to], i, items, table);
            to += items * d.ref * ((table != CF_FALSE) ? 2u : 1u);
        }
        to = total - BP_TRAILER;
        (void)memset(&d.p[to], 0, BP_TRAILER);
        d.p[to + 6u] = (char)(unsigned char)d.off;
        d.p[to + 7u] = (char)(unsigned char)d.ref;
        bp_set(&d.p[to + 8u], (cf_u64)e->objects, 8u);
        bp_set(&d.p[to + 16u], (cf_u64)e->objects - 1u, 8u); /* the top is the last */
        bp_set(&d.p[to + 24u], (cf_u64)d.table, 8u);
    }
    out->len = e->base + total;
}

static cf_bool bp_enc_end(void* ctx) {
    bp_enc* const e = (bp_enc*)ctx;
    cf_u32        items;

    if (e->depth < 0) {
        return CF_FALSE;
    }
    items = e->items[e->depth];
    bp_head(e->out, ((items & 1u) != 0u) ? 0x0Au : 0x0Du, (size_t)(items >> 1));
    ++e->objects;
    --e->depth;
    if (e->depth < 0) {
        bp_finish(e);
    }
    return CF_TRUE;
}

cf_bool cfi_bplist_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    bp_enc* const e = (bp_enc*)state;

    if ((e == NULL) || (sink == NULL)) {
        return CF_FALSE;
    }
    (void)memset(e, 0, sizeof *e);
    e->out   = out;
    e->depth = -1;
    e->most  = CF_MAX_DEPTH;
    e->items = e->own;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = bp_enc_table;
    sink->begin_array = bp_enc_array;
    sink->scalar      = bp_enc_scalar;
    sink->end         = bp_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

size_t cfi_bplist_enc_room(size_t most) {
    return most * sizeof(cf_u32);
}

void cfi_bplist_enc_deepen(void* state, void* room, size_t most) {
    bp_enc* const e = (bp_enc*)state;

    (void)memset(room, 0, cfi_bplist_enc_room(most));
    e->items = (cf_u32*)room;
    e->most  = (int)most;
}

#endif /* CF_WITH_PLIST && CF_WITH_EMIT */
