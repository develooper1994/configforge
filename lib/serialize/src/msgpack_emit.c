/*
 * msgpack_emit.c - the writer of MessagePack, linked only where CF_WITH_EMIT is on
 * (D-150); the codec's table is in msgpack.c with the reader. C89.
 */

#include "configforge/cf_serialize.h"
#include "configforge/cf_error.h"
#include "configforge/cf_text.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"
#include "msgpack_internal.h"
#include "sink_internal.h"

#include <float.h>
#include <string.h>
#include <stddef.h>

#if CF_WITH_MSGPACK && CF_WITH_EMIT

/* ================================================================== *
 * Writing
 * ================================================================== */

/* A string's head in its shortest form; false past 32 bits. */
static cf_bool mp_put_str_head(cf_sink* out, cf_u64 n) {
    if (n < 32u) {
        cfi_sink_putc(out, (char)(unsigned char)(0xA0u | (unsigned)n));
    } else if (n <= 0xFFu) {
        cfi_sink_head(out, 0xD9u, n, 1);
    } else if (n <= 0xFFFFu) {
        cfi_sink_head(out, 0xDAu, n, 2);
    } else if (n <= 0xFFFFFFFFu) {
        cfi_sink_head(out, 0xDBu, n, 4);
    } else {
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* A string; with `escape`, each ${ as $${, which the length counts. */
static cf_bool mp_put_text(cf_sink* out, const char* p, size_t n, cf_bool escape) {
    const size_t extra = (escape != CF_FALSE) ? cf_text_ref_count(p, n) : 0u;

    if (!mp_put_str_head(out, (cf_u64)n + (cf_u64)extra)) {
        return CF_FALSE;
    }
    if (extra == 0u) {
        cfi_sink_put(out, p, n);
    } else {
        cfi_sink_text_refs(out, p, n, extra);
    }
    return CF_TRUE;
}

/* An integer in its shortest form. */
static void mp_put_int(cf_sink* out, cf_i64 i) {
    /* Two's complement: (cf_u64)i is i modulo 2^64, and what is written is its low n
       bytes. */
    const cf_u64 u    = (cf_u64)i;
    const cf_u64 most = (i < 0) ? ~u : u;
    const cf_u64 bit  = (i < 0) ? 1u : 0u; /* a sign takes one of the bits */
    unsigned     head = (i < 0) ? 0xD0u : 0xCCu;
    unsigned     size = 0u;

    if ((i >= -32) && (i <= 127)) {
        cfi_sink_putc(out, (char)(unsigned char)(u & 0xFFu));
        return;
    }
    /* Each size is asked about in its turn, with nothing to foresee. */
    size += (most > (0xFFu >> bit)) ? 1u : 0u;
    size += (most > (0xFFFFu >> bit)) ? 1u : 0u;
    size += (most > (0xFFFFFFFFu >> bit)) ? 1u : 0u;
    cfi_sink_head(out, head + size, u, (size_t)1u << size);
}

#if CF_WITH_REAL

typedef char mp_float_is_32[(sizeof(float) == 4) ? 1 : -1];

/* A real as float 32 when that holds it exactly, else float 64; NaN and
   the infinities as float 32. */
static void mp_put_real(cf_sink* out, double d) {
    cf_u64 bits = cf_f64_bits(d);
    cf_u32 single;
    float  f;

    if (((bits >> 52) & 0x7FFu) == 0x7FFu) {
        if ((bits & (((cf_u64)1 << 52) - 1u)) != 0) {
            single = 0x7FC00000u;
        } else {
            single = ((bits >> 63) != 0) ? 0xFF800000u : 0x7F800000u;
        }
        cfi_sink_head(out, 0xCAu, single, 4);
        return;
    }
    /* A double past FLT_MAX is not converted: that is undefined. The
       single is judged by its stored bits. */
    if (d <= (double)FLT_MAX && d >= -(double)FLT_MAX) {
        f = (float)d;
        memcpy(&single, &f, sizeof single);
        if (cf_f64_from_f32_bits(single) == d) {
            cfi_sink_head(out, 0xCAu, single, 4);
            return;
        }
    }
    cfi_sink_head(out, 0xCBu, bits, 8);
}

#endif /* CF_WITH_REAL */

/* One member more in the container open at the encoder's depth. */
static cf_bool mp_enc_member(mp_enc* e) {
    if (e->depth >= 0) {
        if (e->open[e->depth].n == 0xFFFFFFFFu) {
            return CF_FALSE;
        }
        ++e->open[e->depth].n;
    }
    return CF_TRUE;
}

/* A map or an array: its key in the container around it, its head with
   a count of zero, and the place of the count. */
static cf_bool mp_enc_open(mp_enc* e, const char* name, size_t n, unsigned head) {
    size_t at;

    if (e->depth < -1 || e->depth >= (e->most - 1)) {
        return CF_FALSE;
    }
    if (!mp_enc_member(e)) {
        return CF_FALSE;
    }
    if (e->depth >= 0 && name != NULL && !mp_put_text(e->out, name, n, CF_FALSE)) {
        return CF_FALSE;
    }
    at = e->out->len + 1u;
    if (at > 0xFFFFFFFFu && e->out->buf != NULL && at + 4u < e->out->cap) {
        return CF_FALSE; /* a count stored where 32 bits cannot say */
    }
    cfi_sink_head(e->out, head, 0, 4);
    ++e->depth;
    e->open[e->depth].at = (cf_u32)at;
    e->open[e->depth].n  = 0;
    return CF_TRUE;
}

static cf_bool mp_enc_table(void* ctx, const char* name, size_t n) {
    return mp_enc_open((mp_enc*)ctx, name, n, 0xDFu);
}

static cf_bool mp_enc_array(void* ctx, const char* name, size_t n) {
    return mp_enc_open((mp_enc*)ctx, name, n, 0xDDu);
}

static cf_bool mp_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                             cf_bool textual, const cf_loc* at) {
    mp_enc* e = (mp_enc*)ctx;

    if (textual == CFI_TEXTUAL_NUMBER) {
        return CF_FALSE; /* no form here for a number past 64 bits */
    }
    (void)at;
    if (!mp_enc_member(e)) {
        return CF_FALSE;
    }
    /* A key holds no $, so there is nothing in it to double. */
    if (name != NULL && !mp_put_text(e->out, name, n, CF_FALSE)) {
        return CF_FALSE;
    }
    switch (v->type) {
    case CF_TYPE_TEXT:
        return mp_put_text(e->out, v->u.t.p, v->u.t.n,
                           ((e->head.flags & CF_ENCODE_ESCAPE_REFS) != 0) ? CF_TRUE
                                                                          : CF_FALSE);
    case CF_TYPE_NULL:
        cfi_sink_putc(e->out, (char)(unsigned char)(0xC0u));
        break;
    case CF_TYPE_BOOL:
        cfi_sink_putc(e->out, (char)(unsigned char)(v->u.b ? 0xC3u : 0xC2u));
        break;
    case CF_TYPE_INT:
        mp_put_int(e->out, v->u.i);
        break;
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        mp_put_real(e->out, v->u.r);
        break;
#else
        return CF_FALSE;
#endif
    }
    return CF_TRUE;
}

/* A container closes: its count is written into the four bytes kept for
   it, when the sink stored them (a measuring sink stores nothing). */
static cf_bool mp_enc_end(void* ctx) {
    mp_enc*  e = (mp_enc*)ctx;
    cf_sink* out;
    size_t   at;
    cf_u32   n;

    if (e->depth < 0) {
        return CF_FALSE;
    }
    out = e->out;
    at  = e->open[e->depth].at;
    n   = e->open[e->depth].n;
    --e->depth;
    /* As cf_sink_write: a byte at `at` is stored when at + 1 < cap. */
    if (out->buf != NULL && at + 4u < out->cap) {
        out->buf[at]      = (char)(unsigned char)((n >> 24) & 0xFFu);
        out->buf[at + 1u] = (char)(unsigned char)((n >> 16) & 0xFFu);
        out->buf[at + 2u] = (char)(unsigned char)((n >> 8) & 0xFFu);
        out->buf[at + 3u] = (char)(unsigned char)(n & 0xFFu);
    }
    return CF_TRUE;
}

cf_bool cfi_msgpack_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    mp_enc* e = (mp_enc*)state;

    if (e == NULL || sink == NULL) {
        return CF_FALSE;
    }
    memset(e, 0, sizeof *e);
    e->out   = out;
    e->depth = -1;
    e->most  = CF_MAX_DEPTH;
    e->open  = e->own;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = mp_enc_table;
    sink->begin_array = mp_enc_array;
    sink->scalar      = mp_enc_scalar;
    sink->end         = mp_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

size_t cfi_msgpack_enc_room(size_t most) {
    return most * sizeof(mp_open);
}

void cfi_msgpack_enc_deepen(void* state, void* room, size_t most) {
    mp_enc* const e = (mp_enc*)state;

    (void)memset(room, 0, cfi_msgpack_enc_room(most));
    e->open = (mp_open*)room;
    e->most = (int)most;
}

#endif /* CF_WITH_MSGPACK && CF_WITH_EMIT */
