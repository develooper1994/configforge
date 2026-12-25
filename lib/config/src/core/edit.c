/*
 * edit.c - a change to a writable source, gathered and then written as
 * one (cf_edit.h). C89.
 *
 * An edit is a list of cf_write_items in an arena of its own, every
 * string copied into it, and a reference to the configuration it was
 * begun from; commit is cf_write over the list, so a change made here
 * is checked by exactly the rules a direct write is.
 */

#include "configforge/configforge.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_edit.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_iterate.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <stdlib.h>
#include <string.h>

struct cf_edit {
    cf_config*     base;
    cf_arena*      arena;
    const char*    target;
    cf_write_item* items;
    size_t         count;
    size_t         cap;
    cf_error       first; /* the first refused set, reported by commit */
    cf_bool        failed;
};

cf_edit* cf_edit_begin(cf_config* c, const char* target, cf_error* err) {
    cf_arena* ar;
    cf_edit*  e;

    if ((c == NULL) || (target == NULL)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "an edit needs a configuration and a target");
        return NULL;
    }
    ar = cf_arena_new(cfi_config_allocator(c), 0); /* NULL: the default one */
    e  = (ar != NULL) ? (cf_edit*)cf_arena_calloc(ar, sizeof *e) : NULL;
    if (e == NULL) {
        cf_arena_free(ar);
        (void)cf_error_set(err, CF_E_MEMORY, NULL, target, "no room for an edit");
        return NULL;
    }
    e->arena  = ar;
    e->target = cf_arena_dup(ar, target, strlen(target));
    cf_error_clear(&e->first);
    e->first.size = sizeof e->first;
    if (e->target == NULL) {
        cf_arena_free(ar);
        (void)cf_error_set(err, CF_E_MEMORY, NULL, target, "no room for an edit");
        return NULL;
    }
    /* The edit holds the snapshot it was begun from: the caller's
       reference may go first. */
    e->base = c;
    cf_config_ref(e->base);
    return e;
}

/* Note the first failure, for commit to report. */
static cf_bool edit_refuse(cf_edit* e, cf_code code, const char* key, const char* why) {
    if (!e->failed) {
        (void)cf_error_set(&e->first, code, key, e->target, "%s", why);
        e->failed = CF_TRUE;
    }
    return CF_FALSE;
}

/* The item for `key`: the one already set, or a new one. */
static cf_write_item* edit_slot(cf_edit* e, const char* key) {
    size_t         i;
    cf_write_item* grown;

    if (e == NULL) {
        return NULL;
    }
    if ((key == NULL) || !cf_key_valid(key, strlen(key))) {
        (void)edit_refuse(e, CF_E_KEY, key, "not a valid key");
        return NULL;
    }
    for (i = 0; i < e->count; ++i) {
        if (strcmp(e->items[i].key, key) == 0) {
            return &e->items[i];
        }
    }
    if (e->count == e->cap) {
        size_t n = (e->cap == 0u) ? 8 : (e->cap * 2u);
        grown    = (cf_write_item*)cf_arena_calloc(e->arena, n * sizeof *grown);
        if (grown == NULL) {
            (void)edit_refuse(e, CF_E_MEMORY, key, "no room for the change");
            return NULL;
        }
        if (e->count > 0u) {
            (void)memcpy(grown, e->items, e->count * sizeof *grown);
        }
        e->items = grown;
        e->cap   = n;
    }
    {
        /* e->count < e->cap: the array grew above when they met */
        cf_write_item* slot = e->items + e->count;
        slot->key           = cf_arena_dup(e->arena, key, strlen(key));
        if (slot->key == NULL) {
            (void)edit_refuse(e, CF_E_MEMORY, key, "no room for the change");
            return NULL;
        }
        ++e->count;
        return slot;
    }
}

cf_bool cf_edit_set_text(cf_edit* e, const char* key, const char* value) {
    cf_write_item* it = edit_slot(e, key);
    const char*    copy;

    if (it == NULL) {
        return CF_FALSE;
    }
    if (value == NULL) {
        return edit_refuse(e, CF_E_CONVERT, key,
                           "no text to set: unset the key instead");
    }
    copy = cf_arena_dup(e->arena, value, strlen(value));
    if (copy == NULL) {
        return edit_refuse(e, CF_E_MEMORY, key, "no room for the change");
    }
    cf_value_text(&it->value, copy, strlen(copy));
    it->op = CF_WRITE_SET;
    return CF_TRUE;
}

cf_bool cf_edit_set_int(cf_edit* e, const char* key, cf_i64 value) {
    cf_write_item* it = edit_slot(e, key);
    if (it == NULL) {
        return CF_FALSE;
    }
    cf_value_int(&it->value, value);
    it->op = CF_WRITE_SET;
    return CF_TRUE;
}

cf_bool cf_edit_set_bool(cf_edit* e, const char* key, cf_bool value) {
    cf_write_item* it = edit_slot(e, key);
    if (it == NULL) {
        return CF_FALSE;
    }
    cf_value_bool(&it->value, value);
    it->op = CF_WRITE_SET;
    return CF_TRUE;
}

#if CF_WITH_REAL
cf_bool cf_edit_set_real(cf_edit* e, const char* key, double value) {
    cf_write_item* it = edit_slot(e, key);
    if (it == NULL) {
        return CF_FALSE;
    }
    cf_value_real(&it->value, value);
    it->op = CF_WRITE_SET;
    return CF_TRUE;
}
#endif

cf_bool cf_edit_unset(cf_edit* e, const char* key) {
    cf_write_item* it = edit_slot(e, key);
    if (it == NULL) {
        return CF_FALSE;
    }
    cf_value_null(&it->value);
    it->op = CF_WRITE_DELETE;
    return CF_TRUE;
}

const cf_config* cfi_edit_config(const cf_edit* e) {
    return e->base;
}

cf_bool cfi_edit_refuse(cf_edit* e, const cf_error* err) {
    if (!e->failed) {
        cf_error_copy(&e->first, err);
        e->failed = CF_TRUE;
    }
    return CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * Only what changes (Y-76, D-297)
 *
 * The items are put in the order of their keys, so that what is under a key stands
 * together. Each item is then kept, dropped, or - of an unset one - replaced by the
 * keys there are.
 * ------------------------------------------------------------------ */

enum { EDIT_OPEN = 0, EDIT_KEEP, EDIT_DROP };

typedef struct edit_part {
    cf_edit*       e;
    cf_write_item* items; /* sorted */
    size_t         n;
    unsigned char* mark;
} edit_part;

static int edit_order(const void* a, const void* b) {
    return strcmp(((const cf_write_item*)a)->key, ((const cf_write_item*)b)->key);
}

/* The first item whose key is not before the `n` bytes at `key`. */
static size_t edit_from(const edit_part* p, const char* key, size_t n) {
    size_t lo = 0;
    size_t hi = p->n;

    while (lo < hi) {
        const size_t mid = lo + ((hi - lo) / 2u);

        if (strncmp(p->items[mid].key, key, n) < 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* Whether the item says what the configuration has. */
static cf_bool edit_same(const cf_config* c, const cf_write_item* it) {
    const cf_value* const v    = &it->value;
    cf_bool               b    = CF_FALSE;
    cf_i64                i    = 0;
    const char*           p    = NULL;
    size_t                n    = 0;
    cf_bool               same = CF_FALSE;

    if (it->op == CF_WRITE_DELETE) {
        return (cf_has(c, it->key) == CF_FALSE) ? CF_TRUE : CF_FALSE;
    }
    if (!cf_has(c, it->key)) {
        /* No list and an empty one read alike. */
        return ((v->type == CF_TYPE_INT) && (v->u.i == 0) &&
                (cfi_defset_length(cf_defs(c), it->key, strlen(it->key)) != 0u))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (v->type == CF_TYPE_BOOL) {
        same = ((cf_try_bool(c, it->key, &b) == CF_OK) && (b == v->u.b)) ? CF_TRUE
                                                                         : CF_FALSE;
    } else if (v->type == CF_TYPE_INT) {
        same = ((cf_try_int(c, it->key, &i) == CF_OK) && (i == v->u.i)) ? CF_TRUE
                                                                        : CF_FALSE;
#if CF_WITH_REAL
    } else if (v->type == CF_TYPE_REAL) {
        cf_value now;
        double   r = 0.0;

        same = (cf_try_real(c, it->key, &r) == CF_OK) ? CF_TRUE : CF_FALSE;
        cf_value_real(&now, r);
        same = ((same != CF_FALSE) && cf_value_equal(&now, v)) ? CF_TRUE : CF_FALSE;
#endif
    } else {
        same = ((cf_try_text(c, it->key, &p, &n) == CF_OK) && (n == v->u.t.n) &&
                (memcmp(p, v->u.t.p, n) == 0))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    return same;
}

/* Whether the key itself is set or unset in the part. */
static cf_bool edit_has(const edit_part* p, const char* key) {
    const size_t i = edit_from(p, key, strlen(key) + 1u);

    return ((i < p->n) && (strcmp(p->items[i].key, key) == 0)) ? CF_TRUE : CF_FALSE;
}

/* The keys that the configuration has under `key` and the part does not name: how
   many, each unset where `drop` is. */
static cf_bool edit_rest(const edit_part* p, const char* key, cf_bool drop, size_t* n) {
    cf_iter it;

    *n = 0;
    (void)cf_iter_keys(&it, p->e->base, key);
    while (cf_iter_next(&it) != CF_FALSE) {
        if (edit_has(p, it.key) != CF_FALSE) {
            continue;
        }
        ++*n;
        if ((drop != CF_FALSE) && !cf_edit_unset(p->e, it.key)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The list whose length item `at` is: every item in it is kept, or, when they say
   what there is, none. */
static cf_bool edit_list(const edit_part* p, size_t at, size_t root) {
    char* const  under = cf_arena_dup(p->e->arena, p->items[at].key, root + 1u);
    const size_t first = (under != NULL) ? edit_from(p, under, root + 1u) : 0u;
    size_t       last  = first;
    size_t       rest  = 0;
    cf_bool      same  = CF_TRUE;
    size_t       i;

    if (under == NULL) {
        return edit_refuse(p->e, CF_E_MEMORY, p->items[at].key,
                           "no room for the change");
    }
    while ((last < p->n) && (strncmp(p->items[last].key, under, root + 1u) == 0)) {
        same = ((same != CF_FALSE) && edit_same(p->e->base, &p->items[last]))
                   ? CF_TRUE
                   : CF_FALSE;
        ++last;
    }
    under[root] = '\0'; /* "ports" and not "ports." */
    if (!edit_rest(p, under, CF_FALSE, &rest)) {
        return CF_FALSE;
    }
    same = ((same != CF_FALSE) && (rest == 0u)) ? CF_TRUE : CF_FALSE;
    for (i = first; i < last; ++i) {
        p->mark[i] = (same != CF_FALSE) ? EDIT_DROP : EDIT_KEEP;
    }
    return ((same != CF_FALSE) || (rest == 0u)) ? CF_TRUE
                                                : edit_rest(p, under, CF_TRUE, &rest);
}

/* Whether the list of `root` bytes is in another whose length is given too. */
static cf_bool edit_inside(const edit_part* p, const char* key, size_t root) {
    size_t i;

    for (i = 1; i < root; ++i) {
        size_t lo = 0;
        size_t hi = p->n;

        if (key[i] != '.') {
            continue;
        }
        while (lo < hi) { /* the first that is not before "<the table>.count" */
            const size_t mid = lo + ((hi - lo) / 2u);
            const char*  at  = p->items[mid].key;
            int          r   = strncmp(at, key, i + 1u);

            r = (r != 0) ? r : strcmp(&at[i + 1u], "count");
            if (r == 0) {
                if (cfi_defset_length(cf_defs(p->e->base), at, i + 6u) != 0u) {
                    return CF_TRUE;
                }
                break;
            }
            if (r < 0) {
                lo = mid + 1u;
            } else {
                hi = mid;
            }
        }
    }
    return CF_FALSE;
}

/* Each item marked, the keys that a list or an unset table leaves behind unset. */
static cf_bool edit_mark(const edit_part* p) {
    const cf_defset* const ds = cf_defs(p->e->base);
    size_t                 i;

    for (i = 0; i < p->n; ++i) {
        const char* const key = p->items[i].key;
        const size_t      n   = strlen(key);
        const size_t      root =
            (p->items[i].op == CF_WRITE_SET) ? cfi_defset_length(ds, key, n) : 0u;

        if ((root != 0u) && !edit_inside(p, key, root) && !edit_list(p, i, root)) {
            return CF_FALSE;
        }
    }
    for (i = 0; i < p->n; ++i) {
        size_t rest = 0;

        if (p->mark[i] != EDIT_OPEN) {
            continue;
        }
        p->mark[i] = edit_same(p->e->base, &p->items[i]) ? EDIT_DROP : EDIT_KEEP;
        if ((p->items[i].op == CF_WRITE_DELETE) &&
            !edit_rest(p, p->items[i].key, CF_TRUE, &rest)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

cf_bool cf_edit_changes(cf_edit* e, size_t from) {
    edit_part p;
    size_t    had;
    size_t    i;

    if ((e == NULL) || (e->failed != CF_FALSE)) {
        return CF_FALSE;
    }
    if (from >= e->count) {
        return CF_TRUE;
    }
    p.e     = e;
    p.n     = e->count - from;
    p.items = (cf_write_item*)cf_arena_calloc(e->arena, p.n * sizeof *p.items);
    p.mark  = (unsigned char*)cf_arena_calloc(e->arena, p.n);
    if ((p.items == NULL) || (p.mark == NULL)) {
        return edit_refuse(e, CF_E_MEMORY, NULL, "no room for the change");
    }
    (void)memcpy(p.items, &e->items[from], p.n * sizeof *p.items);
    qsort(p.items, p.n, sizeof *p.items, edit_order);
    had = e->count;
    if (edit_mark(&p) == CF_FALSE) {
        return CF_FALSE;
    }
    /* What was found to unset stands behind; the kept ones go in front of it. */
    for (i = 0; i < p.n; ++i) {
        if (p.mark[i] == EDIT_KEEP) {
            e->items[from] = p.items[i];
            ++from;
        }
    }
    (void)memmove(&e->items[from], &e->items[had], (e->count - had) * sizeof *e->items);
    e->count -= had - from;
    return CF_TRUE;
}

size_t cf_edit_count(const cf_edit* e) {
    return (e != NULL) ? e->count : 0;
}

void cf_edit_abort(cf_edit* e) {
    if (e != NULL) {
        cf_config* base = e->base;
        cf_arena_free(e->arena); /* the edit lives in it */
        cf_config_free(base);
    }
}

cf_bool cf_edit_commit(cf_edit* e, const char* note, cf_error* err) {
    cf_bool ok;

    if (e == NULL) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "no edit to commit");
    }
    if (e->failed != CF_FALSE) {
        cf_error_copy(err, &e->first);
        cf_edit_abort(e);
        return CF_FALSE;
    }
    ok = cf_write(e->base, e->target, e->items, e->count, note, err);
    cf_edit_abort(e);
    return ok;
}
