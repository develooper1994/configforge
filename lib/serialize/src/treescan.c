/*
 * treescan.c - a text document under a cursor, and a document as a tree: what the
 * readers of property lists, HCL, HOCON and KDL share (treescan_internal.h). C89.
 *
 * The tree is an array of nodes in the sink's work storage that name each other by
 * number, so it may move as it grows. A table's children are found through one hash
 * for the document, seeded as every reader's is. It is given to the sink without
 * recursion.
 */

#include "treescan_internal.h"
#include "doc_sink_internal.h"
#include "number_internal.h"
#include "window_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CFI_WITH_CURSOR

void cfi_cur_open(cfi_cur* c, const cf_blob* in, const cf_doc_sink* out,
                  const char* unnamed, cf_error* err) {
    c->base = (in->p != NULL) ? in->p : "";
    c->end  = &c->base[in->n];
    c->p    = c->base;
    if (cfi_cur_sees(c, "\xEF\xBB\xBF")) {
        c->p = &c->p[3];
    }
    cf_text_track_init(&c->tr, c->p);
    c->file    = (in->name != NULL) ? in->name : unnamed;
    c->out     = out;
    c->err     = err;
    c->numbers = cfi_sink_numbers(out);
}

void cfi_cur_here(const cfi_cur* c, cfi_spot* w) {
    w->at   = c->p;
    w->line = c->tr.line;
    w->col  = cf_text_track_col(&c->tr, c->p);
}

cf_bool cfi_cur_fail_at(cfi_cur* c, const cfi_spot* w, int reason, const char* what) {
    return cf_text_fail_at(c->err, CF_E_SOURCE, c->file, w->line, w->col,
                           (size_t)(w->at - c->base), reason, "%s", what);
}

cf_bool cfi_cur_fail(cfi_cur* c, int reason, const char* what) {
    cfi_spot w;

    cfi_cur_here(c, &w);
    return cfi_cur_fail_at(c, &w, reason, what);
}

cf_bool cfi_cur_fail_text(cfi_cur* c, const cfi_spot* w, int reason, const char* what,
                          const char* text, size_t n) {
    return cf_text_fail_at(c->err, CF_E_SOURCE, c->file, w->line, w->col,
                           (size_t)(w->at - c->base), reason, "%s '%S'", what, text, n);
}

cf_bool cfi_cur_deep(cfi_cur* c, const cfi_spot* w) {
    return cf_text_fail_at(c->err, CF_E_SOURCE, c->file, w->line, w->col,
                           (size_t)(w->at - c->base), CF_REASON_DEPTH,
                           "nests deeper than %d levels", (int)CF_MAX_DEPTH);
}

cf_bool cfi_cur_refused(cfi_cur* c, const cfi_spot* w, const char* name, size_t nlen) {
    if (name == NULL) {
        return cfi_cur_fail_at(c, w, CF_REASON_STORAGE,
                               "the value could not be recorded");
    }
    return cf_text_fail_at(c->err, CF_E_KEY, c->file, w->line, w->col,
                           (size_t)(w->at - c->base), CF_REASON_KEY,
                           "'%S' is not a valid key", name, nlen);
}

void cfi_cur_step(cfi_cur* c) {
    const char b = *c->p;

    c->p = &c->p[1];
    if (b == '\n') {
        cf_text_track_line(&c->tr, c->p);
    }
}

void cfi_cur_steps(cfi_cur* c, size_t n) {
    const char* const stop = &c->p[n];

    while (c->p < stop) {
        const char* const nl =
            (const char*)memchr(c->p, (int)'\n', (size_t)(stop - c->p));

        if (nl == NULL) {
            c->p = stop;
        } else {
            c->p = &nl[1];
            cf_text_track_line(&c->tr, c->p);
        }
    }
}

void cfi_cur_past(cfi_cur* c, size_t n) {
    c->p = &c->p[n];
}

void cfi_cur_line(cfi_cur* c) {
    const char* const nl =
        (c->p < c->end) ? (const char*)memchr(c->p, (int)'\n', (size_t)(c->end - c->p))
                        : NULL;

    c->p = (nl != NULL) ? nl : c->end;
}

size_t cfi_cur_plain(const cfi_cur* c) {
    const size_t left = (size_t)(c->end - c->p);
    size_t       n    = cf_text_plain(c->p, left, '"');

    /* DEL is a character here. */
    while ((n < left) && (c->p[n] == '\x7F')) {
        ++n;
        n += cf_text_plain(&c->p[n], left - n, '"');
    }
    return n;
}

cf_bool cfi_cur_sees(const cfi_cur* c, const char* what) {
    size_t n;

    if ((c->p >= c->end) || (*c->p != *what)) {
        return CF_FALSE;
    }
    n = strlen(what);
    return (((size_t)(c->end - c->p) >= n) && (memcmp(c->p, what, n) == 0)) ? CF_TRUE
                                                                            : CF_FALSE;
}

cf_bool cfi_cur_put(cfi_cur* c, cfi_gather* g, size_t* have, const char* p, size_t n) {
    if (!cf_sink_grow(c->out, &g->p, &g->cap, *have, *have + n + 1u)) {
        return cf_error_set(c->err, CF_E_MEMORY, NULL, c->file,
                            "no room to decode a string");
    }
    if (n != 0u) {
        (void)memcpy(&g->p[*have], p, n);
    }
    *have += n;
    return CF_TRUE;
}

cf_bool cfi_cur_number(cfi_cur* c, const cfi_spot* w, const char* p, size_t n,
                       cf_bool real, cf_value* v) {
    const cf_bool as_text = ((c->numbers & CF_NUMBERS_TEXT) != 0u) ? CF_TRUE : CF_FALSE;
    cf_i64        i       = 0;

    if (real == CF_FALSE) {
        if (cf_text_to_i64(p, n, &i, NULL)) {
            cf_value_int(v, i);
        } else if (as_text != CF_FALSE) {
            cf_value_text(v, p, n);
        } else {
            return cfi_cur_fail_at(c, w, CF_REASON_NUMBER_RANGE,
                                   "an integer past 64 bits signed, which a "
                                   "configuration does not hold");
        }
        return CF_TRUE;
    }
#if CF_WITH_REAL
    {
        double        d     = 0.0;
        unsigned      flags = 0u;
        const cf_bool ok    = cf_text_to_f64_flags(p, n, &d, NULL, &flags);

        if (((flags & CF_F64_OVERFLOW) != 0u) && (as_text != CF_FALSE)) {
            cf_value_text(v, p, n);
            return CF_TRUE;
        }
        if (((flags & CF_F64_UNDERFLOW) != 0u) &&
            ((c->numbers & CF_NUMBERS_NO_UNDERFLOW) != 0u)) {
            return cfi_cur_fail_at(c, w, CF_REASON_NUMBER_RANGE, CFI_UNDERFLOW_TEXT);
        }
        if ((ok == CF_FALSE) && (flags != 0u)) {
            return cfi_cur_fail_at(c, w, CF_REASON_NUMBER_RANGE,
                                   "a real out of a double's range");
        }
        if (ok == CF_FALSE) {
            return cfi_cur_fail_at(c, w, CF_REASON_SYNTAX, "a real that is no number");
        }
        cf_value_real(v, d);
        return CF_TRUE;
    }
#else
    return cfi_cur_fail_at(c, w, CF_REASON_UNSUPPORTED,
                           "this build has no floating point support");
#endif
}

cf_bool cfi_cur_emit(cfi_cur* c, const cfi_spot* w, const char* name, size_t nlen,
                     const cf_value* v, cf_bool textual, const char* literal,
                     size_t n) {
    cf_loc  loc;
    cf_bool ok;

    loc.file = c->file;
    loc.line = w->line;
    loc.col  = w->col;
    if (literal != NULL) {
        ok = cf_sink_number(c->out, name, nlen, v, literal, n, &loc);
    } else {
        ok = c->out->scalar(c->out->ctx, name, nlen, v, textual, &loc);
    }
    return ok ? CF_TRUE : cfi_cur_refused(c, w, name, nlen);
}

#endif /* CFI_WITH_CURSOR */

#if CFI_WITH_TREE

cf_bool cfi_cur_escape(cfi_cur* c, const cf_text_esc_family* family, cfi_gather* g,
                       size_t* have) {
    cf_text_esc r;
    const char* what = "a backslash before what it does not escape";

    cf_text_esc_decode(family, c->p, c->end, &r);
    if (r.kind == CF_ESC_CP) {
        char         utf8[4] = {0, 0, 0, 0};
        const size_t n       = cf_text_utf8_encode(r.cp, utf8);

        cfi_cur_steps(c, r.used);
        return cfi_cur_put(c, g, have, utf8, n);
    }
    if (r.kind == CF_ESC_E_DIGITS) {
        what = "an escape without its hexadecimal digits";
    } else if ((r.kind == CF_ESC_E_HIGH) || (r.kind == CF_ESC_E_LOW)) {
        what = "an escape that is half a surrogate pair";
    } else if (r.kind == CF_ESC_E_SCALAR) {
        what = "an escape that is no character";
    } else {
        /* no escape of the language */
    }
    return cfi_cur_fail(c, CF_REASON_ESCAPE, what);
}

/* No room for the document's values. */
static cf_bool tree_full(const cfi_tree* t) {
    return cf_error_set(t->c->err, CF_E_MEMORY, NULL, t->c->file,
                        "no room to hold the document's values");
}

static size_t tree_bucket(const cfi_tree* t, cf_u32 parent, const char* name,
                          size_t nlen) {
    const cf_u64 mixed = (cf_u64)parent * 0x9E3779B1u;
    const cf_u32 from  = t->seed ^ (cf_u32)(mixed & 0xFFFFFFFFu);

    return (size_t)cf_text_hash(from, name, nlen) & (t->nbuckets - 1u);
}

static void tree_index(cfi_tree* t, cf_u32 id) {
    cfi_node*    x = &t->is[id];
    const size_t b = tree_bucket(t, x->parent, x->name, x->nlen);

    x->chain      = t->buckets[b];
    t->buckets[b] = id;
}

/* As many buckets as the nodes there is room for, a power of two, and each named node
   in them, the last first. */
static cf_bool tree_rehash(cfi_tree* t, size_t room) {
    char*  buckets = NULL;
    void*  room_at;
    size_t cap = 0u;
    size_t n   = 16u;
    size_t i;

    while (n < room) {
        n *= 2u;
    }
    if (!cf_sink_grow(t->c->out, &buckets, &cap, 0u, n * sizeof(cf_u32))) {
        return CF_FALSE;
    }
    (void)memset(buckets, 0, n * sizeof(cf_u32));
    room_at     = buckets; /* the sink lends what is aligned for any type */
    t->buckets  = (cf_u32*)room_at;
    t->nbuckets = n;
    for (i = 1u; i < t->n; ++i) {
        if ((t->is[i].name != NULL) && (t->is[i].dead == CF_FALSE)) {
            tree_index(t, (cf_u32)i);
        }
    }
    return CF_TRUE;
}

/* Room for one node more. */
static cf_bool tree_room(cfi_tree* t) {
    const size_t had   = t->cap;
    void*        room  = t->is;
    char*        bytes = (char*)room;

    if (t->n >= 0xFFFFFFFFu) {
        return CF_FALSE;
    }
    if (!cf_sink_grow(t->c->out, &bytes, &t->cap, t->n * sizeof(cfi_node),
                      (t->n + 1u) * sizeof(cfi_node))) {
        return CF_FALSE;
    }
    room  = bytes;
    t->is = (cfi_node*)room;
    return (t->cap != had) ? tree_rehash(t, t->cap / sizeof(cfi_node)) : CF_TRUE;
}

cf_bool cfi_tree_open(cfi_tree* t, cfi_cur* c, const cfi_spot* at) {
    (void)memset(t, 0, sizeof *t);
    t->c    = c;
    t->seed = (cf_u32)cf_text_seed(t);
    if (!tree_room(t)) {
        return tree_full(t);
    }
    (void)memset(&t->is[0], 0, sizeof t->is[0]);
    t->is[0].kind = (unsigned char)CFI_TABLE;
    t->is[0].at   = *at;
    t->n          = 1u;
    return CF_TRUE;
}

cf_bool cfi_tree_add(cfi_tree* t, cf_u32 parent, cfi_kind kind, const char* name,
                     size_t nlen, const cfi_spot* at, cf_u32* id) {
    cfi_node*    x;
    const cf_u32 mine = (cf_u32)t->n;

    if ((kind != CFI_SCALAR) &&
        (((unsigned)t->is[parent].depth + 1u) >= (unsigned)CF_MAX_DEPTH)) {
        return cfi_cur_deep(t->c, at);
    }
    if (!tree_room(t)) {
        return tree_full(t);
    }
    x = &t->is[mine];
    (void)memset(x, 0, sizeof *x);
    x->name   = name;
    x->nlen   = nlen;
    x->at     = *at;
    x->kind   = (unsigned char)kind;
    x->parent = parent;
    x->depth  = (unsigned char)(t->is[parent].depth + 1u);
    if (t->is[parent].last != 0u) {
        t->is[t->is[parent].last].next = mine;
    } else {
        t->is[parent].first = mine;
    }
    t->is[parent].last = mine;
    ++t->n;
    if (name != NULL) {
        tree_index(t, mine);
    }
    *id = mine;
    return CF_TRUE;
}

cf_u32 cfi_tree_find(const cfi_tree* t, cf_u32 parent, const char* name, size_t nlen) {
    cf_u32 i = t->buckets[tree_bucket(t, parent, name, nlen)];

    while (i != 0u) {
        const cfi_node* x = &t->is[i];

        if ((x->parent == parent) && (x->nlen == nlen) &&
            (memcmp(x->name, name, nlen) == 0)) {
            break;
        }
        i = x->chain;
    }
    return i;
}

/* Every one of the name of `id` but `but` goes, for two scalars may stand; and out of
   the bucket, so that names which change their kind over and over are not walked
   again. */
static void tree_drop(cfi_tree* t, cf_u32 id, cf_u32 but) {
    const cfi_node* x    = &t->is[id];
    cf_u32*         link = &t->buckets[tree_bucket(t, x->parent, x->name, x->nlen)];

    while (*link != 0u) {
        cfi_node* y = &t->is[*link];

        if ((*link != but) && (y->parent == x->parent) && (y->nlen == x->nlen) &&
            (memcmp(y->name, x->name, x->nlen) == 0)) {
            y->dead = CF_TRUE;
            *link   = y->chain;
        } else {
            link = &y->chain;
        }
    }
}

void cfi_tree_replace(cfi_tree* t, cf_u32 old, cfi_kind kind) {
    if ((kind != CFI_SCALAR) || (t->is[old].kind != (unsigned char)CFI_SCALAR)) {
        tree_drop(t, old, 0u);
    }
}

cf_bool cfi_tree_turn(cfi_tree* t, cf_u32 id, cfi_kind kind) {
    cfi_node* x = &t->is[id];

    if ((unsigned)x->depth >= (unsigned)CF_MAX_DEPTH) {
        return cfi_cur_deep(t->c, &x->at);
    }
    x->kind = (unsigned char)kind;
    if (x->name != NULL) {
        tree_drop(t, id, id);
    }
    return CF_TRUE;
}

cf_bool cfi_tree_keep(cfi_cur* c, const char* p, size_t n, const char** kept) {
    char*  copy = NULL;
    size_t cap  = 0u;

    if (!cf_sink_grow(c->out, &copy, &cap, 0u, n + 1u)) {
        return cf_error_set(c->err, CF_E_MEMORY, NULL, c->file,
                            "no room to hold the document's values");
    }
    if (n != 0u) {
        (void)memcpy(copy, p, n);
    }
    copy[n] = '\0';
    *kept   = copy;
    return CF_TRUE;
}

static cf_bool tree_begin(const cfi_tree* t, const cfi_node* x) {
    const cf_doc_sink* out = t->c->out;
    const cf_bool      ok  = (x->kind == (unsigned char)CFI_ARRAY)
                                 ? out->begin_array(out->ctx, x->name, x->nlen)
                                 : out->begin_table(out->ctx, x->name, x->nlen);

    return ok ? CF_TRUE : cfi_cur_refused(t->c, &x->at, x->name, x->nlen);
}

/* How many bytes the number at `p` has, which was read: the languages have no number
   with another byte in it, and none with one of these after it. */
static size_t tree_literal(const char* p, const char* end) {
    const char* q = p;

    while ((q < end) && (((*q >= '0') && (*q <= '9')) || ((*q >= 'a') && (*q <= 'z')) ||
                         ((*q >= 'A') && (*q <= 'Z')) || (*q == '.') || (*q == '_') ||
                         (*q == '+') || (*q == '-'))) {
        q = &q[1];
    }
    return (size_t)(q - p);
}

/* A scalar of the tree to the sink. */
static cf_bool tree_scalar(const cfi_tree* t, const cfi_node* x) {
    const char* const p = (x->number != 0u) ? x->at.at : NULL;

    return cfi_cur_emit(t->c, &x->at, x->name, x->nlen, &x->v, x->textual, p,
                        (p != NULL) ? tree_literal(p, t->c->end) : 0u);
}

cf_bool cfi_tree_emit(cfi_tree* t) {
    const cf_doc_sink* out  = t->c->out;
    cf_u32             i    = 0u;
    cf_bool            down = CF_TRUE;

    /* A node is met going down, and a container a second time when its children are
       done. */
    for (;;) {
        const cfi_node* x = &t->is[i];
        const cf_bool   container =
            (x->kind != (unsigned char)CFI_SCALAR) ? CF_TRUE : CF_FALSE;

        if ((down != CF_FALSE) && (x->dead == CF_FALSE)) {
            if (container == CF_FALSE) {
                if (!tree_scalar(t, x)) {
                    return CF_FALSE;
                }
            } else if (!tree_begin(t, x)) {
                return CF_FALSE;
            } else if (x->first != 0u) {
                i = x->first;
                continue;
            } else {
                /* an empty one */
            }
        }
        if ((container != CF_FALSE) && (x->dead == CF_FALSE) && !out->end(out->ctx)) {
            return cfi_cur_fail_at(t->c, &x->at, CF_REASON_STORAGE,
                                   "could not record this table");
        }
        if (i == 0u) {
            return CF_TRUE;
        }
        down = (x->next != 0u) ? CF_TRUE : CF_FALSE;
        i    = (x->next != 0u) ? x->next : x->parent;
    }
}

#endif /* CFI_WITH_TREE */
