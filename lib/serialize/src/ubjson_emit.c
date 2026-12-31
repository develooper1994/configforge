/*
 * ubjson_emit.c - the writer of UBJSON, linked only where CF_WITH_EMIT is on (D-150);
 * the codec's table is in ubjson.c with the reader. C89.
 *
 * Containers end with their marker, so that no count has to be known before the
 * items. An integer is in the narrowest type that holds it, a real in float 32 when
 * that holds it exactly.
 */

#include "ubjson_internal.h"
#include "sink_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "number_internal.h"

#include <float.h>
#include <stddef.h>
#include <string.h>

#if CF_WITH_UBJSON && CF_WITH_EMIT

/* Two's complement: (cf_u64)i is i modulo 2^64, its low bytes written. */
static void ub_put_int(cf_sink* out, cf_i64 i) {
    const cf_u64 v = (cf_u64)i;

    if ((i >= -128) && (i <= 127)) {
        cfi_sink_head(out, (unsigned char)'i', v, 1u);
    } else if ((i >= 0) && (i <= 255)) {
        cfi_sink_head(out, (unsigned char)'U', v, 1u);
    } else if ((i >= -32768) && (i <= 32767)) {
        cfi_sink_head(out, (unsigned char)'I', v, 2u);
    } else if ((i >= (-2147483647 - 1)) && (i <= 2147483647)) {
        cfi_sink_head(out, (unsigned char)'l', v, 4u);
    } else {
        cfi_sink_head(out, (unsigned char)'L', v, 8u);
    }
}

#if CF_WITH_REAL
static void ub_put_real(cf_sink* out, double d) {
    /* A double past FLT_MAX is not converted: that is undefined. The single is judged
       by its stored bits. */
    if ((d <= (double)FLT_MAX) && (d >= -(double)FLT_MAX)) {
        const float f      = (float)d;
        cf_u32      single = 0u;

        (void)memcpy(&single, &f, sizeof single);
        if (cf_f64_bits(cf_f64_from_f32_bits(single)) == cf_f64_bits(d)) {
            cfi_sink_head(out, (unsigned char)'d', (cf_u64)single, 4u);
            return;
        }
    }
    cfi_sink_head(out, (unsigned char)'D', cf_f64_bits(d), 8u);
}
#endif

/* A length and the bytes; with `escape`, each ${ as $${, which the length counts. */
static void ub_put_text(cf_sink* out, const char* p, size_t n, cf_bool escape) {
    const size_t extra = (escape != CF_FALSE) ? cf_text_ref_count(p, n) : 0u;

    ub_put_int(out, (cf_i64)n + (cf_i64)extra);
    if (extra == 0u) {
        cfi_sink_put(out, p, n);
    } else {
        cfi_sink_text_refs(out, p, n, extra);
    }
}

static cf_bool ub_enc_open(ub_enc* e, const char* name, size_t n, char opens,
                           char closes) {
    if ((e->depth < -1) || (e->depth >= (e->most - 1))) {
        return CF_FALSE;
    }
    if ((e->depth >= 0) && (name != NULL)) {
        ub_put_text(e->out, name, n, CF_FALSE);
    }
    cfi_sink_putc(e->out, opens);
    ++e->depth;
    e->closes[e->depth] = closes;
    return CF_TRUE;
}

static cf_bool ub_enc_table(void* ctx, const char* name, size_t n) {
    return ub_enc_open((ub_enc*)ctx, name, n, '{', '}');
}

static cf_bool ub_enc_array(void* ctx, const char* name, size_t n) {
    return ub_enc_open((ub_enc*)ctx, name, n, '[', ']');
}

static cf_bool ub_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                             cf_bool textual, const cf_loc* at) {
    ub_enc* e = (ub_enc*)ctx;

    (void)at;
    if ((e->depth < 0) || (textual == CFI_TEXTUAL_NUMBER)) {
        return CF_FALSE; /* no form here for a number past 64 bits */
    }
    if (cfi_value_nonfinite(v)) {
        return CF_FALSE; /* the draft writes these as null: refused, and not lost */
    }
    if (name != NULL) {
        ub_put_text(e->out, name, n, CF_FALSE);
    }
    switch (v->type) {
    case CF_TYPE_TEXT:
        cfi_sink_putc(e->out, 'S');
        ub_put_text(e->out, v->u.t.p, v->u.t.n,
                    ((e->head.flags & CF_ENCODE_ESCAPE_REFS) != 0u) ? CF_TRUE
                                                                    : CF_FALSE);
        return CF_TRUE;
    case CF_TYPE_NULL:
        cfi_sink_putc(e->out, 'Z');
        return CF_TRUE;
    case CF_TYPE_BOOL:
        cfi_sink_putc(e->out, (v->u.b != CF_FALSE) ? 'T' : 'F');
        return CF_TRUE;
    case CF_TYPE_INT:
        ub_put_int(e->out, v->u.i);
        return CF_TRUE;
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        ub_put_real(e->out, v->u.r);
        return CF_TRUE;
#else
        break;
#endif
    default:
        break;
    }
    return CF_FALSE;
}

static cf_bool ub_enc_end(void* ctx) {
    ub_enc* e = (ub_enc*)ctx;

    if (e->depth < 0) {
        return CF_FALSE;
    }
    cfi_sink_putc(e->out, e->closes[e->depth]);
    --e->depth;
    return CF_TRUE;
}

cf_bool cfi_ubjson_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    ub_enc* e = (ub_enc*)state;

    if ((e == NULL) || (sink == NULL)) {
        return CF_FALSE;
    }
    (void)memset(e, 0, sizeof *e);
    e->out    = out;
    e->depth  = -1;
    e->most   = CF_MAX_DEPTH;
    e->closes = e->own;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = ub_enc_table;
    sink->begin_array = ub_enc_array;
    sink->scalar      = ub_enc_scalar;
    sink->end         = ub_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

size_t cfi_ubjson_enc_room(size_t most) {
    return most * sizeof(char);
}

void cfi_ubjson_enc_deepen(void* state, void* room, size_t most) {
    ub_enc* const e = (ub_enc*)state;

    (void)memset(room, 0, cfi_ubjson_enc_room(most));
    e->closes = (char*)room;
    e->most   = (int)most;
}

#endif /* CF_WITH_UBJSON && CF_WITH_EMIT */
