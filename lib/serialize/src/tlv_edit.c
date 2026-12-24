/*
 * tlv_edit.c - a TLV document changed in its own bytes (F-3h, D-131). C89.
 *
 * The document is walked once more by its layout, for the entry with the key
 * and the nests around it. The entry's value is replaced, or the entry is
 * taken out or written after its nest's last, and then the length of each nest
 * around it is written again, from the innermost out: one that grows a byte
 * makes the next one longer too. What the layout skips or does not know is
 * never decoded. The walk is over a document the reader has taken, and what it
 * gets wrong the engine's check refuses.
 */

#include "configforge/cf_docedit.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_docedit_engine.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "tlv_internal.h"

#include <float.h>
#include <stddef.h>
#include <string.h>

#if CF_WITH_TLV && CF_WITH_DOCEDIT

/* One entry of the document. */
typedef struct tl_entry {
    cf_u32 tag;
    size_t start;
    size_t len_at; /* its length field, and that field's bytes */
    size_t len_n;
    size_t value;
    size_t n;
} tl_entry;

/* A nest the walk is in; the first is the document. */
typedef struct tl_nest {
    tl_entry          in;
    const cf_tlv_tag* tags;
    size_t            ntags;
    size_t            next;  /* the entry to read next */
    const char*       rest;  /* what is left of the key here */
    cf_u32            run;   /* the tag of the entry before, */
    size_t            index; /* and how many of it have come */
} tl_nest;

typedef struct tl_walk {
    const cf_tlv_layout* l;
    cf_doc_text*         t;
    size_t               depth;
    tl_nest              nest[CF_MAX_DEPTH + 1];
} tl_walk;

static cf_u32 tl_byte(const cf_doc_text* t, size_t at) {
    return (cf_u32)(unsigned char)t->p[at];
}

/* ------------------------------------------------------------------ *
 * The walk
 * ------------------------------------------------------------------ */

/* `w` bytes at `at` as a number. */
static cf_u32 tl_number(const cf_doc_text* t, size_t at, size_t w, int order) {
    cf_u32 v = 0u;
    size_t i;

    for (i = 0u; i < w; ++i) {
        v = (v << 8) | tl_byte(t, at + ((order == CF_TLV_LITTLE) ? (w - 1u - i) : i));
    }
    return v;
}

/* The bytes of the tag at `at`. */
static size_t tl_tag_size(const tl_walk* w, size_t at, size_t end) {
    size_t n = 1u;

    if (w->l->kind == CF_TLV_FIXED) {
        return w->l->tag_width;
    }
    if (w->l->kind == CF_TLV_BER && (tl_byte(w->t, at) & 0x1Fu) == 0x1Fu) {
        do {
            ++n;
        } while ((at + n) < end && n < 4u &&
                 (tl_byte(w->t, at + n - 1u) & 0x80u) != 0u);
    }
    return n;
}

/* The bytes of the length field at `at`, and in *skip those of them before the
   number: a BER or SIMPLE-TLV one's first byte may say how many follow. */
static size_t tl_len_size(const tl_walk* w, size_t at, size_t* skip) {
    const cf_u32 first = tl_byte(w->t, at);

    *skip = 0u;
    if (w->l->kind == CF_TLV_FIXED) {
        return w->l->length_width;
    }
    if (w->l->kind == CF_TLV_SIMPLE) {
        *skip = (first == 0xFFu) ? 1u : 0u;
        return (first == 0xFFu) ? 3u : 1u;
    }
    *skip = (first > 0x80u) ? 1u : 0u;
    return (first > 0x80u) ? (1u + (size_t)(first & 0x7Fu)) : 1u;
}

/* The next entry of the nest the walk is in; CF_FALSE past its last. */
static cf_bool tl_next(const tl_walk* w, size_t from, size_t end, tl_entry* e) {
    const int order = (w->l->kind == CF_TLV_FIXED) ? w->l->order : CF_TLV_BIG;
    size_t    at    = from;
    size_t    skip;
    size_t    size;

    if ((w->l->flags & CF_TLV_PADDING) != 0u) {
        while (at < end && (tl_byte(w->t, at) == 0u || tl_byte(w->t, at) == 0xFFu)) {
            ++at;
        }
    }
    if (at >= end) {
        return CF_FALSE;
    }
    size = tl_tag_size(w, at, end);
    if (size > (end - at)) {
        return CF_FALSE;
    }
    e->start = at;
    e->tag   = tl_number(w->t, at, size, order);
    at += size;
    if ((w->depth == 0u && (w->l->flags & CF_TLV_END) != 0u &&
         e->tag == w->l->end_tag) ||
        at >= end) {
        return CF_FALSE;
    }
    size = tl_len_size(w, at, &skip);
    if (size > (end - at)) {
        return CF_FALSE;
    }
    e->len_at = at;
    e->len_n  = size;
    e->n      = (size_t)tl_number(w->t, at + skip, size - skip, order);
    e->value  = at + size;
    return (e->n <= (end - e->value)) ? CF_TRUE : CF_FALSE;
}

/* What is left of `rest` past a member's name, or NULL. */
static const char* tl_past(const char* rest, const char* name, size_t n) {
    if (rest == NULL || rest[0] == '\0' || strncmp(rest, name, n) != 0) {
        return NULL;
    }
    return (rest[n] == '\0') ? (rest + n) : ((rest[n] == '.') ? (rest + n + 1u) : NULL);
}

static const cf_tlv_tag* tl_find(const tl_nest* in, cf_u32 tag) {
    size_t i = 0u;

    while (i < in->ntags && in->tags[i].tag != tag) {
        ++i;
    }
    return (i < in->ntags) ? &in->tags[i] : NULL;
}

/* What is left of the nest's key past the entry `x`, whose tag the layout
   gives as `e`, NULL for one it does not know. */
static const char* tl_match(const tl_walk* w, const tl_nest* in, const cf_tlv_tag* e,
                            const tl_entry* x) {
    char        name[CF_VALUE_TEXT_MAX];
    const char* rest;

    if (e == NULL) {
        /* "tag-9f02", as the reader names one that is kept */
        static const char digits[] = "0123456789abcdef";
        size_t            n        = 4u;
        size_t            i;

        if (w->l->unknown != CF_TLV_UNKNOWN_KEEP) {
            return NULL;
        }
        /* NOLINTNEXTLINE(bugprone-not-null-terminated-result): the length is n */
        (void)memcpy(name, "tag-", 4u);
        for (i = 2u * (x->len_at - x->start); i > 0u; --i) {
            name[n] = digits[(x->tag >> (4u * (i - 1u))) & 0xFu];
            ++n;
        }
        return tl_past(in->rest, name, n);
    }
    if ((e->flags & CF_TLV_SKIP) != 0u || e->key == NULL) {
        return NULL;
    }
    rest = tl_past(in->rest, e->key, strlen(e->key));
    if ((e->flags & CF_TLV_LIST) != 0u) {
        rest = tl_past(rest, name, cf_fmt(name, sizeof name, "%zu", in->index));
    }
    return rest;
}

/* The entry with the key, a nest when `nest` is set: *x and its tag's *e in the
   layout. The nests around it are the walk's, and a nest itself the last. */
static cf_bool tl_seek(tl_walk* w, const char* key, cf_bool nest, tl_entry* x,
                       const cf_tlv_tag** e) {
    w->depth         = 0u;
    w->nest[0].in.n  = w->t->n;
    w->nest[0].tags  = w->l->tags;
    w->nest[0].ntags = w->l->ntags;
    w->nest[0].rest  = key;
    if (nest && key[0] == '\0') {
        return CF_TRUE;
    }
    for (;;) {
        tl_nest*     in  = &w->nest[w->depth];
        const size_t end = in->in.value + in->in.n;
        const char*  rest;
        cf_bool      deep;

        if (!tl_next(w, in->next, end, x)) {
            if (w->depth == 0u) {
                return CF_FALSE;
            }
            --w->depth;
            continue;
        }
        in->index =
            (in->next != in->in.value && in->run == x->tag) ? (in->index + 1u) : 0u;
        in->run  = x->tag;
        in->next = x->value + x->n;
        *e       = tl_find(in, x->tag);
        rest     = tl_match(w, in, *e, x);
        if (rest == NULL) {
            continue;
        }
        deep =
            (*e != NULL)
                ? (((*e)->type == CF_TLV_NEST) ? CF_TRUE : CF_FALSE)
                : ((w->l->kind == CF_TLV_BER && (tl_byte(w->t, x->start) & 0x20u) != 0u)
                       ? CF_TRUE
                       : CF_FALSE);
        if (deep && w->depth < (size_t)CF_MAX_DEPTH && (rest[0] != '\0' || nest)) {
            ++w->depth;
            in = &w->nest[w->depth];
            (void)memset(in, 0, sizeof *in);
            in->in    = *x;
            in->tags  = (*e != NULL) ? (*e)->inner : NULL;
            in->ntags = (*e != NULL) ? (*e)->ninner : 0u;
            in->next  = x->value;
            in->rest  = rest;
        }
        if (rest[0] == '\0' && deep == nest) {
            return CF_TRUE;
        }
    }
}

/* ------------------------------------------------------------------ *
 * Lengths
 * ------------------------------------------------------------------ */

/* A width a layout gives: 1, 2 or 4, which its registration checked. */
static size_t tl_width(size_t w) {
    return (w < 4u) ? w : 4u;
}

/* `v` in `w` bytes at `out`. */
static void tl_put(unsigned char* out, cf_u64 v, size_t w, int order) {
    size_t i;

    for (i = 0u; i < w; ++i) {
        const size_t shift = 8u * ((order == CF_TLV_LITTLE) ? i : (w - 1u - i));

        out[i] = (unsigned char)((v >> shift) & 0xFFu);
    }
}

/* The length field for `n` bytes, in `had` bytes as the one it takes the place
   of when it can be, 0 for a new one: how many bytes it is, 0 when no field of
   the layout holds it. */
static size_t tl_length(const cf_tlv_layout* l, size_t n, size_t had,
                        unsigned char out[5]) {
    const cf_u64 v = (cf_u64)n;
    size_t       w = 1u;

    if (l->kind == CF_TLV_FIXED) {
        w = tl_width(l->length_width);
        tl_put(out, v, w, l->order);
        return ((v >> (8u * w)) == 0u) ? w : 0u;
    }
    if (l->kind == CF_TLV_SIMPLE) {
        if (v < 0xFFu && had <= 1u) {
            out[0] = (unsigned char)v;
            return 1u;
        }
        out[0] = 0xFFu;
        tl_put(&out[1], v, 2u, CF_TLV_BIG);
        return (v <= 0xFFFFu) ? 3u : 0u;
    }
    if (v < 0x80u && (had <= 1u || (l->flags & CF_TLV_DER) != 0u)) {
        out[0] = (unsigned char)v;
        return 1u;
    }
    while (w < 5u && (v >> (8u * w)) != 0u) {
        ++w;
    }
    if (had > (w + 1u) && (l->flags & CF_TLV_DER) == 0u) {
        w = had - 1u;
    }
    if (w > 4u) {
        return 0u;
    }
    out[0] = (unsigned char)(0x80u | w);
    tl_put(&out[1], v, w, CF_TLV_BIG);
    return w + 1u;
}

static cf_bool tl_too_long(const cf_doc_change* ch, const cf_tlv_layout* l,
                           cf_error* err) {
    return cf_error_set(err, CF_E_VALIDATE, ch->key, l->name,
                        "'%s' is too long for a length field of this layout", ch->key);
}

/* The lengths of the nests the walk is in, from the innermost out, after
   `grown` bytes were added in it and `shrunk` taken out. */
static cf_bool tl_lengths(const tl_walk* w, size_t grown, size_t shrunk,
                          const cf_doc_change* ch, cf_error* err) {
    size_t more = grown;
    size_t less = shrunk;
    size_t d;

    for (d = w->depth; d > 0u; --d) {
        const tl_entry* in = &w->nest[d].in;
        unsigned char   field[5];
        const size_t    n = tl_length(w->l, (in->n + more) - less, in->len_n, field);

        if (n == 0u) {
            return tl_too_long(ch, w->l, err);
        }
        if (!cfi_doc_splice(w->t, in->len_at, in->len_at + in->len_n,
                            (const char*)field, n)) {
            return CF_FALSE;
        }
        more += n;
        less += in->len_n;
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Values
 * ------------------------------------------------------------------ */

/* The value to write, as the layout has it. */
typedef struct tl_value {
    unsigned char* p;
    size_t         n;
} tl_value;

static cf_bool tl_unfit(const cf_doc_change* ch, const cf_tlv_layout* l, size_t w,
                        cf_error* err) {
    return cf_error_set(
        err, CF_E_VALIDATE, ch->key, l->name,
        "the value does not fit in the %zu bytes '%s' has in this layout", w, ch->key);
}

/* Whether `i` is an integer of `w` bytes. */
static cf_bool tl_int_fits(int type, cf_i64 i, size_t w) {
    const cf_u64 u = (cf_u64)i;

    if (type == CF_TLV_UINT) {
        return (i >= 0 && (w >= 8u || (u >> (8u * w)) == 0u)) ? CF_TRUE : CF_FALSE;
    }
    if (w >= 8u) {
        return CF_TRUE;
    }
    /* The bits from the sign's up are all the sign. */
    return ((((i < 0) ? ~u : u) >> ((8u * w) - 1u)) == 0u) ? CF_TRUE : CF_FALSE;
}

/* The bytes of an integer: its entry's, those it had, or the fewest. */
static cf_bool tl_int(const cf_tlv_layout* l, const cf_tlv_tag* e,
                      const cf_doc_change* ch, size_t had, tl_value* out,
                      cf_error* err) {
    const cf_i64 i = ch->value.u.i;
    size_t       w = e->width;

    if (w == 0u) {
        w = (had > 0u && (l->flags & CF_TLV_DER) == 0u && tl_int_fits(e->type, i, had))
                ? had
                : 1u;
        while (w < 8u && !tl_int_fits(e->type, i, w)) {
            ++w;
        }
    }
    if (!tl_int_fits(e->type, i, w)) {
        return tl_unfit(ch, l, w, err);
    }
    tl_put(out->p, (cf_u64)i, w, (e->order != 0) ? e->order : l->order);
    out->n = w;
    return CF_TRUE;
}

/* Packed decimal, two digits a byte. */
static cf_bool tl_bcd(const cf_tlv_layout* l, const cf_tlv_tag* e,
                      const cf_doc_change* ch, size_t had, tl_value* out,
                      cf_error* err) {
    cf_u64 left = (ch->value.u.i > 0) ? (cf_u64)ch->value.u.i : 0u;
    size_t w    = (e->width != 0u) ? e->width : ((had > 0u) ? had : 1u);
    size_t need = 1u;
    cf_u64 v    = left / 100u;
    size_t i;

    for (; v != 0u; v /= 100u) {
        ++need;
    }
    if (e->width == 0u && need > w) {
        w = need;
    }
    if (ch->value.u.i < 0 || need > w || w > 9u) {
        return tl_unfit(ch, l, w, err);
    }
    for (i = w; i > 0u; --i) {
        const unsigned two = (unsigned)(left % 100u);

        out->p[i - 1u] = (unsigned char)(((two / 10u) << 4) | (two % 10u));
        left /= 100u;
    }
    out->n = w;
    return CF_TRUE;
}

static cf_bool tl_hex(const cf_tlv_layout* l, const cf_tlv_tag* e,
                      const cf_doc_change* ch, tl_value* out, cf_error* err) {
    static const char digits[] = "0123456789abcdef";
    const char*       p        = ch->value.u.t.p;
    const size_t      n        = ch->value.u.t.n;
    size_t            i;

    for (i = 0u; i < n; ++i) {
        const char* d = (p[i] != '\0') ? strchr(digits, p[i]) : NULL;

        if (d == NULL) {
            break;
        }
        out->p[i / 2u] =
            (unsigned char)(((i % 2u) == 0u)
                                ? ((unsigned)(d - digits) << 4)
                                : (out->p[i / 2u] | (unsigned)(d - digits)));
    }
    if (i < n || (n % 2u) != 0u) {
        return cf_error_set(err, CF_E_VALIDATE, ch->key, l->name,
                            "'%s' is bytes in this layout: hexadecimal digits in "
                            "lowercase, two a byte",
                            ch->key);
    }
    out->n = n / 2u;
    if (e != NULL && e->width != 0u && out->n != e->width) {
        return tl_unfit(ch, l, e->width, err);
    }
    return CF_TRUE;
}

/* Text, with NUL bytes to its entry's width, or as the value there had them:
   to the bytes it had, or one of them after a longer text. */
static cf_bool tl_text(const cf_tlv_layout* l, const cf_tlv_tag* e,
                       const cf_doc_change* ch, const char* old, size_t had,
                       tl_value* out, cf_error* err) {
    const char*  p = ch->value.u.t.p;
    const size_t n = ch->value.u.t.n;
    size_t       w = n;

    if (memchr(p, 0, n) != NULL || !cf_text_is_utf8(p, n)) {
        return cf_error_set(err, CF_E_VALIDATE, ch->key, l->name,
                            "'%s' is text in this layout: UTF-8 with no NUL in it",
                            ch->key);
    }
    if (e->width != 0u) {
        w = e->width;
    } else if (had > 0u && old[had - 1u] == '\0') {
        w = (had > n) ? had : (n + 1u);
    } else {
        /* as long as it is */
    }
    if (n > w) {
        return tl_unfit(ch, l, w, err);
    }
    (void)memset(out->p, 0, w);
    if (n > 0u) {
        (void)memcpy(out->p, p, n);
    }
    out->n = w;
    return CF_TRUE;
}

#if CF_WITH_REAL
static cf_bool tl_real(const cf_tlv_layout* l, const cf_tlv_tag* e,
                       const cf_doc_change* ch, tl_value* out, cf_error* err) {
    const double d    = ch->value.u.r;
    cf_u64       bits = cf_f64_bits(d);

    if (e->width == 4u) {
        cf_u32 single;
        float  f;

        /* Past FLT_MAX the conversion is undefined, the infinities and NaN
           among it; any other must be the same number read back. */
        if (!(d <= (double)FLT_MAX && d >= -(double)FLT_MAX)) {
            return tl_unfit(ch, l, e->width, err);
        }
        f = (float)d;
        (void)memcpy(&single, &f, sizeof single);
        if (cf_f64_from_f32_bits(single) != d) {
            return tl_unfit(ch, l, e->width, err);
        }
        bits = single;
    }
    tl_put(out->p, bits, e->width, (e->order != 0) ? e->order : l->order);
    out->n = e->width;
    return CF_TRUE;
}
#endif

/* The change's value for the entry `e`, NULL for a tag the layout keeps unknown;
   the `had` bytes at `old` are the value there, none for a new entry. */
static cf_bool tl_encode(const tl_walk* w, const cf_tlv_tag* e, const cf_doc_change* ch,
                         const char* old, size_t had, tl_value* out, cf_error* err) {
    const int     type = (e != NULL) ? e->type : CF_TLV_HEX;
    const cf_type got  = ch->value.type;
    size_t        room = 16u + had + ((e != NULL) ? e->width : 0u);

    room += (got == CF_TYPE_TEXT) ? ch->value.u.t.n : 0u;
    out->p = (unsigned char*)cf_arena_alloc(w->t->ar, room);
    if (out->p == NULL) {
        w->t->failed = CF_TRUE;
        return cf_error_set(err, CF_E_MEMORY, ch->key, w->l->name,
                            "no room to edit the document");
    }
    if (type == CF_TLV_HEX && got == CF_TYPE_TEXT) {
        return tl_hex(w->l, e, ch, out, err);
    }
    if (type == CF_TLV_TEXT && got == CF_TYPE_TEXT) {
        return tl_text(w->l, e, ch, old, had, out, err);
    }
    if ((type == CF_TLV_INT || type == CF_TLV_UINT) && got == CF_TYPE_INT) {
        return tl_int(w->l, e, ch, had, out, err);
    }
    if (type == CF_TLV_BCD && got == CF_TYPE_INT) {
        return tl_bcd(w->l, e, ch, had, out, err);
    }
    if (type == CF_TLV_BOOL && got == CF_TYPE_BOOL) {
        out->p[0] = ch->value.u.b
                        ? (((w->l->flags & CF_TLV_DER) != 0u) ? (unsigned char)0xFFu
                                                              : (unsigned char)1u)
                        : (unsigned char)0u;
        out->n    = 1u;
        return CF_TRUE;
    }
#if CF_WITH_REAL
    if (type == CF_TLV_REAL && got == CF_TYPE_REAL) {
        return tl_real(w->l, e, ch, out, err);
    }
#endif
    return cf_error_set(err, CF_E_VALIDATE, ch->key, w->l->name,
                        "'%s' is %s in this layout", ch->key, cfi_tlv_type_word(type));
}

/* ------------------------------------------------------------------ *
 * The changes
 * ------------------------------------------------------------------ */

static cf_bool tl_set(tl_walk* w, const tl_entry* x, const cf_tlv_tag* e,
                      const cf_doc_change* ch, cf_error* err) {
    unsigned char field[5];
    tl_value      v;
    size_t        n;

    (void)memset(&v, 0, sizeof v);
    if (!tl_encode(w, e, ch, w->t->p + x->value, x->n, &v, err)) {
        return CF_FALSE;
    }
    n = tl_length(w->l, v.n, x->len_n, field);
    if (n == 0u) {
        return tl_too_long(ch, w->l, err);
    }
    return (cfi_doc_splice(w->t, x->value, x->value + x->n, (const char*)v.p, v.n) &&
            cfi_doc_splice(w->t, x->len_at, x->value, (const char*)field, n) &&
            tl_lengths(w, v.n + n, x->n + x->len_n, ch, err))
               ? CF_TRUE
               : CF_FALSE;
}

/* The tags of an entry to add for `rest` in a nest's table, from the outermost
   in: how many, 0 with `err` set when the layout has none for it. */
static size_t tl_route(const tl_walk* w, const char* rest, const cf_tlv_tag** via,
                       const cf_doc_change* ch, cf_error* err) {
    const tl_nest*    in    = &w->nest[w->depth];
    const cf_tlv_tag* tags  = in->tags;
    size_t            ntags = in->ntags;
    const char*       left  = rest;
    size_t            n     = 0u;

    while ((w->depth + n) < (size_t)CF_MAX_DEPTH) {
        const cf_tlv_tag* to   = tags;
        const char*       past = NULL; /* what `to`, once it is found, leaves */
        size_t            i;

        for (i = 0u; i < ntags && (past == NULL || past[0] != '\0'); ++i) {
            const char* p = (tags[i].key != NULL && (tags[i].flags & CF_TLV_SKIP) == 0u)
                                ? tl_past(left, tags[i].key, strlen(tags[i].key))
                                : NULL;

            if (p != NULL && (p[0] == '\0' || tags[i].type == CF_TLV_NEST ||
                              (tags[i].flags & CF_TLV_LIST) != 0u)) {
                to   = &tags[i];
                past = p;
            }
        }
        if (past == NULL) {
            break;
        }
        if ((to->flags & CF_TLV_LIST) != 0u) {
            (void)cf_error_set(err, CF_E_CAPABILITY, ch->key, w->l->name,
                               "'%s' is in an array; an array's length is changed by "
                               "writing the array",
                               ch->key);
            return 0u;
        }
        via[n] = to;
        ++n;
        if (past[0] == '\0' && to->type != CF_TLV_NEST) {
            return n;
        }
        if (past[0] == '\0') {
            (void)cf_error_set(err, CF_E_VALIDATE, ch->key, w->l->name,
                               "'%s' is %s in this layout", ch->key,
                               cfi_tlv_type_word(to->type));
            return 0u;
        }
        tags  = to->inner;
        ntags = to->ninner;
        left  = past;
    }
    (void)cf_error_set(err, CF_E_CAPABILITY, ch->key, w->l->name,
                       "'%s' is not in the layout '%s'", ch->key, w->l->name);
    return 0u;
}

/* A tag's bytes at `out`: how many. */
static size_t tl_tag_put(const cf_tlv_layout* l, cf_u32 tag, unsigned char* out) {
    size_t n = 1u;

    if (l->kind == CF_TLV_FIXED) {
        n = tl_width(l->tag_width);
    } else {
        while (n < 4u && (tag >> (8u * n)) != 0u) {
            ++n;
        }
    }
    tl_put(out, tag, n, (l->kind == CF_TLV_FIXED) ? l->order : CF_TLV_BIG);
    return n;
}

static cf_bool tl_add(tl_walk* w, const char* rest, const cf_doc_change* ch,
                      cf_error* err) {
    const cf_tlv_tag* via[CF_MAX_DEPTH];
    const tl_entry*   in    = &w->nest[w->depth].in;
    size_t            count = tl_route(w, rest, via, ch, err);
    size_t            at    = in->value;
    size_t            n;
    tl_entry          x;
    tl_value          v;

    (void)memset(&v, 0, sizeof v);
    if (count == 0u || !tl_encode(w, via[count - 1u], ch, "", 0u, &v, err)) {
        return CF_FALSE;
    }
    /* After the nest's last entry: before padding, and the end tag. */
    while (tl_next(w, at, in->value + in->n, &x)) {
        at = x.value + x.n;
    }
    if (!cfi_doc_splice(w->t, at, at, (const char*)v.p, v.n)) {
        return CF_FALSE;
    }
    n = v.n;
    for (; count > 0u; --count) {
        unsigned char head[9];
        const size_t  tag = tl_tag_put(w->l, via[count - 1u]->tag, head);
        const size_t  len = tl_length(w->l, n, 0u, &head[tag]);

        if (len == 0u) {
            return tl_too_long(ch, w->l, err);
        }
        if (!cfi_doc_splice(w->t, at, at, (const char*)head, tag + len)) {
            return CF_FALSE;
        }
        n += tag + len;
    }
    return tl_lengths(w, n, 0u, ch, err);
}

cf_bool cfi_tlv_edit(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                     const cf_doc_change* ch, cf_error* err) {
    const size_t      target = cfi_doc_find(pos, npos, ch->key);
    const cf_tlv_tag* e      = NULL;
    const char*       rest   = ch->key;
    tl_walk*          w      = (tl_walk*)cf_arena_calloc(t->ar, sizeof *w);
    const char*       in;
    tl_entry          x;

    if (w == NULL) {
        t->failed = CF_TRUE;
        return CF_TRUE; /* the engine says so */
    }
    (void)memset(&x, 0, sizeof x);
    w->t = t;
    w->l = cfi_tlv_layout_of(t->codec);
    in   = (target != 0u) ? ch->key : pos[cfi_doc_home(pos, npos, ch->key, &rest)].path;
    if (w->l == NULL || !tl_seek(w, in, (target == 0u) ? CF_TRUE : CF_FALSE, &x, &e)) {
        return cf_error_set(err, CF_E_SOURCE, ch->key, t->codec->name,
                            "the place of '%s' was not found", ch->key);
    }
    if (target == 0u) {
        return tl_add(w, rest, ch, err);
    }
    if (ch->op == CF_DOC_SET) {
        return tl_set(w, &x, e, ch, err);
    }
    return (cfi_doc_splice(t, x.start, x.value + x.n, "", 0u) &&
            tl_lengths(w, 0u, (x.value + x.n) - x.start, ch, err))
               ? CF_TRUE
               : CF_FALSE;
}

#endif /* CF_WITH_TLV && CF_WITH_DOCEDIT */
