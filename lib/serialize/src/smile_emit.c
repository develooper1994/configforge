/*
 * smile_emit.c - the writer of Smile, linked only where CF_WITH_EMIT is on (D-150);
 * the codec's table is in smile.c with the reader. C89.
 *
 * The header says that no name and no text is shared, so nothing has to be
 * remembered; the document is larger than it could be and every reader takes it.
 */

#include "smile_internal.h"
#include "sink_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_SMILE && CF_WITH_EMIT

static void sm_byte(cf_sink* out, unsigned b) {
    cfi_sink_putc(out, (char)(unsigned char)b);
}

/* Its zigzag form in six bits after as many sevens as it takes, the last byte
   marked. */
static void sm_put_vint(cf_sink* out, cf_u64 z) {
    char   b[10];
    size_t at = sizeof b - 1u;
    cf_u64 v  = z >> 6;

    b[at] = (char)(unsigned char)(0x80u | (unsigned)(z & 0x3Fu));
    while (v != 0u) {
        --at;
        b[at] = (char)(unsigned char)(v & 0x7Fu);
        v     = v >> 7;
    }
    cfi_sink_put(out, &b[at], sizeof b - at);
}

static void sm_put_int(cf_sink* out, cf_i64 i) {
    /* Zigzag: twice the magnitude, less one for a negative. */
    const cf_u64 z = (i < 0) ? (((cf_u64)(-(i + 1)) << 1) | 1u) : ((cf_u64)i << 1);

    if (z < 32u) {
        sm_byte(out, 0xC0u | (unsigned)z);
    } else {
        sm_byte(out, (z <= 0xFFFFFFFFu) ? 0x24u : 0x25u);
        sm_put_vint(out, z);
    }
}

#if CF_WITH_REAL
/* A float 64 in ten bytes of seven bits. */
static void sm_put_real(cf_sink* out, double d) {
    const cf_u64 bits = cf_f64_bits(d);
    char         b[11];
    unsigned     i;

    b[0] = ')';
    for (i = 0; i < 10u; ++i) {
        b[1u + i] = (char)(unsigned char)((bits >> (7u * (9u - i))) & 0x7Fu);
    }
    cfi_sink_put(out, b, sizeof b);
}
#endif

static cf_bool sm_is_ascii(const char* p, size_t n) {
    unsigned char all = 0u;
    size_t        i;

    for (i = 0; i < n; ++i) {
        all = (unsigned char)(all | (unsigned char)p[i]);
    }
    return (all < 0x80u) ? CF_TRUE : CF_FALSE;
}

/* The bytes with an end mark, which no UTF-8 has in it. */
static cf_bool sm_put_long(cf_sink* out, unsigned mark, const char* p, size_t n,
                           size_t extra) {
    if (memchr(p, 0xFC, n) != NULL) {
        return CF_FALSE;
    }
    sm_byte(out, mark);
    if (extra == 0u) {
        cfi_sink_put(out, p, n);
    } else {
        cfi_sink_text_refs(out, p, n, extra);
    }
    sm_byte(out, 0xFCu);
    return CF_TRUE;
}

static cf_bool sm_put_key(cf_sink* out, const char* p, size_t n) {
    if (n == 0u) {
        sm_byte(out, 0x20u);
        return CF_TRUE;
    }
    if ((n <= 64u) && sm_is_ascii(p, n)) {
        sm_byte(out, 0x80u + ((unsigned)n - 1u));
    } else if ((n >= 2u) && (n <= 57u)) {
        sm_byte(out, 0xC0u + ((unsigned)n - 2u));
    } else {
        return sm_put_long(out, 0x34u, p, n, 0u);
    }
    cfi_sink_put(out, p, n);
    return CF_TRUE;
}

/* With `escape`, each ${ as $${, which the length counts. */
static cf_bool sm_put_text(cf_sink* out, const char* p, size_t n, cf_bool escape) {
    const size_t  extra = (escape != CF_FALSE) ? cf_text_ref_count(p, n) : 0u;
    const size_t  size  = n + extra;
    const cf_bool ascii = sm_is_ascii(p, n);

    if (size == 0u) {
        sm_byte(out, 0x20u);
        return CF_TRUE;
    }
    if ((ascii != CF_FALSE) && (size <= 64u)) {
        sm_byte(out, 0x40u + ((unsigned)size - 1u));
    } else if ((ascii == CF_FALSE) && (size >= 2u) && (size <= 65u)) {
        sm_byte(out, 0x80u + ((unsigned)size - 2u));
    } else {
        return sm_put_long(out, (ascii != CF_FALSE) ? 0xE0u : 0xE4u, p, n, extra);
    }
    if (extra == 0u) {
        cfi_sink_put(out, p, n);
    } else {
        cfi_sink_text_refs(out, p, n, extra);
    }
    return CF_TRUE;
}

static cf_bool sm_enc_open(sm_enc* e, const char* name, size_t n, unsigned opens,
                           unsigned ends) {
    if ((e->depth < -1) || (e->depth >= (e->most - 1))) {
        return CF_FALSE;
    }
    if (e->depth < 0) {
        cfi_sink_put(e->out, ":)\n\0", 4u);
    } else if ((name != NULL) && !sm_put_key(e->out, name, n)) {
        return CF_FALSE;
    } else {
        /* an array's item has no name */
    }
    sm_byte(e->out, opens);
    ++e->depth;
    e->ends[e->depth] = (unsigned char)ends;
    return CF_TRUE;
}

static cf_bool sm_enc_table(void* ctx, const char* name, size_t n) {
    return sm_enc_open((sm_enc*)ctx, name, n, 0xFAu, 0xFBu);
}

static cf_bool sm_enc_array(void* ctx, const char* name, size_t n) {
    return sm_enc_open((sm_enc*)ctx, name, n, 0xF8u, 0xF9u);
}

static cf_bool sm_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                             cf_bool textual, const cf_loc* at) {
    sm_enc* e = (sm_enc*)ctx;

    (void)at;
    if ((e->depth < 0) || (textual == CFI_TEXTUAL_NUMBER)) {
        return CF_FALSE; /* no form here for a number past 64 bits */
    }
    if ((name != NULL) && !sm_put_key(e->out, name, n)) {
        return CF_FALSE;
    }
    switch (v->type) {
    case CF_TYPE_TEXT:
        return sm_put_text(e->out, v->u.t.p, v->u.t.n,
                           ((e->head.flags & CF_ENCODE_ESCAPE_REFS) != 0u) ? CF_TRUE
                                                                           : CF_FALSE);
    case CF_TYPE_NULL:
        sm_byte(e->out, 0x21u);
        return CF_TRUE;
    case CF_TYPE_BOOL:
        sm_byte(e->out, (v->u.b != CF_FALSE) ? 0x23u : 0x22u);
        return CF_TRUE;
    case CF_TYPE_INT:
        sm_put_int(e->out, v->u.i);
        return CF_TRUE;
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        sm_put_real(e->out, v->u.r);
        return CF_TRUE;
#else
        break;
#endif
    default:
        break;
    }
    return CF_FALSE;
}

static cf_bool sm_enc_end(void* ctx) {
    sm_enc* e = (sm_enc*)ctx;

    if (e->depth < 0) {
        return CF_FALSE;
    }
    sm_byte(e->out, e->ends[e->depth]);
    --e->depth;
    return CF_TRUE;
}

cf_bool cfi_smile_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    sm_enc* e = (sm_enc*)state;

    if ((e == NULL) || (sink == NULL)) {
        return CF_FALSE;
    }
    (void)memset(e, 0, sizeof *e);
    e->out   = out;
    e->depth = -1;
    e->most  = CF_MAX_DEPTH;
    e->ends  = e->own;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = sm_enc_table;
    sink->begin_array = sm_enc_array;
    sink->scalar      = sm_enc_scalar;
    sink->end         = sm_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

size_t cfi_smile_enc_room(size_t most) {
    return most * sizeof(unsigned char);
}

void cfi_smile_enc_deepen(void* state, void* room, size_t most) {
    sm_enc* const e = (sm_enc*)state;

    (void)memset(room, 0, cfi_smile_enc_room(most));
    e->ends = (unsigned char*)room;
    e->most = (int)most;
}

#endif /* CF_WITH_SMILE && CF_WITH_EMIT */
