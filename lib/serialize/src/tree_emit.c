/*
 * tree_emit.c - what the writers that go over a whole document by a schema share
 * (D-339). C89.
 */

#include "dom_internal.h"
#include "tree_emit_internal.h"

#include "binscan_internal.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "number_internal.h"
#include "schema_internal.h"

#include <float.h>
#include <stddef.h>
#include <string.h>

#if CFI_WITH_TREE_EMIT

static void* dt_lend(void* ctx, size_t n) {
    return cf_arena_alloc((cf_arena*)ctx, n);
}

cf_bool cfi_te_open(cfi_te* t, const cf_codec* self, const char* format,
                    cf_error* err) {
    cf_blob none;

    (void)memset(t, 0, sizeof *t);
    (void)memset(&none, 0, sizeof none);
    none.name = self->name;
    t->ar     = cf_arena_new(NULL, 0u);
    if (t->ar == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, self->name,
                            "no memory for the '%s' message", self->name);
    }
    t->lend.size         = sizeof t->lend;
    t->lend.ctx          = t->ar;
    t->lend.reserve_work = dt_lend;
    cfi_bin_blob(&t->b, &none, &t->lend, format, format, err);
    return CF_TRUE;
}

cf_bool cfi_te_fail(const cfi_te* t, const cf_dom_node* node, int reason,
                    const char* what) {
    char path[CF_KEY_MAX];

    cfi_dom_path(node, path, sizeof path);
    (void)cf_error_set(t->b.err, CF_E_SOURCE, path, t->b.name, "%s: '%s': %s",
                       t->b.name, path, what);
    cf_error_place(t->b.err, reason, 0, 0);
    return CF_FALSE;
}

cf_bool cfi_te_lacks(const cfi_te* t, const cf_dom_node* node, const char* p,
                     size_t n) {
    char path[CF_KEY_MAX];

    cfi_dom_path(node, path, sizeof path);
    (void)cf_error_set(t->b.err, CF_E_SOURCE, path, t->b.name,
                       "%s: '%s': it has to have '%S'", t->b.name, path, p, n);
    cf_error_place(t->b.err, CF_REASON_STRUCTURE, 0, 0);
    return CF_FALSE;
}

/* ---- the names ------------------------------------------------------------------- */

cf_bool cfi_te_names(cfi_te* t, unsigned n) {
    unsigned size = 16u;

    while ((size / 2u) <= n) { /* which cfi_schema_room holds to a quarter of them */
        size *= 2u;
    }
    t->names = (cfi_te_name*)cfi_schema_again(&t->b, n, sizeof *t->names);
    t->slots = (t->names != NULL)
                   ? (unsigned*)cfi_schema_again(&t->b, size, sizeof *t->slots)
                   : NULL;
    if (t->slots == NULL) {
        return CF_FALSE;
    }
    (void)memset(t->slots, 0, (size_t)size * sizeof *t->slots);
    t->mask = size - 1u;
    return CF_TRUE;
}

static unsigned dt_slot(const cfi_te* t, unsigned of, const char* p, size_t n) {
    return (unsigned)cfi_schema_hash(CFI_SCHEMA_HASH ^ (cf_u32)of, p, n) & t->mask;
}

CF_INLINE cf_bool dt_is(const cfi_te_name* x, unsigned of, const char* p, size_t n) {
    return ((x->of == of) && (x->n == n) && ((n == 0u) || (memcmp(x->p, p, n) == 0)))
               ? CF_TRUE
               : CF_FALSE;
}

void cfi_te_named(cfi_te* t, unsigned of, unsigned is, const char* p, size_t n) {
    cfi_te_name* const to = &t->names[t->nnames];
    unsigned           at = dt_slot(t, of, p, n);

    to->p  = p;
    to->n  = n;
    to->of = of;
    to->is = is;
    ++t->nnames;
    while (t->slots[at] != 0u) {
        at = (at + 1u) & t->mask;
    }
    t->slots[at] = t->nnames;
}

/* The place of the name among the names. */
static unsigned dt_find(const cfi_te* t, unsigned of, const char* p, size_t n) {
    unsigned at = dt_slot(t, of, p, n);

    while (t->slots[at] != 0u) {
        if (dt_is(&t->names[t->slots[at] - 1u], of, p, n)) {
            return t->slots[at] - 1u;
        }
        at = (at + 1u) & t->mask;
    }
    return CFI_TREE_NONE;
}

unsigned cfi_te_find(const cfi_te* t, unsigned of, const char* p, size_t n) {
    const unsigned at = dt_find(t, of, p, n);

    return (at == CFI_TREE_NONE) ? at : t->names[at].is;
}

/* ---- a table's members ----------------------------------------------------------- */

cf_bool cfi_te_note_add(cfi_te* t, const cf_dom_node* node, unsigned field) {
    cfi_te_note* to = t->notes;

    if (t->nnotes >= t->cnotes) {
        to = (cfi_te_note*)cfi_schema_room(&t->b, t->notes, t->nnotes, &t->cnotes,
                                           sizeof *to);
        if (to == NULL) {
            return CF_FALSE;
        }
        t->notes = to;
    }
    to[t->nnotes].node  = node;
    to[t->nnotes].field = field;
    ++t->nnotes;
    return CF_TRUE;
}

/* The notes from `base` in the order of their fields. */
static cf_bool dt_sort(cfi_te* t, unsigned base) {
    const unsigned          n = t->nnotes - base;
    cfi_schema_order* const of =
        (cfi_schema_order*)cfi_schema_again(&t->b, n, 2u * sizeof *of);
    cfi_te_note* const was =
        (of != NULL) ? (cfi_te_note*)cfi_schema_again(&t->b, n, sizeof *was) : NULL;
    const cfi_schema_order* by;
    unsigned                i;

    if (was == NULL) {
        return CF_FALSE;
    }
    (void)memcpy(was, &t->notes[base], (size_t)n * sizeof *was);
    for (i = 0u; i < n; ++i) {
        of[i].number = (cf_i64)was[i].field;
        of[i].at     = i;
    }
    by = cfi_schema_merge(of, n);
    for (i = 0u; i < n; ++i) {
        t->notes[base + i] = was[by[i].at];
    }
    return CF_TRUE;
}

cf_bool cfi_te_members(cfi_te* t, const cf_dom_node* node, unsigned of) {
    const unsigned     base   = t->nnotes;
    const cf_dom_node* in     = cf_dom_first(node);
    cf_bool            sorted = CF_TRUE;
    unsigned           at     = CFI_TREE_NONE;
    unsigned           i;

    while (in != NULL) {
        const char* const p = in->name;
        const size_t      n = in->nlen;

        /* Mostly a field comes after the one before it. */
        if ((at != CFI_TREE_NONE) && ((at + 1u) < t->nnames) &&
            dt_is(&t->names[at + 1u], of, p, n)) {
            ++at;
        } else {
            at = dt_find(t, of, p, n);
        }
        if (at == CFI_TREE_NONE) {
            return cfi_te_fail(t, in, CF_REASON_STRUCTURE,
                               "the schema has no field of that name here");
        }
        if (!dom_is(in, CF_DOM_SCALAR) || (in->u.value.type != CF_TYPE_NULL) ||
            (t->nulls != CF_FALSE)) {
            const unsigned field = t->names[at].is;

            if ((t->nnotes != base) && (field < t->notes[t->nnotes - 1u].field)) {
                sorted = CF_FALSE;
            }
            if (!cfi_te_note_add(t, in, field)) {
                return CF_FALSE;
            }
        }
        in = in->next;
    }
    if ((sorted == CF_FALSE) && !dt_sort(t, base)) {
        return CF_FALSE;
    }
    for (i = base + 1u; i < t->nnotes; ++i) {
        if (t->notes[i - 1u].field == t->notes[i].field) {
            return cfi_te_fail(t, t->notes[i].node, CF_REASON_DUPLICATE_KEY,
                               "it is given twice");
        }
    }
    return CF_TRUE;
}

#define DT_FEW 8u /* as many are held against each other */

static cf_bool dt_same(const cf_dom_node* a, const cf_dom_node* b) {
    return ((a->nlen == b->nlen) &&
            ((a->nlen == 0u) || (memcmp(a->name, b->name, a->nlen) == 0)))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool dt_twice(const cfi_te* t, const cf_dom_node* node) {
    return cfi_te_fail(t, node, CF_REASON_DUPLICATE_KEY, "it is given twice");
}

/* Of a few: each against those before it. */
static cf_bool dt_apart_few(const cfi_te* t, const cf_dom_node* node) {
    const cf_dom_node* in;
    const cf_dom_node* was;

    for (in = dom_first(node); in != NULL; in = in->next) {
        for (was = dom_first(node); was != in; was = was->next) {
            if (dt_same(was, in)) {
                return dt_twice(t, in);
            }
        }
    }
    return CF_TRUE;
}

static cf_bool dt_apart_many(cfi_te* t, const cf_dom_node* node, unsigned n) {
    const size_t            seed = cf_text_seed(t->ar);
    cfi_schema_order* const of =
        (cfi_schema_order*)cfi_schema_again(&t->b, n, 2u * sizeof *of);
    const cf_dom_node** const at =
        (of != NULL) ? (const cf_dom_node**)cfi_schema_again(&t->b, n, sizeof *at)
                     : NULL;
    const cfi_schema_order* by;
    const cf_dom_node*      in = dom_first(node);
    unsigned                i;
    unsigned                k;

    if (at == NULL) {
        return CF_FALSE;
    }
    for (i = 0u; (i < n) && (in != NULL); ++i) {
        at[i]        = in;
        of[i].number = (cf_i64)(cf_text_hash(seed, in->name, in->nlen) & 0x7FFFFFFFu);
        of[i].at     = i;
        in           = in->next;
    }
    by = cfi_schema_merge(of, n);
    for (i = 1u; i < n; ++i) {
        for (k = i; (k != 0u) && (by[k - 1u].number == by[i].number); --k) {
            if (dt_same(at[by[k - 1u].at], at[by[i].at])) {
                return dt_twice(t, at[by[i].at]);
            }
        }
    }
    return CF_TRUE;
}

cf_bool cfi_te_apart(cfi_te* t, const cf_dom_node* node) {
    const cf_dom_node* in = dom_first(node);
    unsigned           n  = 0u;

    while (in != NULL) {
        ++n;
        in = in->next;
    }
    return (n <= DT_FEW) ? dt_apart_few(t, node) : dt_apart_many(t, node, n);
}

/* ---- a value --------------------------------------------------------------------- */

void cfi_te_typed(const cf_dom_node* node, cf_type as, cf_value* v) {
    if ((v->type == CF_TYPE_TEXT) && cfi_dom_textual(node)) {
        const cf_text t = v->u.t;

        if (!cf_value_from_text(as, t.p, t.n, v)) {
            cf_value_text(v, t.p, t.n);
        }
    }
}

cf_bool cfi_te_whole(const char* p, size_t n, cf_i64* i) {
    char same[32];

    return (cf_text_to_i64(p, n, i, NULL) &&
            (cf_fmt(same, sizeof same, "%I", *i) == n) && (memcmp(same, p, n) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

#if CF_WITH_REAL
const char* cfi_te_real(const cf_value* v, double* d) {
    static const char* const endless[] = {"inf", "-inf", "nan"};
    const cf_i64             most      = (cf_i64)1 << 53;

    if (v->type == CF_TYPE_REAL) {
        *d = v->u.r;
        return NULL;
    }
    if (v->type == CF_TYPE_INT) {
        *d = (double)v->u.i;
        return ((v->u.i <= most) && (v->u.i >= -most))
                   ? NULL
                   : "a whole number that no double holds";
    }
    if (v->type == CF_TYPE_TEXT) {
        unsigned i;

        for (i = 0u; i < 3u; ++i) {
            if ((v->u.t.n == strlen(endless[i])) &&
                (memcmp(v->u.t.p, endless[i], v->u.t.n) == 0)) {
                *d = cfi_f64_nonfinite(i == 2u, i == 1u);
                return NULL;
            }
        }
    }
    return "its type is a number with a point";
}
#endif

const char* cfi_te_point(cf_bool single, const cf_value* v, cf_u64* u) {
#if CF_WITH_REAL
    double            d   = 0.0;
    const char* const bad = cfi_te_real(v, &d);

    *u = 0u;
    if (bad != NULL) {
        return bad;
    }
    if (single != CF_FALSE) {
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
    (void)single;
    (void)v;
    *u = 0u;
    return "this build has no floating point support";
#endif
}

const char* cfi_te_integer(unsigned width, cf_bool minus, cf_i64 i, cf_u64* u) {
    const unsigned bits = width - ((minus != CF_FALSE) ? 1u : 0u);

    (void)memcpy(u, &i, sizeof *u);
    if ((i < 0) && (minus == CF_FALSE)) {
        return "a number below 0, and its type has no sign";
    }
    if (bits < 63u) {
        const cf_u64 size = (i < 0) ? ~*u : *u; /* -1 as 0: the bits beside the sign */

        if ((size >> bits) != 0u) {
            return "a number past the bits of its type";
        }
    }
    return NULL;
}

/* ---- the bytes ------------------------------------------------------------------- */

static CF_NOINLINE cf_bool dt_grow(cfi_te* t, size_t n) {
    const size_t   more = (t->cap * 2u) + n + 256u;
    unsigned char* p    = NULL;

    if ((t->cap <= (((size_t)-1) / 8u)) && (n <= (((size_t)-1) / 8u))) {
        p = (unsigned char*)cf_arena_alloc(t->ar, more);
    }
    if (p == NULL) {
        return cf_error_set(t->b.err, CF_E_MEMORY, NULL, t->b.name,
                            "no memory for the '%s' message", t->b.name);
    }
    if (t->n != 0u) {
        (void)memcpy(p, t->buf, t->n);
    }
    t->buf = p;
    t->cap = more;
    return CF_TRUE;
}

unsigned char* cfi_te_room(cfi_te* t, size_t n) {
    unsigned char* to;

    if (((t->cap - t->n) < n) && !dt_grow(t, n)) {
        return NULL;
    }
    to = &t->buf[t->n];
    t->n += n;
    return to;
}

#endif /* CFI_WITH_TREE_EMIT */
