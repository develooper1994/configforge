/*
 * ion_emit.c - the writer of Amazon Ion 1.0, the binary encoding, linked only where
 * CF_WITH_EMIT is on (D-150); the codec's table is in ion.c with the reader. C89.
 *
 * Two things stand before what they are known from: a value's length, and the table of
 * the names. A writer has no storage of its own, so both are done in the sink's buffer:
 *
 * - A container is written behind one byte kept for its head. When it ends with a
 * length past 13, what it holds is moved up by the bytes that the length takes.
 * - A name gets its number when it is met. Its text goes to the far end of the buffer,
 *   each byte below the one before. When the document has ended the names lie behind it
 *   backwards, and turning both over puts them before it. Until then the two never meet
 *   where the whole fits; where it does not, nothing but the length is asked for.
 *
 * A name that came before has its number again while it is among the last ones, which
 * are kept in the encoder's state; else it has one more, which Ion allows.
 */

#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "ion_internal.h"
#include "sink_internal.h"

#include <float.h>
#include <stddef.h>
#include <string.h>

#if CF_WITH_ION && CF_WITH_EMIT

#define ION_MARKER 4u   /* the bytes of the version marker */
#define ION_FIRST 10u   /* the first symbol of a document's own */
#define ION_VARUINT 10u /* the most bytes of a number of 64 bits */
#define ION_ROOM                                                                       \
    24u /* for a head or a number: more than cfi_sink_put copies at once               \
         */
#define ION_SEEN_HEAD 5u  /* of an entry of `seen`, before its text */
#define ION_SEEN_TEXT 64u /* the longest name kept there */

/* ---- the sink's buffer ---------------------------------------------------------- */

/* The bytes of the buffer that a document at `base` may have: cf_sink_write keeps one
   more, for the terminator. */
static size_t ion_space(const ion_enc* e) {
    const cf_sink* const out = e->out;

    return ((out->buf != NULL) && (out->cap > (e->base + 1u)))
               ? ((out->cap - e->base) - 1u)
               : 0u;
}

/* A number of seven bits a byte at the end of `b`, the last marked: where it begins. */
static size_t ion_varuint_at(char* b, cf_u64 x) {
    cf_u64 left = x >> 7;
    size_t at   = ION_VARUINT - 1u;

    b[at] = (char)(unsigned char)(0x80u | (unsigned)(x & 0x7Fu));
    while (left != 0u) {
        --at;
        b[at] = (char)(unsigned char)(left & 0x7Fu);
        left >>= 7;
    }
    return at;
}

static void ion_put_varuint(cf_sink* out, cf_u64 x) {
    char         b[ION_ROOM];
    const size_t at = ion_varuint_at(b, x);

    cfi_sink_put(out, &b[at], ION_VARUINT - at);
}

/* The head of a value of `n` bytes in `b`, ION_ROOM of them: its bytes. */
static size_t ion_head_in(char* b, unsigned type, size_t n) {
    char   len[ION_VARUINT];
    size_t at;

    if (n < 14u) {
        b[0] = (char)(unsigned char)((type << 4) | (unsigned)n);
        return 1u;
    }
    at   = ion_varuint_at(len, (cf_u64)n);
    b[0] = (char)(unsigned char)((type << 4) | 14u);
    (void)memcpy(&b[1], &len[at], ION_VARUINT - at);
    return (ION_VARUINT - at) + 1u;
}

static void ion_put_head(cf_sink* out, unsigned type, size_t n) {
    char         b[ION_ROOM];
    const size_t bytes = ion_head_in(b, type, n);

    cf_sink_write(out, b, bytes);
}

/* `bytes` bytes of `x`, the highest first. cfi_sink_head has more room than it says
   written over, where the names may be. */
static void ion_big(cf_sink* out, unsigned first, cf_u64 x, size_t bytes) {
    cf_u64 left = x;
    char   b[ION_ROOM];
    size_t i;

    b[0] = (char)(unsigned char)first;
    for (i = bytes; i > 0u; --i) {
        b[i] = (char)(unsigned char)(left & 0xFFu);
        left >>= 8;
    }
    cf_sink_write(out, b, bytes + 1u);
}

/* ---- names ----------------------------------------------------------------------- */

/* `n` more bytes of the names, at the far end of the buffer and backwards. */
static void ion_keep(ion_enc* e, const char* p, size_t n) {
    const size_t space = ion_space(e);

    if ((space >= e->names) && ((space - e->names) >= n)) {
        char* const to = &e->out->buf[e->base + (space - e->names)];
        size_t      i;

        for (i = 0u; i < n; ++i) {
            *(to - (i + 1u)) = p[i];
        }
    }
    e->names += n;
}

/* Whether the name at `at` of `seen` is this one. */
static cf_bool ion_is_seen(const ion_enc* e, size_t at, const char* p, size_t n) {
    return ((at < e->used) && ((size_t)e->seen[at] == n) &&
            (memcmp(&e->seen[at + ION_SEEN_HEAD], p, n) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

/* The number of a name, a new one's text kept. The names of a record come in the order
   of the one before it, so the one behind the last found is looked at first. */
static cf_u32 ion_symbol_of(ion_enc* e, const char* p, size_t n) {
    char   head[ION_ROOM];
    size_t bytes;
    size_t at = e->next;
    size_t i;
    cf_u32 symbol = 0u;

    if (n <= ION_SEEN_TEXT) {
        if (!ion_is_seen(e, at, p, n)) {
            at = 0u;
            while ((at < e->used) && !ion_is_seen(e, at, p, n)) {
                at += (size_t)e->seen[at] + ION_SEEN_HEAD;
            }
        }
        if (at < e->used) {
            for (i = 1u; i < ION_SEEN_HEAD; ++i) {
                symbol = (symbol << 8) | (cf_u32)e->seen[at + i];
            }
            e->next = at + n + ION_SEEN_HEAD;
            return symbol;
        }
    }
    symbol = e->symbol;
    ++e->symbol;
    bytes = ion_head_in(head, 8u, n);
    ion_keep(e, head, bytes);
    ion_keep(e, p, n);
    if ((n <= ION_SEEN_TEXT) && ((n + ION_SEEN_HEAD) <= sizeof e->seen)) {
        if (((sizeof e->seen) - e->used) < (n + ION_SEEN_HEAD)) {
            e->used = 0u; /* full: emptied, as Smile's tables are */
        }
        at          = e->used;
        e->seen[at] = (unsigned char)n;
        for (i = 1u; i < ION_SEEN_HEAD; ++i) {
            e->seen[at + i] = (unsigned char)((symbol >> (8u * (4u - i))) & 0xFFu);
        }
        (void)memcpy(&e->seen[at + ION_SEEN_HEAD], p, n);
        e->used += n + ION_SEEN_HEAD;
        e->next = e->used;
    }
    return symbol;
}

/* What stands before a member of the container that is open: in a struct its name. */
static cf_bool ion_member(ion_enc* e, const char* name, size_t n) {
    if ((e->open[e->depth] & 1u) != 0u) {
        return CF_TRUE;
    }
    if ((name == NULL) || (e->symbol == 0xFFFFFFFFu)) {
        return CF_FALSE;
    }
    ion_put_varuint(e->out, (cf_u64)ion_symbol_of(e, name, n));
    return CF_TRUE;
}

/* ---- values ---------------------------------------------------------------------- */

static void ion_integer(cf_sink* out, cf_i64 i) {
    const cf_u64 x    = (i < 0) ? (0u - (cf_u64)i) : (cf_u64)i;
    unsigned     type = (i < 0) ? 3u : 2u;
    size_t       n    = 0u;
    cf_u64       left = x;

    while (left != 0u) {
        ++n;
        left >>= 8;
    }
    ion_big(out, (type << 4) | (unsigned)n, x, n);
}

#if CF_WITH_REAL
/* A zero is a float of no byte, a real that a single has is one of four. */
static void ion_real(cf_sink* out, double d) {
    const cf_u64 bits = cf_f64_bits(d);

    if (bits == 0u) {
        cfi_sink_putc(out, '\x40');
        return;
    }
    /* A double past FLT_MAX is not converted: that is undefined. The single is judged
       by its stored bits. */
    if ((d <= (double)FLT_MAX) && (d >= -(double)FLT_MAX)) {
        const float f      = (float)d;
        cf_u32      single = 0u;

        (void)memcpy(&single, &f, sizeof single);
        if (cf_f64_bits(cf_f64_from_f32_bits(single)) == bits) {
            ion_big(out, 0x44u, (cf_u64)single, 4u);
            return;
        }
    }
    ion_big(out, 0x48u, bits, 8u);
}
#endif

static cf_bool ion_enc_open(ion_enc* e, const char* name, size_t n, size_t list) {
    /* `open` holds a place twice over. */
    if ((e->depth >= (e->most - 1)) ||
        ((e->depth >= 0) && ((e->out->len - e->base) > (((size_t)-1) / 4u)))) {
        return CF_FALSE;
    }
    if (e->depth < 0) {
        e->base   = e->out->len;
        e->names  = 0u;
        e->symbol = ION_FIRST;
        e->used   = 0u;
        e->next   = 0u;
    } else if (!ion_member(e, name, n)) {
        return CF_FALSE;
    } else {
        /* in its container */
    }
    ++e->depth;
    e->open[e->depth] = ((e->out->len - e->base) * 2u) | list;
    cfi_sink_putc(e->out, '\0');
    return CF_TRUE;
}

static cf_bool ion_enc_table(void* ctx, const char* name, size_t n) {
    return ion_enc_open((ion_enc*)ctx, name, n, 0u);
}

static cf_bool ion_enc_array(void* ctx, const char* name, size_t n) {
    return ion_enc_open((ion_enc*)ctx, name, n, 1u);
}

static cf_bool ion_enc_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                              cf_bool textual, const cf_loc* at) {
    ion_enc* const e  = (ion_enc*)ctx;
    cf_bool        ok = CF_TRUE;

    (void)at;
    if ((e->depth < 0) || (textual == CFI_TEXTUAL_NUMBER) || !ion_member(e, name, n)) {
        return CF_FALSE; /* no form here for a number past 64 bits */
    }
    switch (v->type) {
    case CF_TYPE_TEXT: {
        const size_t extra = ((e->head.flags & CF_ENCODE_ESCAPE_REFS) != 0u)
                                 ? cf_text_ref_count(v->u.t.p, v->u.t.n)
                                 : 0u;

        ion_put_head(e->out, 8u, v->u.t.n + extra);
        cfi_sink_text_refs(e->out, v->u.t.p, v->u.t.n, extra);
        break;
    }
    case CF_TYPE_NULL:
        cfi_sink_putc(e->out, '\x0F');
        break;
    case CF_TYPE_BOOL:
        cfi_sink_putc(e->out, (v->u.b != CF_FALSE) ? '\x11' : '\x10');
        break;
    case CF_TYPE_INT:
        ion_integer(e->out, v->u.i);
        break;
    case CF_TYPE_REAL:
#if CF_WITH_REAL
        ion_real(e->out, v->u.r);
#else
        ok = CF_FALSE;
#endif
        break;
    }
    return ok;
}

/* ---- the end --------------------------------------------------------------------- */

static void ion_turn(char* p, size_t n) {
    size_t i = 0u;
    size_t j = n;

    while ((i + 1u) < j) {
        const char c = p[i];

        --j;
        p[i] = p[j];
        p[j] = c;
        ++i;
    }
}

/* The document has ended: the marker, and the table of its names where it has some, are
   put before it. */
static void ion_finish(const ion_enc* e) {
    static const char marker[ION_MARKER] = {'\xE0', '\x01', '\x00', '\xEA'};
    cf_sink* const    out                = e->out;
    const size_t      came               = out->len - e->base;
    char              list[ION_ROOM];
    char              table[ION_ROOM];
    char              wrap[ION_ROOM];
    char              head[ION_MARKER + (3u * ION_ROOM) + 3u];
    size_t            n = ION_MARKER;
    size_t            space;

    (void)memcpy(head, marker, sizeof marker);
    if (e->names != 0u) {
        /* $ion_symbol_table::{symbols:[the names]} */
        const size_t in_list  = ion_head_in(list, 11u, e->names);
        const size_t in_table = ion_head_in(table, 13u, 1u + in_list + e->names);
        const size_t in_wrap =
            ion_head_in(wrap, 14u, 2u + in_table + 1u + in_list + e->names);

        (void)memcpy(&head[n], wrap, in_wrap);
        n += in_wrap;
        head[n]      = '\x81'; /* one byte of annotations, */
        head[n + 1u] = '\x83'; /* $ion_symbol_table */
        n += 2u;
        (void)memcpy(&head[n], table, in_table);
        n += in_table;
        head[n] = '\x87'; /* symbols */
        ++n;
        (void)memcpy(&head[n], list, in_list);
        n += in_list;
    }
    space = ion_space(e);
    if ((n + e->names + came) <= space) {
        char* const p = &out->buf[e->base];

        (void)memmove(&p[came], &p[space - e->names], e->names);
        if (e->names != 0u) {
            ion_turn(p, came + e->names);
            ion_turn(&p[e->names], came);
        }
        (void)memmove(&p[n], p, came + e->names);
        (void)memcpy(p, head, n);
    }
    out->len += n + e->names;
}

/* A container ends: its head, and its length where that is known to need more. */
static cf_bool ion_enc_end(void* ctx) {
    ion_enc* const e = (ion_enc*)ctx;
    char           head[ION_ROOM];
    size_t         at;
    size_t         n;
    size_t         bytes;
    unsigned       type;

    if (e->depth < 0) {
        return CF_FALSE;
    }
    at    = e->open[e->depth] >> 1;
    type  = ((e->open[e->depth] & 1u) != 0u) ? 11u : 13u;
    n     = ((e->out->len - e->base) - at) - 1u;
    bytes = ion_head_in(head, type, n);
    if ((at + bytes + n) <= ion_space(e)) {
        char* const p = &e->out->buf[e->base + at];

        if (bytes > 1u) {
            (void)memmove(&p[bytes], &p[1], n);
        }
        (void)memcpy(p, head, bytes);
    }
    e->out->len += bytes - 1u;
    --e->depth;
    if (e->depth < 0) {
        ion_finish(e);
    }
    return CF_TRUE;
}

cf_bool cfi_ion_encoder(cf_sink* out, void* state, cf_doc_sink* sink) {
    ion_enc* const e = (ion_enc*)state;

    if ((e == NULL) || (sink == NULL)) {
        return CF_FALSE;
    }
    (void)memset(e, 0, sizeof *e);
    e->out   = out;
    e->depth = -1;
    e->most  = CF_MAX_DEPTH;
    e->open  = e->own;

    sink->size        = offsetof(cf_doc_sink, reserve_text);
    sink->begin_table = ion_enc_table;
    sink->begin_array = ion_enc_array;
    sink->scalar      = ion_enc_scalar;
    sink->end         = ion_enc_end;
    sink->ctx         = e;
    return CF_TRUE;
}

size_t cfi_ion_enc_room(size_t most) {
    return most * sizeof(size_t);
}

void cfi_ion_enc_deepen(void* state, void* room, size_t most) {
    ion_enc* const e = (ion_enc*)state;

    (void)memset(room, 0, cfi_ion_enc_room(most));
    e->open = (size_t*)room;
    e->most = (int)most;
}

#endif /* CF_WITH_ION && CF_WITH_EMIT */
