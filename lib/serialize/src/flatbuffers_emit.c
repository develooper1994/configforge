/*
 * flatbuffers_emit.c - the writer of a FlatBuffers buffer by its binary schema (W-9),
 * linked only where CF_WITH_EMIT and CF_WITH_DOM are on. The schema's tables are
 * flatbuffers.c's. C89.
 *
 * An offset leads forward. So a buffer can be written from its start: a table with
 * room for its offsets, and then what they lead to, each of which fills the one that
 * was waiting for it. What waits is a queue, and nothing is moved. (FlatBuffers' own
 * builder goes from the end, since it takes the parts before what has them.)
 *
 * Every part is where its type's size divides, from the start of the buffer. A field is
 * written when the document has it, also with the schema's default: the reader says of
 * one that is not there that it was not set (D-265).
 */

#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "flatbuffers_internal.h"
#include "schema_internal.h"
#include "tree_emit_internal.h"

#include <float.h>
#include <stddef.h>
#include <string.h>

#if CF_WITH_FLATBUFFERS && CF_WITH_EMIT && CF_WITH_DOM

#define FW_ALIGN_MAX 256u /* of a struct, as the compiler holds it */

/* What is still to be written. */
typedef struct fw_wait {
    const cf_dom_node* node;
    const cf_dom_node* kinds; /* of a list of unions: the list of their types */
    size_t             at;
    fb_type            type;
    cf_bool            here; /* at `at` itself, and not where an offset there leads */
} fw_wait;

typedef struct fw_out {
    cfi_te   d;
    fb_scan  s; /* the schema; no document is read */
    fw_wait* waits;
    unsigned nwaits;
    unsigned cwaits;
    unsigned*
            listed; /* whether the names of an object or an enum are among the names */
    size_t* lists;  /* an object's last list of fields, which many tables share */
} fw_out;

/* ---- the bytes ------------------------------------------------------------------- */

/* `n` zeros at a place where (place + `before`) divides by `align`. Offsets are of 31
   bits at most. */
static cf_bool fw_room(fw_out* w, size_t align, size_t before, size_t n, size_t* at) {
    const size_t   off = (w->d.n + before) % align;
    const size_t   pad = (off == 0u) ? 0u : (align - off);
    unsigned char* to;

    if ((n > (size_t)0x7FFFFFFFu) ||
        ((w->d.n + pad + before) > ((size_t)0x7FFFFFFFu - n))) {
        (void)cf_error_set(w->d.b.err, CF_E_SOURCE, NULL, w->d.b.name,
                           "%s: more than a buffer of 31 bits can have", w->d.b.name);
        cf_error_place(w->d.b.err, CF_REASON_BUDGET, 0, 0);
        return CF_FALSE;
    }
    *at = w->d.n + pad;
    to  = cfi_te_room(&w->d, pad + before + n);
    if (to == NULL) {
        return CF_FALSE;
    }
    (void)memset(to, 0, pad + before + n);
    return CF_TRUE;
}

/* The low `width` bytes of `u`, the lowest first, where there is room for them. */
static void fw_set(fw_out* w, size_t at, cf_u64 u, unsigned width) {
    cf_u64   x = u;
    unsigned i;

    for (i = 0u; i < width; ++i) {
        w->d.buf[at + i] = (unsigned char)(x & 0xFFu);
        x >>= 8;
    }
}

static cf_bool fw_wait_add(fw_out* w, const fw_wait* one) {
    fw_wait* const to =
        (fw_wait*)cfi_schema_room(&w->d.b, w->waits, w->nwaits, &w->cwaits, sizeof *to);

    if (to == NULL) {
        return CF_FALSE;
    }
    w->waits      = to;
    to[w->nwaits] = *one;
    ++w->nwaits;
    return CF_TRUE;
}

/* ---- the schema ------------------------------------------------------------------ */

static cf_bool fw_is_struct(const fw_out* w, const fb_type* type) {
    return ((type->base == FB_OBJECT) &&
            (w->s.defs[type->index - 1u].is_struct != CF_FALSE))
               ? CF_TRUE
               : CF_FALSE;
}

/* What the place of a value divides by. */
static cf_bool fw_align(fw_out* w, const fb_type* type, size_t* align) {
    fb_type one = *type;

    if (one.base == FB_ARRAY) {
        one.base = one.elem;
    }
    if (fw_is_struct(w, &one)) {
        const fb_def* const d = &w->s.defs[one.index - 1u];

        *align = (size_t)d->align;
        return ((d->align != 0u) && (d->align <= FW_ALIGN_MAX) &&
                ((d->align & (d->align - 1u)) == 0u))
                   ? CF_TRUE
                   : cfi_flatbuffers_senseless(&w->s, "a struct without its alignment,",
                                               &d->name);
    }
    *align = (size_t)cfi_flatbuffers_each(&w->s, one.base, &one);
    return CF_TRUE;
}

/* The names of the object, once; its fields are in their order then. */
static cf_bool fw_fields(fw_out* w, unsigned index) {
    fb_def* const d = &w->s.defs[index - 1u];
    unsigned      i;

    if (!cfi_flatbuffers_ready(&w->s, d)) {
        return CF_FALSE;
    }
    if (w->listed[index - 1u] == 0u) {
        w->listed[index - 1u] = 1u;
        for (i = 0u; i < d->n; ++i) {
            cfi_te_named(&w->d, index - 1u, i, d->fields[i].name.p,
                         d->fields[i].name.n);
        }
    }
    return CF_TRUE;
}

/* The number of the enum's value of that name; `*found` when it has one. */
static cf_bool fw_symbol(fw_out* w, unsigned index, const cf_text* name, cf_bool* found,
                         cf_u64* bits) {
    const unsigned of = (unsigned)w->s.c.objects + (index - 1u);
    fb_str         s;
    unsigned       i;

    *found = CF_FALSE;
    if (w->listed[of] == 0u) {
        const unsigned n = cfi_flatbuffers_symbols(&w->s, index);

        w->listed[of] = 1u;
        for (i = 0u; i < n; ++i) {
            if (!cfi_flatbuffers_symbol(&w->s, index, i, &s, bits)) {
                return CF_FALSE;
            }
            cfi_te_named(&w->d, of, i, s.p, s.n);
        }
    }
    i = cfi_te_find(&w->d, of, name->p, name->n);
    if (i != CFI_TREE_NONE) {
        *found = cfi_flatbuffers_symbol(&w->s, index, i, &s, bits);
    }
    return CF_TRUE;
}

/* ---- a value of a few bytes ------------------------------------------------------ */

static const char* fw_real(fb_base base, const cf_value* v, cf_u64* u) {
#if CF_WITH_REAL
    double            d   = 0.0;
    const char* const bad = cfi_te_real(v, &d);

    if (bad != NULL) {
        return bad;
    }
    if (base == FB_FLOAT) {
        float  f;
        cf_u32 bits = 0u;

        if (((d > (double)FLT_MAX) && (d <= DBL_MAX)) ||
            ((d < -(double)FLT_MAX) && (d >= -DBL_MAX))) {
            return "a number past what a float holds";
        }
        f = (float)d;
        (void)memcpy(&bits, &f, sizeof bits);
        *u = (cf_u64)bits;
    } else {
        *u = cf_f64_bits(d);
    }
    return NULL;
#else
    (void)base;
    (void)v;
    *u = 0u;
    return "this build has no floating point support";
#endif
}

/* A whole number in the bits of its type. */
static const char* fw_integer(fb_base base, unsigned width, cf_i64 i, cf_u64* u) {
    const cf_bool  minus = ((base == FB_BYTE) || (base == FB_SHORT) ||
                            (base == FB_INT) || (base == FB_LONG))
                               ? CF_TRUE
                               : CF_FALSE;
    const unsigned bits  = (width * 8u) - ((minus != CF_FALSE) ? 1u : 0u);

    (void)memcpy(u, &i, sizeof *u);
    if ((i < 0) && (minus == CF_FALSE)) {
        return "a number below 0, and its type has none";
    }
    if (bits < 63u) {
        const cf_u64 size = (i < 0) ? ~*u : *u; /* -1 as 0: the bits beside the sign */

        if ((size >> bits) != 0u) {
            return "a number past the bits of its type";
        }
    }
    return NULL;
}

/* A number, a boolean or an enum's value, as its bits. */
static cf_bool fw_bits(fw_out* w, const fb_type* type, const cf_dom_node* node,
                       cf_u64* u) {
    const unsigned width = (unsigned)cfi_flatbuffers_each(&w->s, type->base, type);
    const char*    bad   = NULL;
    cf_bool        found = CF_FALSE;
    cf_value       v;

    *u = 0u;
    if (!cf_dom_value(node, &v)) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                           "a table or a list, and its type is a single value");
    }
    if ((type->base == FB_FLOAT) || (type->base == FB_DOUBLE)) {
#if CF_WITH_REAL
        cfi_te_typed(node, CF_TYPE_REAL, &v);
#endif
        bad = fw_real(type->base, &v, u);
    } else if (type->base == FB_BOOL) {
        cfi_te_typed(node, CF_TYPE_BOOL, &v);
        if (v.type == CF_TYPE_BOOL) {
            *u = (v.u.b != CF_FALSE) ? 1u : 0u;
        } else {
            bad = "its type is a boolean";
        }
    } else {
        if ((v.type == CF_TYPE_TEXT) && (type->index != 0u) &&
            !fw_symbol(w, type->index, &v.u.t, &found, u)) {
            return CF_FALSE;
        }
        if (found == CF_FALSE) {
            cfi_te_typed(node, CF_TYPE_INT, &v);
            if (v.type == CF_TYPE_INT) {
                bad = fw_integer(type->base, width, v.u.i, u);
            } else {
                bad = ((v.type == CF_TYPE_TEXT) && (type->index != 0u))
                          ? "no value of its enum has that name"
                          : "its type is a whole number";
            }
        }
    }
    return (bad == NULL) ? CF_TRUE : cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE, bad);
}

/* ---- a value in its place -------------------------------------------------------- */

/* The type of the union `index` that `kind` says. */
static cf_bool fw_union(fw_out* w, unsigned index, const cf_dom_node* kind,
                        const cf_dom_node* node, fb_type* type) {
    fb_type of;
    fb_str  name;
    cf_u64  bits = 0u;

    (void)memset(&of, 0, sizeof of);
    of.base  = FB_UTYPE;
    of.index = index;
    if (!fw_bits(w, &of, kind, &bits)) {
        return CF_FALSE;
    }
    if ((bits == 0u) || !cfi_flatbuffers_named(&w->s, index, bits, &name, type) ||
        ((type->base != FB_OBJECT) && (type->base != FB_STRING))) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                           "a union's value, and its type says none");
    }
    return CF_TRUE;
}

/* The value `node` at `at`, whose bytes are there: itself, or to wait for its turn.
   `kind` is a union's type, or the list of them. */
static cf_bool fw_value(fw_out* w, size_t at, const fb_type* type,
                        const cf_dom_node* node, const cf_dom_node* kind) {
    cf_u64  u = 0u;
    fw_wait one;

    one.node  = node;
    one.kinds = kind;
    one.at    = at;
    one.type  = *type;
    one.here  = CF_FALSE;
    switch ((int)type->base) {
    case FB_STRING:
    case FB_VECTOR:
        break;
    case FB_ARRAY:
        one.here = CF_TRUE;
        break;
    case FB_OBJECT:
        one.here = fw_is_struct(w, type);
        break;
    case FB_UNION:
        if (kind == NULL) {
            return cfi_te_fail(
                &w->d, node, CF_REASON_STRUCTURE,
                "a union's value without its type, which is the field of "
                "its name and _type");
        }
        if (!fw_union(w, type->index, kind, node, &one.type)) {
            return CF_FALSE;
        }
        break;
    default:
        if (!fw_bits(w, type, node, &u)) {
            return CF_FALSE;
        }
        fw_set(w, at, u, (unsigned)cfi_flatbuffers_each(&w->s, type->base, type));
        return CF_TRUE;
    }
    return fw_wait_add(w, &one);
}

/* ---- what holds others ----------------------------------------------------------- */

/* The members of `node`, which is the object: notes, from 0. */
static cf_bool fw_members(fw_out* w, const cf_dom_node* node, unsigned index) {
    const fb_def* const d = &w->s.defs[index - 1u];

    w->d.nnotes = 0u;
    if (cf_dom_kind(node) != CF_DOM_TABLE) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE,
                           (d->is_struct != CF_FALSE)
                               ? "its type is a struct, a table here"
                               : "its type is a table");
    }
    return (fw_fields(w, index) && cfi_te_members(&w->d, node, index - 1u)) ? CF_TRUE
                                                                            : CF_FALSE;
}

/* A struct at `at`. It has all of its fields, whose bytes are there in any case. */
static cf_bool fw_struct(fw_out* w, const fw_wait* one, size_t at) {
    const fb_def* const d = &w->s.defs[one->type.index - 1u];
    unsigned            i;

    if (!fw_members(w, one->node, one->type.index)) {
        return CF_FALSE;
    }
    for (i = 0u; i < d->n; ++i) {
        const fb_field* const f = &d->fields[i];

        if ((i >= w->d.nnotes) || (w->d.notes[i].field != i)) {
            return cfi_te_lacks(&w->d, one->node, f->name.p, f->name.n);
        }
        if (!fw_value(w, at + f->at, &f->type, w->d.notes[i].node, NULL)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* Whether every field that has to be there is, and is one that is written. */
static cf_bool fw_whole(fw_out* w, const cf_dom_node* node, const fb_def* d) {
    unsigned at = 0u;
    unsigned i;

    for (i = 0u; i < w->d.nnotes; ++i) {
        const fb_field* const f = &d->fields[w->d.notes[i].field];

        if ((f->wide != CF_FALSE) || (f->type.base == FB_VECTOR64)) {
            return cfi_te_fail(&w->d, w->d.notes[i].node, CF_REASON_UNSUPPORTED,
                               "a value past an offset of 64 bits, which is not "
                               "written");
        }
    }
    for (i = 0u; i < d->most; ++i) {
        if ((at < w->d.nnotes) && (w->d.notes[at].field == i)) {
            ++at;
        } else if (d->fields[i].required != CF_FALSE) {
            return cfi_te_lacks(&w->d, node, d->fields[i].name.p, d->fields[i].name.n);
        } else {
            /* it may be left out */
        }
    }
    return CF_TRUE;
}

/* The list of the fields of a table: where each is in it, the wide ones first, so that
   little is lost between them. Its bytes are at `list`; what the table is long and what
   it divides by are in `*size` and `*align`. */
static cf_bool fw_layout(fw_out* w, const cf_dom_node* node, const fb_def* d,
                         size_t list, size_t* size, size_t* align) {
    size_t   at = 4u;
    size_t   by;
    unsigned i;

    *align = 4u;
    for (by = FW_ALIGN_MAX; by != 0u; by /= 2u) {
        for (i = 0u; i < w->d.nnotes; ++i) {
            const unsigned        id = w->d.notes[i].field;
            const fb_field* const f  = &d->fields[id];
            size_t                is = 0u;

            if (!fw_align(w, &f->type, &is)) {
                return CF_FALSE;
            }
            if (is == by) {
                const cf_u64 n = cfi_flatbuffers_each(&w->s, f->type.base, &f->type);

                at = ((at + by - 1u) / by) * by;
                if ((n > 0xFFFFu) || ((at + (size_t)n) > (size_t)0xFFFFu)) {
                    return cfi_te_fail(&w->d, node, CF_REASON_BUDGET,
                                       "a table of more than the 65,535 bytes that one "
                                       "can have");
                }
                fw_set(w, list + 4u + ((size_t)id * 2u), (cf_u64)at, 2u);
                at += (size_t)n;
                if (by > *align) {
                    *align = by;
                }
            }
        }
    }
    *size = at;
    return CF_TRUE;
}

/* The list of the fields of a table before it: the one that the object's last table
   has, where it is the same. */
static cf_bool fw_list(fw_out* w, const cf_dom_node* node, unsigned index, size_t* list,
                       size_t* size, size_t* align) {
    const fb_def* const d    = &w->s.defs[index - 1u];
    const size_t        was  = w->d.n;
    const size_t        last = w->lists[index - 1u];
    const size_t        n =
        (w->d.nnotes == 0u)
            ? 4u
            : (4u + (((size_t)w->d.notes[w->d.nnotes - 1u].field + 1u) * 2u));
    size_t at = 0u;

    if (n > (size_t)0xFFFFu) {
        return cfi_te_fail(&w->d, node, CF_REASON_BUDGET,
                           "a field whose number is past those that a table can have");
    }
    if (!fw_room(w, 2u, 0u, n, &at) || !fw_layout(w, node, d, at, size, align)) {
        return CF_FALSE;
    }
    fw_set(w, at, (cf_u64)n, 2u);
    fw_set(w, at + 2u, (cf_u64)*size, 2u);
    /* The length is in its first bytes, so that a shorter one is another. */
    if ((last != 0u) && ((last + n) <= at) &&
        (memcmp(&w->d.buf[last], &w->d.buf[at], n) == 0)) {
        w->d.n = was;
        at     = last;
    }
    w->lists[index - 1u] = at;
    *list                = at;
    return CF_TRUE;
}

static cf_bool fw_table(fw_out* w, const cf_dom_node* node, unsigned index,
                        size_t* to) {
    const fb_def* const d     = &w->s.defs[index - 1u];
    size_t              list  = 0u;
    size_t              size  = 0u;
    size_t              align = 4u;
    size_t              at    = 0u;
    unsigned            i;

    if (!fw_members(w, node, index) || !fw_whole(w, node, d) ||
        !fw_list(w, node, index, &list, &size, &align) ||
        !fw_room(w, align, 0u, size, &at)) {
        return CF_FALSE;
    }
    fw_set(w, at, (cf_u64)(at - list), 4u);
    for (i = 0u; i < w->d.nnotes; ++i) {
        const unsigned        id   = w->d.notes[i].field;
        const fb_field* const f    = &d->fields[id];
        const size_t          slot = list + 4u + ((size_t)id * 2u);
        const size_t by = (size_t)w->d.buf[slot] | ((size_t)w->d.buf[slot + 1u] << 8);
        const cf_dom_node* kind = NULL;

        /* The field before a union is its type. */
        if ((i != 0u) && (w->d.notes[i - 1u].field == (id - 1u)) &&
            ((d->fields[id - 1u].type.base == FB_UTYPE) ||
             (d->fields[id - 1u].type.elem == FB_UTYPE))) {
            kind = w->d.notes[i - 1u].node;
        }
        if (!fw_value(w, at + by, &f->type, w->d.notes[i].node, kind)) {
            return CF_FALSE;
        }
    }
    *to = at;
    return CF_TRUE;
}

/* The elements of a vector or an array, from `at` on. */
static cf_bool fw_elements(fw_out* w, const fw_wait* one, size_t at) {
    const size_t each = (size_t)cfi_flatbuffers_each(&w->s, one->type.elem, &one->type);
    const cf_dom_node* in   = cf_dom_first(one->node);
    const cf_dom_node* kind = ((one->type.elem == FB_UNION) && (one->kinds != NULL))
                                  ? cf_dom_first(one->kinds)
                                  : NULL;
    fb_type            type = one->type;
    size_t             to   = at;

    type.base = one->type.elem;
    type.elem = FB_NONE;
    while (in != NULL) {
        if (!fw_value(w, to, &type, in, kind)) {
            return CF_FALSE;
        }
        to += each;
        in   = cf_dom_next(in);
        kind = (kind != NULL) ? cf_dom_next(kind) : NULL;
    }
    return CF_TRUE;
}

static size_t fw_count(const cf_dom_node* node) {
    const cf_dom_node* in = cf_dom_first(node);
    size_t             n  = 0u;

    while (in != NULL) {
        ++n;
        in = cf_dom_next(in);
    }
    return n;
}

static cf_bool fw_vector(fw_out* w, const fw_wait* one, size_t* to) {
    const size_t each = (size_t)cfi_flatbuffers_each(&w->s, one->type.elem, &one->type);
    fb_type      elem = one->type;
    size_t       n;
    size_t       align = 1u;
    size_t       at    = 0u;

    if (cf_dom_kind(one->node) != CF_DOM_ARRAY) {
        return cfi_te_fail(&w->d, one->node, CF_REASON_STRUCTURE, "its type is a list");
    }
    n = fw_count(one->node);
    if ((one->type.elem == FB_UNION) &&
        ((one->kinds == NULL) || (fw_count(one->kinds) != n))) {
        return cfi_te_fail(&w->d, one->node, CF_REASON_STRUCTURE,
                           "a list of unions without a type for each, in the list of "
                           "its name and _type");
    }
    elem.base = one->type.elem;
    elem.elem = FB_NONE;
    if (!fw_align(w, &elem, &align)) {
        return CF_FALSE;
    }
    if (n > ((size_t)0x7FFFFFFFu / each)) {
        n = (size_t)0x7FFFFFFFu / each; /* which fw_room refuses */
    }
    /* The elements divide, and the four bytes of how many they are stand before them.
     */
    if (!fw_room(w, (align < 4u) ? 4u : align, 4u, n * each, &at)) {
        return CF_FALSE;
    }
    fw_set(w, at, (cf_u64)n, 4u);
    *to = at;
    return fw_elements(w, one, at + 4u);
}

static cf_bool fw_string(fw_out* w, const cf_dom_node* node, size_t* to) {
    cf_value v;

    if (!cf_dom_value(node, &v) || (v.type != CF_TYPE_TEXT)) {
        return cfi_te_fail(&w->d, node, CF_REASON_STRUCTURE, "its type is a text");
    }
    if (!fw_room(w, 4u, 4u, v.u.t.n + 1u, to)) {
        return CF_FALSE;
    }
    fw_set(w, *to, (cf_u64)v.u.t.n, 4u);
    if (v.u.t.n != 0u) {
        (void)memcpy(&w->d.buf[*to + 4u], v.u.t.p, v.u.t.n);
    }
    return CF_TRUE;
}

/* What an offset leads to, and the offset. */
static cf_bool fw_there(fw_out* w, const fw_wait* one) {
    size_t  to    = 0u;
    size_t  align = 1u;
    cf_bool ok;

    if (one->type.base == FB_STRING) {
        ok = fw_string(w, one->node, &to);
    } else if (one->type.base == FB_VECTOR) {
        ok = fw_vector(w, one, &to);
    } else if (fw_is_struct(w, &one->type)) { /* a union's */
        ok = (fw_align(w, &one->type, &align) &&
              fw_room(w, align, 0u, (size_t)w->s.defs[one->type.index - 1u].bytes,
                      &to) &&
              fw_struct(w, one, to))
                 ? CF_TRUE
                 : CF_FALSE;
    } else {
        ok = fw_table(w, one->node, one->type.index, &to);
    }
    if (ok != CF_FALSE) {
        fw_set(w, one->at, (cf_u64)(to - one->at), 4u);
    }
    return ok;
}

/* What was waiting. */
static cf_bool fw_next(fw_out* w, const fw_wait* one) {
    if (one->here == CF_FALSE) {
        return fw_there(w, one);
    }
    if (one->type.base == FB_OBJECT) {
        return fw_struct(w, one, one->at);
    }
    if ((cf_dom_kind(one->node) != CF_DOM_ARRAY) ||
        (fw_count(one->node) != (size_t)one->type.fixed)) {
        return cfi_te_fail(
            &w->d, one->node, CF_REASON_STRUCTURE,
            "its type is a list of a fixed length, and this has another");
    }
    return fw_elements(w, one, one->at);
}

/* ---- the buffer ------------------------------------------------------------------ */

/* Room for what the writer keeps of the schema. */
static cf_bool fw_ready(fw_out* w) {
    const unsigned objects = (unsigned)w->s.c.objects;
    const unsigned enums   = (unsigned)w->s.c.enums;
    unsigned       n       = 0u;
    unsigned       i;

    /* A whole schema has no more of them than it has bytes. */
    for (i = 0u; i < objects; ++i) {
        n += w->s.defs[i].n;
    }
    for (i = 1u; i <= enums; ++i) {
        n += cfi_flatbuffers_symbols(&w->s, i);
    }
    w->listed =
        (unsigned*)cfi_schema_again(&w->d.b, objects + enums, sizeof *w->listed);
    w->lists = (w->listed != NULL)
                   ? (size_t*)cfi_schema_again(&w->d.b, objects, sizeof *w->lists)
                   : NULL;
    if (w->lists == NULL) {
        return CF_FALSE;
    }
    (void)memset(w->listed, 0, ((size_t)objects + enums) * sizeof *w->listed);
    (void)memset(w->lists, 0, (size_t)objects * sizeof *w->lists);
    return cfi_te_names(&w->d, n);
}

/* The offset to the root, and the schema's four letters. */
static cf_bool fw_head(fw_out* w, const cf_dom_node* root, unsigned which) {
    fb_str  id;
    size_t  at = 0u;
    fw_wait one;

    if (!fw_room(w, 4u, 0u, 4u, &at)) {
        return CF_FALSE;
    }
    if (cfi_flatbuffers_mark(&w->s, &id) != CF_FALSE) {
        if (!fw_room(w, 4u, 0u, 4u, &at)) {
            return CF_FALSE;
        }
        (void)memcpy(&w->d.buf[at], id.p, 4u);
    }
    (void)memset(&one, 0, sizeof one);
    one.node       = root;
    one.type.base  = FB_OBJECT;
    one.type.index = which;
    return fw_wait_add(w, &one);
}

cf_bool cfi_flatbuffers_encode(const cf_codec* self, const cf_dom* tree,
                               size_t max_depth, cf_sink* out, cf_error* err) {
    unsigned top = 0u;
    unsigned i;
    cfi_te   d;
    fw_out*  w;
    cf_bool  ok = CF_FALSE;

    (void)max_depth; /* cf_dom_write_within holds the tree to it */
    if (!cfi_te_open(&d, self, "FlatBuffers", err)) {
        return CF_FALSE;
    }
    w = (fw_out*)cf_arena_calloc(d.ar, sizeof *w); /* too large for a small stack */
    if (w == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, self->name,
                           "no memory for the '%s' message", self->name);
    } else {
        w->d        = d;
        w->d.b.out  = &w->d.lend;
        w->s.b      = w->d.b;
        w->s.schema = (const cf_codec_schema*)self->data;
        ok          = (cfi_flatbuffers_load(&w->s, &top) && fw_ready(w) &&
                       fw_head(w, cf_dom_root(tree), top))
                          ? CF_TRUE
                          : CF_FALSE;
        for (i = 0u; (ok != CF_FALSE) && (i < w->nwaits); ++i) {
            const fw_wait one = w->waits[i]; /* the queue may move */

            ok = fw_next(w, &one);
        }
        if (ok != CF_FALSE) {
            cf_sink_write(out, (const char*)w->d.buf, w->d.n);
        }
    }
    cf_arena_free(d.ar);
    return ok;
}

#endif /* CF_WITH_FLATBUFFERS && CF_WITH_EMIT && CF_WITH_DOM */
