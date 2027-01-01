/*
 * capnp_emit.c - the writer of a Cap'n Proto message by its compiled schema (W-9), as
 * it is and packed, linked only where CF_WITH_EMIT and CF_WITH_DOM are on. The schema's
 * tables are capnp.c's. C89.
 *
 * A message is one segment, written from its start: a struct with room for all of its
 * fields, and then what its pointers lead to, each of which fills the one that was
 * waiting for it. What waits is a queue, and nothing is moved.
 *
 * A number is written as its difference from the schema's default. So one that is its
 * default is as one that was not set, and is not there when the message is read
 * (D-266).
 */

#include "capnp_internal.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "schema_internal.h"
#include "tree_emit_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_CAPNP && CF_WITH_EMIT && CF_WITH_DOM

/* A pointer's place is a number of 30 bits with a sign, and a list's words one of 29.
 */
#define CW_WORDS_MAX 0x1FFFFFFFu
#define CW_HEAD 8u /* the table of a message of one segment */

/* A struct where it is: its words of numbers from `at` on, and then its pointers. */
typedef struct cw_place {
    size_t   at;
    unsigned words;
    unsigned ptrs;
} cw_place;

/* What is still to be written. */
typedef struct cw_wait {
    const cf_dom_node* node;
    size_t             at; /* its pointer's */
    cp_type            type;
    cf_bool            here; /* at `is` itself, a group or a list's struct */
    cw_place           is;
} cw_wait;

typedef struct cw_out {
    cfi_te    d;
    cp_scan   s; /* the schema; no document is read */
    cw_wait*  waits;
    unsigned  nwaits;
    unsigned  cwaits;
    unsigned* listed; /* whether the names of a node are among the names */
} cw_out;

/* ---- the bytes ------------------------------------------------------------------- */

/* `words` of zeros at the end. */
static cf_bool cw_room(cw_out* w, cf_u64 words, size_t* at) {
    unsigned char* to;

    if (words > ((cf_u64)CW_WORDS_MAX - ((cf_u64)w->d.n / 8u))) {
        (void)cf_error_set(w->d.b.err, CF_E_SOURCE, NULL, w->d.b.name,
                           "%s: more than a segment of 29 bits of words can have",
                           w->d.b.name);
        cf_error_place(w->d.b.err, CF_REASON_BUDGET, 0, 0);
        return CF_FALSE;
    }
    *at = w->d.n;
    to  = cfi_te_room(&w->d, (size_t)words * 8u);
    if (to == NULL) {
        return CF_FALSE;
    }
    if (words != 0u) {
        (void)memset(to, 0, (size_t)words * 8u);
    }
    return CF_TRUE;
}

/* The low `width` bytes of `u`, the lowest first, where there is room for them. */
static void cw_set(cw_out* w, size_t at, cf_u64 u, unsigned width) {
    cf_u64   x = u;
    unsigned i;

    for (i = 0u; i < width; ++i) {
        w->d.buf[at + i] = (unsigned char)(x & 0xFFu);
        x >>= 8;
    }
}

/* The pointer at `at`, to `to` behind it: `kind` is its two low bits. */
static void cw_point(cw_out* w, size_t at, size_t to, unsigned kind, cf_u64 high) {
    cw_set(w, at, (((cf_u64)((to - at) / 8u) - 1u) << 2) | (cf_u64)kind, 4u);
    cw_set(w, at + 4u, high, 4u);
}

static cf_bool cw_wait_add(cw_out* w, const cw_wait* one) {
    cw_wait* const to =
        (cw_wait*)cfi_schema_room(&w->d.b, w->waits, w->nwaits, &w->cwaits, sizeof *to);

    if (to == NULL) {
        return CF_FALSE;
    }
    w->waits      = to;
    to[w->nwaits] = *one;
    ++w->nwaits;
    return CF_TRUE;
}

/* ---- the schema ------------------------------------------------------------------ */

static cf_bool cw_senseless(cw_out* w, const cp_def* d, const char* wrong) {
    (void)cfi_capnp_bad(&w->s.c, d->list.at, wrong);
    return cfi_capnp_senseless(&w->s);
}

/* The names of the struct's fields, once. */
static cf_bool cw_fields(cw_out* w, unsigned of) {
    cp_def* const d = &w->s.defs[of];

    if (!cfi_capnp_ready(&w->s, d)) {
        return CF_FALSE;
    }
    if (w->listed[of] == 0u) {
        unsigned i;

        w->listed[of] = 1u;
        for (i = 0u; (cf_u64)i < d->list.n; ++i) {
            cfi_te_named(&w->d, of, i, d->fields[i].name.p, d->fields[i].name.n);
        }
    }
    return CF_TRUE;
}

/* The number of the enum's value of that name; `*found` when it has one. */
static cf_bool cw_symbol(cw_out* w, unsigned of, const cf_text* name, cf_bool* found,
                         cf_u64* bits) {
    const cp_def* const d = &w->s.defs[of];
    unsigned            i;

    *found = CF_FALSE;
    if (w->listed[of] == 0u) {
        for (i = 0u; (cf_u64)i < d->list.n; ++i) {
            cp_str s;

            if (!cfi_capnp_symbol(&w->s, of, (cf_u64)i, &s)) {
                return CF_FALSE;
            }
            cfi_te_named(&w->d, of, i, s.p, s.n);
        }
        w->listed[of] = 1u;
    }
    i = cfi_te_find(&w->d, of, name->p, name->n);
    if (i != CFI_TREE_NONE) {
        *bits  = (cf_u64)i;
        *found = CF_TRUE;
    }
    return CF_TRUE;
}

/* ---- a number -------------------------------------------------------------------- */

/* A value that is no pointer, as its bits. */
static cf_bool cw_bits(cw_out* w, const cp_type* type, const cf_dom_node* node,
                       cf_u64* u) {
    const char* bad   = NULL;
    cf_bool     found = CF_FALSE;
    cf_value    v;

    *u = 0u;
    if (!cf_dom_value(node, &v)) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                           "a table or a list, and its type is a single value");
    }
    if (type->base == CP_VOID) {
        bad = (v.type == CF_TYPE_NULL) ? NULL : "its type has no value but null";
    } else if ((type->base == CP_FLOAT32) || (type->base == CP_FLOAT64)) {
#if CF_WITH_REAL
        cfi_te_typed(node, CF_TYPE_REAL, &v);
#endif
        bad = cfi_te_point((type->base == CP_FLOAT32) ? CF_TRUE : CF_FALSE, &v, u);
    } else if (type->base == CP_BOOL) {
        cfi_te_typed(node, CF_TYPE_BOOL, &v);
        if (v.type == CF_TYPE_BOOL) {
            *u = (v.u.b != CF_FALSE) ? 1u : 0u;
        } else {
            bad = "its type is a boolean";
        }
    } else {
        const cf_bool minus =
            ((type->base >= CP_INT8) && (type->base <= CP_INT64)) ? CF_TRUE : CF_FALSE;

        if ((v.type == CF_TYPE_TEXT) && (type->base == CP_ENUM) &&
            !cw_symbol(w, type->of, &v.u.t, &found, u)) {
            return CF_FALSE;
        }
        if (found == CF_FALSE) {
            cfi_te_typed(node, CF_TYPE_INT, &v);
            if (v.type == CF_TYPE_INT) {
                bad = cfi_te_integer(cfi_capnp_width(type->base), minus, v.u.i, u);
            } else {
                bad = ((v.type == CF_TYPE_TEXT) && (type->base == CP_ENUM))
                          ? "no value of its enum has that name"
                          : "its type is a whole number";
            }
        }
    }
    return (bad == NULL) ? CF_TRUE : cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE, bad);
}

/* The bits as the number of their `width` that is `i` after those at `at`. */
static void cw_number(cw_out* w, size_t at, cf_u64 i, unsigned width, cf_u64 bits) {
    if (width == 1u) {
        unsigned char* const to   = &w->d.buf[at + (size_t)(i / 8u)];
        const unsigned       mask = 1u << (unsigned)(i % 8u);

        *to = (unsigned char)(((unsigned)*to & ~mask) | ((bits != 0u) ? mask : 0u));
    } else {
        cw_set(w, at + ((size_t)i * (size_t)(width / 8u)), bits, width / 8u);
    }
}

/* ---- what holds others ----------------------------------------------------------- */

/* A value behind the pointer at `at`, when its turn is there. */
static cf_bool cw_later(cw_out* w, size_t at, const cp_type* type,
                        const cf_dom_node* node) {
    cw_wait one;

    if ((type->base == CP_DATA) || (type->base == CP_ANY) ||
        (type->base == CP_INTERFACE)) {
        return cfi_te_fail(&w->d, node, CF_REASON_UNSUPPORTED,
                           (type->base == CP_DATA)
                               ? "bytes, which a configuration has no type for"
                               : "a pointer to what the schema does not say");
    }
    (void)memset(&one, 0, sizeof one);
    one.node = node;
    one.at   = at;
    one.type = *type;
    return cw_wait_add(w, &one);
}

/* A struct or a group in its place. */
static cf_bool cw_here(cw_out* w, const cw_place* is, const cp_type* type,
                       const cf_dom_node* node) {
    cw_wait one;

    (void)memset(&one, 0, sizeof one);
    one.node = node;
    one.type = *type;
    one.here = CF_TRUE;
    one.is   = *is;
    return cw_wait_add(w, &one);
}

/* A field of the struct at `is`. */
static cf_bool cw_member(cw_out* w, const cw_place* is, const cp_def* d,
                         const cp_field* f, const cf_dom_node* node) {
    const unsigned width = cfi_capnp_width(f->type.base);
    cf_u64         bits  = 0u;

    if (f->type.base == CP_GROUP) {
        return cw_here(w, is, &f->type, node);
    }
    if ((width != 0u) || (f->type.base == CP_VOID)) {
        if (!cw_bits(w, &f->type, node, &bits)) {
            return CF_FALSE;
        }
        if (width != 0u) {
            if ((((cf_u64)f->at + 1u) * (cf_u64)width) > ((cf_u64)is->words * 64u)) {
                return cw_senseless(w, d, "a field past its struct");
            }
            cw_number(w, is->at, (cf_u64)f->at, width, bits ^ f->none);
        }
        return CF_TRUE;
    }
    if (f->at >= (cf_u32)is->ptrs) {
        return cw_senseless(w, d, "a field past its struct");
    }
    return cw_later(w, is->at + ((size_t)is->words * 8u) + ((size_t)f->at * 8u),
                    &f->type, node);
}

/* The struct or the group `node` at `is`, whose bytes are there. */
static cf_bool cw_struct(cw_out* w, const cw_place* is, unsigned of,
                         const cf_dom_node* node) {
    const cp_def* const d    = &w->s.defs[of];
    cf_bool             said = CF_FALSE;
    unsigned            i;

    if (cf_dom_kind(node) != CF_DOM_TABLE) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                           (d->is_group != CF_FALSE)
                               ? "its type is a group, a table here"
                               : "its type is a struct, a table here");
    }
    w->d.nnotes = 0u;
    if (!cw_fields(w, of) || !cfi_te_members(&w->d, node, of)) {
        return CF_FALSE;
    }
    for (i = 0u; i < w->d.nnotes; ++i) {
        const cp_field* const    f  = &d->fields[w->d.notes[i].field];
        const cf_dom_node* const in = w->d.notes[i].node;
        cf_value                 v;

        /* A null is not there, but as the one value of a Void. */
        if ((f->type.base == CP_VOID) || !cf_dom_value(in, &v) ||
            (v.type != CF_TYPE_NULL)) {
            if (f->tag != CP_NO_TAG) {
                if (said != CF_FALSE) {
                    return cfi_te_fail(&w->d, in, CF_REASON_STRUCTURE,
                                       "a second member of its union");
                }
                if ((((cf_u64)d->tag_at + 1u) * 16u) > ((cf_u64)is->words * 64u)) {
                    return cw_senseless(w, d, "a union's tag past its struct");
                }
                said = CF_TRUE;
                cw_number(w, is->at, (cf_u64)d->tag_at, 16u, (cf_u64)f->tag);
            }
            if (!cw_member(w, is, d, f, in)) {
                return CF_FALSE;
            }
        }
    }
    return CF_TRUE;
}

/* A struct's words of numbers and its pointers, as its pointer has them. */
static cf_u64 cw_sizes(const cp_def* d) {
    return (cf_u64)d->words | ((cf_u64)d->ptrs << 16);
}

static cf_bool cw_new_struct(cw_out* w, const cw_wait* one) {
    const cp_def* const d = &w->s.defs[one->type.of];
    cw_place            is;

    is.at    = 0u;
    is.words = d->words;
    is.ptrs  = d->ptrs;
    if (!cw_room(w, (cf_u64)d->words + (cf_u64)d->ptrs, &is.at)) {
        return CF_FALSE;
    }
    if ((d->words == 0u) && (d->ptrs == 0u)) {
        /* One of no words is at its own pointer, which would be a null one else. */
        cw_set(w, one->at, 0xFFFFFFFCu, 4u);
    } else {
        cw_point(w, one->at, is.at, 0u, cw_sizes(d));
    }
    return cw_struct(w, &is, one->type.of, one->node);
}

static cf_bool cw_text(cw_out* w, const cw_wait* one) {
    size_t   at = 0u;
    cf_value v;

    if (!cf_dom_value(one->node, &v) || (v.type != CF_TYPE_TEXT)) {
        return cfi_te_fail(&w->d, one->node, CF_REASON_STRUCTURE, "its type is a text");
    }
    /* A zero after it, which its length counts; and that has 29 bits, as a list's. */
    if (!cw_room(w,
                 ((cf_u64)v.u.t.n >= (cf_u64)CW_WORDS_MAX)
                     ? ((cf_u64)CW_WORDS_MAX + 1u)
                     : (((cf_u64)v.u.t.n / 8u) + 1u),
                 &at)) {
        return CF_FALSE;
    }
    if (v.u.t.n != 0u) {
        (void)memcpy(&w->d.buf[at], v.u.t.p, v.u.t.n);
    }
    cw_point(w, one->at, at, 1u, (((cf_u64)v.u.t.n + 1u) << 3) | 2u);
    return CF_TRUE;
}

/* A list of structs: a word that says how many and how large, and then each. */
static cf_bool cw_structs(cw_out* w, const cw_wait* one, const cp_type* type,
                          cf_u64 n) {
    const cp_def* const d    = &w->s.defs[type->of];
    const cf_u64        each = (cf_u64)d->words + (cf_u64)d->ptrs;
    const cf_dom_node*  in   = cf_dom_first(one->node);
    size_t              at   = 0u;
    cw_place            is;

    /* The count is held to what a list may have before it is multiplied. */
    if (!cw_room(w, (n > (cf_u64)CW_WORDS_MAX) ? n : ((n * each) + 1u), &at)) {
        return CF_FALSE;
    }
    cw_point(w, one->at, at, 1u, ((n * each) << 3) | 7u);
    cw_set(w, at, n << 2, 4u);
    cw_set(w, at + 4u, cw_sizes(d), 4u);
    is.at    = at + 8u;
    is.words = d->words;
    is.ptrs  = d->ptrs;
    while (in != NULL) {
        if (!cw_here(w, &is, type, in)) {
            return CF_FALSE;
        }
        is.at += (size_t)each * 8u;
        in = cf_dom_next(in);
    }
    return CF_TRUE;
}

/* The number that a list's pointer has for the bits of its elements. */
static unsigned cw_code(unsigned width) {
    unsigned code = 0u;

    if (width == 1u) {
        code = 1u;
    } else if (width == 8u) {
        code = 2u;
    } else if (width == 16u) {
        code = 3u;
    } else if (width == 32u) {
        code = 4u;
    } else if (width == 64u) {
        code = 5u;
    } else {
        /* of no bits */
    }
    return code;
}

static cf_bool cw_list(cw_out* w, const cw_wait* one) {
    const cf_dom_node* in = cf_dom_first(one->node);
    cf_u64             n  = 0u;
    cf_u64             i;
    size_t             at = 0u;
    cp_type            type;
    unsigned           width;

    if (cf_dom_kind(one->node) != CF_DOM_ARRAY) {
        return cfi_te_fail(&w->d, one->node, CF_REASON_STRUCTURE, "its type is a list");
    }
    if (!cfi_capnp_type(&w->s.c, &one->type.elem, &type)) {
        return cfi_capnp_senseless(&w->s);
    }
    while (in != NULL) {
        ++n;
        in = cf_dom_next(in);
    }
    if (type.base == CP_OF_STRUCT) {
        return cw_structs(w, one, &type, n);
    }
    width = cfi_capnp_width(type.base);
    if ((width == 0u) && (type.base != CP_VOID)) {
        if (!cw_room(w, n, &at)) {
            return CF_FALSE;
        }
        cw_point(w, one->at, at, 1u, (n << 3) | 6u);
    } else {
        /* A list of nothing has a number of elements too, which has 29 bits. */
        if ((n > (cf_u64)CW_WORDS_MAX) ||
            !cw_room(w, ((n * (cf_u64)width) + 63u) / 64u, &at)) {
            return cw_room(w, (cf_u64)CW_WORDS_MAX + 1u, &at);
        }
        cw_point(w, one->at, at, 1u, (n << 3) | (cf_u64)cw_code(width));
    }
    in = cf_dom_first(one->node);
    for (i = 0u; in != NULL; ++i) {
        cf_u64 bits = 0u;

        if ((width == 0u) && (type.base != CP_VOID)) {
            if (!cw_later(w, at + ((size_t)i * 8u), &type, in)) {
                return CF_FALSE;
            }
        } else if (!cw_bits(w, &type, in, &bits)) {
            return CF_FALSE;
        } else if (width != 0u) {
            cw_number(w, at, i, width, bits);
        } else {
            /* nothing, which has no bytes */
        }
        in = cf_dom_next(in);
    }
    return CF_TRUE;
}

/* What was waiting. */
static cf_bool cw_next(cw_out* w, const cw_wait* one) {
    if (one->here != CF_FALSE) {
        return cw_struct(w, &one->is, one->type.of, one->node);
    }
    if (one->type.base == CP_TEXT) {
        return cw_text(w, one);
    }
    return (one->type.base == CP_OF_LIST) ? cw_list(w, one) : cw_new_struct(w, one);
}

/* ---- the message ----------------------------------------------------------------- */

/* How many bytes of the word at `p` are 0. */
static unsigned cw_zeros(const unsigned char* p) {
    unsigned n = 0u;
    unsigned i;

    for (i = 0u; i < 8u; ++i) {
        n += (p[i] == 0u) ? 1u : 0u;
    }
    return n;
}

/* The message packed, as the format's own writer does it: each word is a byte that says
   which of its bytes are not 0, and those; after one of no such bytes, how many more
   there are; after one of eight, how many words of at most one 0 follow as they are. */
static cf_bool cw_pack(cw_out* w, cf_sink* out) {
    const unsigned char* const p     = w->d.buf;
    const size_t               words = w->d.n / 8u;
    /* Ten bytes a word at most. */
    unsigned char* const to = (unsigned char*)cf_arena_alloc(w->d.ar, words * 10u);
    size_t               n  = 0u;
    size_t               i  = 0u;

    if (to == NULL) {
        return cf_error_set(w->d.b.err, CF_E_MEMORY, NULL, w->d.b.name,
                            "no memory for the '%s' message", w->d.b.name);
    }
    while (i < words) {
        const unsigned char* const in  = &p[i * 8u];
        const size_t               tag = n;
        unsigned                   is  = 0u;
        unsigned                   k;
        size_t                     run = 0u;

        ++n;
        for (k = 0u; k < 8u; ++k) {
            if (in[k] != 0u) {
                is |= 1u << k;
                to[n] = in[k];
                ++n;
            }
        }
        to[tag] = (unsigned char)is;
        ++i;
        if (is == 0u) {
            while ((run < 255u) && ((i + run) < words) &&
                   (cw_zeros(&p[(i + run) * 8u]) == 8u)) {
                ++run;
            }
        } else if (is == 0xFFu) {
            while ((run < 255u) && ((i + run) < words) &&
                   (cw_zeros(&p[(i + run) * 8u]) < 2u)) {
                ++run;
            }
            (void)memcpy(&to[n + 1u], &p[i * 8u], run * 8u);
        } else {
            continue;
        }
        to[n] = (unsigned char)run;
        n += 1u + ((is != 0u) ? (run * 8u) : 0u);
        i += run;
    }
    cf_sink_write(out, (const char*)to, n);
    return CF_TRUE;
}

/* Room for what the writer keeps of the schema. */
static cf_bool cw_ready(cw_out* w) {
    const unsigned nodes = (unsigned)w->s.c.nodes.n;
    unsigned       n     = 0u;
    unsigned       i;

    /* A whole schema has no more of them than it has bytes. */
    for (i = 0u; i < nodes; ++i) {
        n += (unsigned)w->s.defs[i].list.n;
    }
    w->listed = (unsigned*)cfi_schema_again(&w->d.b, nodes, sizeof *w->listed);
    if (w->listed == NULL) {
        return CF_FALSE;
    }
    (void)memset(w->listed, 0, (size_t)nodes * sizeof *w->listed);
    return cfi_te_names(&w->d, n);
}

/* The table of one segment, and the pointer to the root. */
static cf_bool cw_head(cw_out* w, const cf_dom_node* root, unsigned which) {
    size_t  at = 0u;
    cp_type type;

    (void)memset(&type, 0, sizeof type);
    type.base = CP_OF_STRUCT;
    type.of   = which;
    return (cw_room(w, 2u, &at) && cw_later(w, CW_HEAD, &type, root)) ? CF_TRUE
                                                                      : CF_FALSE;
}

cf_bool cfi_capnp_encode(const cf_codec* self, const cf_dom* tree, size_t max_depth,
                         cf_sink* out, cf_error* err) {
    unsigned top = 0u;
    cfi_te   d;
    cw_out*  w;
    cf_bool  ok = CF_FALSE;

    (void)max_depth; /* cf_dom_write_within holds the tree to it */
    if (!cfi_te_open(&d, self, "Cap'n Proto", err)) {
        return CF_FALSE;
    }
    w = (cw_out*)cf_arena_calloc(d.ar, sizeof *w); /* too large for a small stack */
    if (w == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, self->name,
                           "no memory for the '%s' message", self->name);
    } else {
        unsigned i;

        w->d        = d;
        w->d.b.out  = &w->d.lend;
        w->d.nulls  = CF_TRUE;
        w->s.b      = w->d.b;
        w->s.schema = (const cf_codec_schema*)self->data;
        ok          = (cfi_capnp_load(&w->s, &top) && cw_ready(w) &&
                       cw_head(w, cf_dom_root(tree), top))
                          ? CF_TRUE
                          : CF_FALSE;
        for (i = 0u; (ok != CF_FALSE) && (i < w->nwaits); ++i) {
            const cw_wait one = w->waits[i]; /* the queue may move */

            ok = cw_next(w, &one);
        }
        if (ok != CF_FALSE) {
            cw_set(w, 4u, (cf_u64)((w->d.n - CW_HEAD) / 8u), 4u);
            if (w->s.schema->kind == CF_SCHEMA_CAPNP_PACKED) {
                ok = cw_pack(w, out);
            } else {
                cf_sink_write(out, (const char*)w->d.buf, w->d.n);
            }
        }
    }
    cf_arena_free(d.ar);
    return ok;
}

#endif /* CF_WITH_CAPNP && CF_WITH_EMIT && CF_WITH_DOM */
