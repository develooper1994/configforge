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

#include <float.h>
#include <string.h>
#include <stddef.h>

#if CF_WITH_MSGPACK && CF_WITH_EMIT

/* ================================================================== *
 * Writing
 * ================================================================== */

/* A first byte and the n bytes of `arg` after it, big-endian. */
static void mp_put(cf_sink* out, unsigned first, cf_u64 arg, size_t n) {
    unsigned char b[9];
    size_t        i;

    b[0] = (unsigned char)first;
    for (i = 0; i < n; ++i) {
        b[1 + i] = (unsigned char)((arg >> (8u * (unsigned)(n - 1 - i))) & 0xFFu);
    }
    cf_sink_write(out, (const char*)b, n + 1);
}

/* A string's head in its shortest form; false past 32 bits. */
static cf_bool mp_put_str_head(cf_sink* out, cf_u64 n) {
    if (n < 32u) {
        mp_put(out, 0xA0u | (unsigned)n, 0, 0);
    } else if (n <= 0xFFu) {
        mp_put(out, 0xD9u, n, 1);
    } else if (n <= 0xFFFFu) {
        mp_put(out, 0xDAu, n, 2);
    } else if (n <= 0xFFFFFFFFu) {
        mp_put(out, 0xDBu, n, 4);
    } else {
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* A string; with `escape`, each ${ as $${, which the length counts. */
static cf_bool mp_put_text(cf_sink* out, const char* p, size_t n, cf_bool escape) {
    size_t from = 0, extra = 0;

    if (escape) {
        extra = cf_text_ref_count(p, n);
    }
    if (!mp_put_str_head(out, (cf_u64)n + (cf_u64)extra)) {
        return CF_FALSE;
    }
    if (extra != 0) {
        size_t i;
        for (i = cf_text_ref_next(p, n, 0); i < n; i = cf_text_ref_next(p, n, i + 1)) {
            cf_sink_write(out, p + from, i + 1 - from);
            cf_sink_putc(out, '$');
            from = i + 1;
        }
    }
    cf_sink_write(out, p + from, n - from);
    return CF_TRUE;
}

/* An integer in its shortest form. */
static void mp_put_int(cf_sink* out, cf_i64 i) {
    if (i >= 0) {
        cf_u64 u = (cf_u64)i;

        if (u <= 0x7Fu) {
            mp_put(out, (unsigned)u, 0, 0);
        } else if (u <= 0xFFu) {
            mp_put(out, 0xCCu, u, 1);
        } else if (u <= 0xFFFFu) {
            mp_put(out, 0xCDu, u, 2);
        } else if (u <= 0xFFFFFFFFu) {
            mp_put(out, 0xCEu, u, 4);
        } else {
            mp_put(out, 0xCFu, u, 8);
        }
        return;
    }
    /* Two's complement: (cf_u64)i is i modulo 2^64, and mp_put writes its
       low n bytes. */
    if (i >= -32) {
        mp_put(out, (unsigned)(i + 256), 0, 0);
    } else if (i >= -128) {
        mp_put(out, 0xD0u, (cf_u64)i, 1);
    } else if (i >= -32768) {
        mp_put(out, 0xD1u, (cf_u64)i, 2);
    } else if (i >= -2147483647L - 1) {
        mp_put(out, 0xD2u, (cf_u64)i, 4);
    } else {
        mp_put(out, 0xD3u, (cf_u64)i, 8);
    }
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
        mp_put(out, 0xCAu, single, 4);
        return;
    }
    /* A double past FLT_MAX is not converted: that is undefined. The
       single is judged by its stored bits. */
    if (d <= (double)FLT_MAX && d >= -(double)FLT_MAX) {
        f = (float)d;
        memcpy(&single, &f, sizeof single);
        if (cf_f64_from_f32_bits(single) == d) {
            mp_put(out, 0xCAu, single, 4);
            return;
        }
    }
    mp_put(out, 0xCBu, bits, 8);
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

    if (e->depth < -1 || e->depth >= CF_MAX_DEPTH - 1) {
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
    mp_put(e->out, head, 0, 4);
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
        mp_put(e->out, 0xC0u, 0, 0);
        break;
    case CF_TYPE_BOOL:
        mp_put(e->out, v->u.b ? 0xC3u : 0xC2u, 0, 0);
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

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = mp_enc_table;
    sink->begin_array = mp_enc_array;
    sink->scalar      = mp_enc_scalar;
    sink->end         = mp_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

#endif /* CF_WITH_MSGPACK && CF_WITH_EMIT */
