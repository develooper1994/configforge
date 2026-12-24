/*
 * bson_emit.c - the writer of BSON, linked only where CF_WITH_EMIT is on (D-150);
 * the codec's table is in bson.c with the reader. C89.
 *
 * A document's length comes before it and is known at its end: four zero bytes are
 * written, and patched when the document closes, if the sink stored them. A sink that
 * only measures needs no patch.
 */

#include "bson_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_BSON && CF_WITH_EMIT

#define BS_LENGTH_MAX 0x7FFFFFFFu

/* The low n bytes of `v`, little-endian. */
static void bs_put(cf_sink* out, cf_u64 v, size_t n) {
    unsigned char b[8];
    size_t        i;

    for (i = 0; i < n; ++i) {
        b[i] = (unsigned char)((v >> (8u * (unsigned)i)) & 0xFFu);
    }
    cf_sink_write(out, (const char*)b, n);
}

/* An element's type and its name, in an array its number. CF_FALSE for a name that
   BSON cannot hold: one with a zero byte. */
static cf_bool bs_head(bs_enc* e, unsigned type, const char* name, size_t n) {
    bs_open*    open = &e->open[e->depth];
    char        number[24];
    const char* key = name;
    size_t      len = n;

    if (key == NULL) {
        (void)cf_u64_to_text((cf_u64)open->n, number, sizeof number);
        key = number;
        len = strlen(number);
    } else if (memchr(key, 0, len) != NULL) {
        return CF_FALSE;
    } else {
        /* the name as it is */
    }
    ++open->n;
    cf_sink_putc(e->out, (char)(unsigned char)type);
    cf_sink_write(e->out, key, len);
    cf_sink_putc(e->out, '\0');
    return CF_TRUE;
}

/* A string's length with its zero byte, the bytes, the zero; with `escape`, each ${
   as $${, which the length counts. */
static cf_bool bs_put_text(cf_sink* out, const char* p, size_t n, cf_bool escape) {
    const size_t extra = (escape != CF_FALSE) ? cf_text_ref_count(p, n) : 0u;
    size_t       from  = 0;

    if (((cf_u64)n + (cf_u64)extra) >= (cf_u64)BS_LENGTH_MAX) {
        return CF_FALSE;
    }
    bs_put(out, (cf_u64)n + (cf_u64)extra + 1u, 4u);
    if (extra != 0u) {
        size_t i;

        for (i = cf_text_ref_next(p, n, 0); i < n; i = cf_text_ref_next(p, n, i + 1u)) {
            cf_sink_write(out, &p[from], i + 1u - from);
            cf_sink_putc(out, '$');
            from = i + 1u;
        }
    }
    cf_sink_write(out, &p[from], n - from);
    cf_sink_putc(out, '\0');
    return CF_TRUE;
}

static cf_bool bs_enc_open(bs_enc* e, const char* name, size_t n, unsigned type) {
    if (e->depth < -1 || (e->depth >= (CF_MAX_DEPTH - 1))) {
        return CF_FALSE;
    }
    if ((e->depth >= 0) && !bs_head(e, type, name, n)) {
        return CF_FALSE;
    }
    if (e->out->len > (size_t)BS_LENGTH_MAX) {
        return CF_FALSE;
    }
    ++e->depth;
    e->open[e->depth].at = (cf_u32)e->out->len;
    e->open[e->depth].n  = 0;
    bs_put(e->out, 0u, 4u);
    return CF_TRUE;
}

static cf_bool bs_enc_table(void* ctx, const char* name, size_t n) {
    return bs_enc_open((bs_enc*)ctx, name, n, 0x03u);
}

static cf_bool bs_enc_array(void* ctx, const char* name, size_t n) {
    return bs_enc_open((bs_enc*)ctx, name, n, 0x04u);
}

static cf_bool bs_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                             cf_bool textual, const cf_loc* at) {
    bs_enc* e = (bs_enc*)ctx;

    (void)at;
    if ((e->depth < 0) || (textual == CFI_TEXTUAL_NUMBER)) {
        return CF_FALSE; /* no form here for a number past 64 bits */
    }
    switch (v->type) {
    case CF_TYPE_TEXT:
        return (bs_head(e, 0x02u, name, n) &&
                bs_put_text(e->out, v->u.t.p, v->u.t.n,
                            ((e->head.flags & CF_ENCODE_ESCAPE_REFS) != 0u) ? CF_TRUE
                                                                            : CF_FALSE))
                   ? CF_TRUE
                   : CF_FALSE;
    case CF_TYPE_NULL:
        return bs_head(e, 0x0Au, name, n);
    case CF_TYPE_BOOL:
        if (!bs_head(e, 0x08u, name, n)) {
            return CF_FALSE;
        }
        bs_put(e->out, (v->u.b != CF_FALSE) ? 1u : 0u, 1u);
        return CF_TRUE;
    case CF_TYPE_INT: {
        const cf_bool narrow = ((v->u.i >= (-2147483647 - 1)) && (v->u.i <= 2147483647))
                                   ? CF_TRUE
                                   : CF_FALSE;
        if (!bs_head(e, narrow ? 0x10u : 0x12u, name, n)) {
            return CF_FALSE;
        }
        /* Two's complement: (cf_u64)i is i modulo 2^64, its low bytes written. */
        bs_put(e->out, (cf_u64)v->u.i, narrow ? 4u : 8u);
        return CF_TRUE;
    }
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        if (!bs_head(e, 0x01u, name, n)) {
            return CF_FALSE;
        }
        bs_put(e->out, cf_f64_bits(v->u.r), 8u);
        return CF_TRUE;
#else
        break;
#endif
    default:
        break;
    }
    return CF_FALSE;
}

/* A document closes: its zero byte, and its length into the four bytes kept for it,
   when the sink stored them. */
static cf_bool bs_enc_end(void* ctx) {
    bs_enc*  e   = (bs_enc*)ctx;
    cf_sink* out = e->out;
    size_t   at;
    size_t   n;
    size_t   i;

    if (e->depth < 0) {
        return CF_FALSE;
    }
    cf_sink_putc(out, '\0');
    at = e->open[e->depth].at;
    n  = out->len - at;
    --e->depth;
    if (n > (size_t)BS_LENGTH_MAX) {
        return CF_FALSE;
    }
    /* As cf_sink_write: a byte at `at` is stored when at + 1 < cap. */
    if ((out->buf != NULL) && ((at + 4u) < out->cap)) {
        for (i = 0; i < 4u; ++i) {
            out->buf[at + i] = (char)(unsigned char)((n >> (8u * i)) & 0xFFu);
        }
    }
    return CF_TRUE;
}

cf_bool cfi_bson_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    bs_enc* e = (bs_enc*)state;

    if ((e == NULL) || (sink == NULL)) {
        return CF_FALSE;
    }
    (void)memset(e, 0, sizeof *e);
    e->out   = out;
    e->depth = -1;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = bs_enc_table;
    sink->begin_array = bs_enc_array;
    sink->scalar      = bs_enc_scalar;
    sink->end         = bs_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

#endif /* CF_WITH_BSON && CF_WITH_EMIT */
