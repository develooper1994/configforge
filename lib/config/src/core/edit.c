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
#include "configforge/cf_numeric.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_edit.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_iterate.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <stdlib.h>
#include <string.h>

struct cf_edit {
    cf_config*      base;
    cf_arena*       arena;
    const char*     target;
    cf_write_item*  items;
    cfi_as_written* raws; /* beside each item */
    size_t          count;
    size_t          cap;
    cf_error        first; /* the first refused set, reported by commit */
    cf_bool         failed;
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
            (void)memset(&e->raws[i], 0, sizeof e->raws[i]);
            e->raws[i].again = CF_TRUE;
            return &e->items[i];
        }
    }
    if (e->count == e->cap) {
        const size_t    n = (e->cap == 0u) ? 8u : (e->cap * 2u);
        cfi_as_written* raws =
            (cfi_as_written*)cf_arena_calloc(e->arena, n * sizeof *raws);

        grown = (cf_write_item*)cf_arena_calloc(e->arena, n * sizeof *grown);
        if ((grown == NULL) || (raws == NULL)) {
            (void)edit_refuse(e, CF_E_MEMORY, key, "no room for the change");
            return NULL;
        }
        if (e->count > 0u) {
            (void)memcpy(grown, e->items, e->count * sizeof *grown);
            (void)memcpy(raws, e->raws, e->count * sizeof *raws);
        }
        e->items = grown;
        e->raws  = raws;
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
        (void)memset(&e->raws[e->count], 0, sizeof *e->raws);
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

cf_bool cfi_edit_refuse(cf_edit* e, cf_error* err) {
    if (!e->failed) {
        cf_error_copy(&e->first, err);
        e->failed = CF_TRUE;
    } else {
        cf_error_copy(err, &e->first);
    }
    return CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * Only what changes (Y-76, D-297)
 *
 * The items are put in the order of their keys, so that what is under a key stands
 * together. Each item is then kept, dropped, or - of an unset one - replaced by the
 * keys there are.
 *
 * A key that no item names and that is under one of the names that stay is a member
 * that the program does not know: it stays too, and goes with its element where the
 * list is moved. What a file had as "${...}" is written as that and not as its value.
 * ------------------------------------------------------------------ */

enum { EDIT_OPEN = 0, EDIT_KEEP, EDIT_DROP };

typedef struct edit_item {
    cf_write_item  it;
    cfi_as_written raw;
    unsigned char  mark;
} edit_item;

typedef struct edit_part {
    cf_edit*   e;
    edit_item* items; /* sorted */
    size_t     n;
} edit_part;

/* An element that is, or was, in a list. */
typedef struct edit_element {
    size_t  first; /* its items, first up to last */
    size_t  last;
    size_t  mate; /* 1 + the element that it was, 0 for none */
    cf_bool same; /* and that one said what it says */
    cf_bool gone; /* as one that was: taken by an element that is */
} edit_element;

/* A list whose length an item gives. */
typedef struct edit_list {
    const edit_part* p;
    const char*      root; /* "ports." */
    size_t           rootlen;
    const cf_source* from; /* that gave it */
    const cf_source* to;   /* that is written */
    size_t           now;  /* its length */
    size_t           was;  /* and before */
    edit_element*    is;   /* the larger of both: an element that is and one that was */
    cf_bool          moved; /* an element is at another place */
} edit_list;

static int edit_order(const void* a, const void* b) {
    return strcmp(((const edit_item*)a)->it.key, ((const edit_item*)b)->it.key);
}

/* The first item whose key is not before the `n` bytes at `key`. */
static size_t edit_from(const edit_part* p, const char* key, size_t n) {
    size_t lo = 0;
    size_t hi = p->n;

    while (lo < hi) {
        const size_t mid = lo + ((hi - lo) / 2u);

        if (strncmp(p->items[mid].it.key, key, n) < 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* Whether `key` is the length of a list that may be null, whose definition is the
   list's own, or its length's where it has tables. */
static cf_bool edit_nullable(const cf_defset* ds, const char* key) {
    const size_t  n    = strlen(key);
    const size_t  root = cfi_defset_length(ds, key, n);
    const cf_def* d    = (root != 0u) ? cf_defset_find(ds, key, root) : NULL;

    if ((root != 0u) && (d == NULL)) {
        d = cf_defset_find(ds, key, n);
    }
    return ((d != NULL) && ((d->flags & (unsigned)CF_NULLABLE) != 0u)) ? CF_TRUE
                                                                       : CF_FALSE;
}

/* Whether the item says what the configuration has at `key`. */
static cf_bool edit_same(const cf_config* c, const cf_write_item* it, const char* key) {
    const cf_value* const v    = &it->value;
    cf_bool               b    = CF_FALSE;
    cf_i64                i    = 0;
    const char*           p    = NULL;
    size_t                n    = 0;
    cf_bool               same = CF_FALSE;

    if (it->op == CF_WRITE_DELETE) {
        return (cf_has(c, key) == CF_FALSE) ? CF_TRUE : CF_FALSE;
    }
    if (!cf_has(c, key)) {
        /* No list and an empty one read alike, but for one that may be null. */
        return ((v->type == CF_TYPE_INT) && (v->u.i == 0) &&
                (cfi_defset_length(cf_defs(c), key, strlen(key)) != 0u) &&
                !edit_nullable(cf_defs(c), key))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (v->type == CF_TYPE_BOOL) {
        same =
            ((cf_try_bool(c, key, &b) == CF_OK) && (b == v->u.b)) ? CF_TRUE : CF_FALSE;
    } else if (v->type == CF_TYPE_INT) {
        same =
            ((cf_try_int(c, key, &i) == CF_OK) && (i == v->u.i)) ? CF_TRUE : CF_FALSE;
#if CF_WITH_REAL
    } else if (v->type == CF_TYPE_REAL) {
        cf_value now;
        double   r = 0.0;

        same = (cf_try_real(c, key, &r) == CF_OK) ? CF_TRUE : CF_FALSE;
        cf_value_real(&now, r);
        same = ((same != CF_FALSE) && cf_value_equal(&now, v)) ? CF_TRUE : CF_FALSE;
#endif
    } else {
        same = ((cf_try_text(c, key, &p, &n) == CF_OK) && (n == v->u.t.n) &&
                (memcmp(p, v->u.t.p, n) == 0))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    return same;
}

/* The item of the key itself, set or unset, or NULL. */
static edit_item* edit_find(const edit_part* p, const char* key) {
    const size_t i = edit_from(p, key, strlen(key) + 1u);

    return ((i < p->n) && (strcmp(p->items[i].it.key, key) == 0)) ? &p->items[i] : NULL;
}

/* The number of an element at `at`, and where it ends; `at` itself for none. */
static const char* edit_index(const char* at, size_t* index) {
    cf_u64 n   = 0u;
    size_t end = 0u;

    *index = 0u;
    if (!cf_text_to_u64(at, strlen(at), &n, &end) || (n > (cf_u64)CF_I64_MAX) ||
        (n > (cf_u64)(size_t)-1) || ((at[end] != '.') && (at[end] != '\0'))) {
        return at;
    }
    *index = (size_t)n;
    return &at[end];
}

/* Whether the key is behind the length that an item gives to a list it is in: `from`
   is how many of its bytes are no question. */
static cf_bool edit_beyond(const edit_part* p, const char* key, size_t from) {
    char   length[CF_KEY_MAX];
    size_t i;

    for (i = from; key[i] != '\0'; ++i) {
        const edit_item* it;
        size_t           index = 0;

        if ((key[i] != '.') || (edit_index(&key[i + 1u], &index) == &key[i + 1u]) ||
            (cf_fmt(length, sizeof length, "%S.count", key, i) >= sizeof length)) {
            continue;
        }
        it = edit_find(p, length);
        if ((it != NULL) && (it->it.op == CF_WRITE_SET) &&
            (it->it.value.type == CF_TYPE_INT) && ((cf_i64)index >= it->it.value.u.i)) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* Whether a name under a table that is unset is one of those that were set there: the
   `n` bytes of the table's key are before it. */
static cf_bool edit_stays(const edit_part* p, const char* key, size_t n) {
    const char* const end = strchr(&key[n + 1u], '.');
    size_t            len;
    size_t            i;

    if (end == NULL) {
        return CF_FALSE;
    }
    len = (size_t)(end - key);
    ++len;
    i = edit_from(p, key, len);
    return ((i < p->n) && (strncmp(p->items[i].it.key, key, len) == 0)) ? CF_TRUE
                                                                        : CF_FALSE;
}

/* What the configuration has under a table that is unset and no item names is unset,
   but for what the program does not know of a name that stays. */
static cf_bool edit_table(const edit_part* p, const char* key) {
    const size_t n = strlen(key);
    cf_iter      it;

    (void)cf_iter_keys(&it, p->e->base, key);
    while (cf_iter_next(&it) != CF_FALSE) {
        if ((it.keylen <= n) || (edit_find(p, it.key) != NULL) ||
            (edit_stays(p, it.key, n) && !edit_beyond(p, it.key, n + 1u))) {
            continue;
        }
        if (!cf_edit_unset(p->e, it.key)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The key of the element `at` of the list, with `tail` behind it. */
static cf_bool list_key(const edit_list* l, size_t at, const char* tail, char* key) {
    return (cf_fmt(key, CF_KEY_MAX, "%s%zu%s", l->root, at, tail) < (size_t)CF_KEY_MAX)
               ? CF_TRUE
               : CF_FALSE;
}

/* What is behind the number in a key of the list. */
static const char* list_tail(const edit_list* l, const char* key, size_t* index) {
    const char* const at  = &key[l->rootlen];
    const char* const end = edit_index(at, index);

    return (end != at) ? end : NULL;
}

/* Whether the element `now` says what `was` did. */
static cf_bool list_equal(const edit_list* l, size_t now, size_t was) {
    char    key[CF_KEY_MAX];
    size_t  i;
    size_t  index = 0;
    cf_bool same  = CF_TRUE;

    for (i = l->is[now].first; (same != CF_FALSE) && (i < l->is[now].last); ++i) {
        const cf_write_item* it = &l->p->items[i].it;

        same = (list_key(l, was, list_tail(l, it->key, &index), key) &&
                edit_same(l->p->e->base, it, key))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    return same;
}

static void list_mate(edit_list* l, size_t now, size_t was, cf_bool same) {
    l->is[now].mate = was + 1u;
    l->is[now].same = same;
    l->is[was].gone = CF_TRUE;
    if (now != was) {
        l->moved = CF_TRUE;
    }
}

/* Which element each was: the one at its place when that says the same, another that
   does, and else the one at its place, changed. CF_FALSE when some have no such one
   while others are gone: which is which cannot be told. */
static cf_bool list_mates(edit_list* l) {
    const size_t both  = (l->now < l->was) ? l->now : l->was;
    size_t       alone = 0;
    size_t       i;
    size_t       j;

    for (i = 0; i < both; ++i) {
        if (list_equal(l, i, i) != CF_FALSE) {
            list_mate(l, i, i, CF_TRUE);
        }
    }
    for (i = 0; i < l->now; ++i) {
        for (j = 0; (l->is[i].mate == 0u) && (j < l->was); ++j) {
            if ((l->is[j].gone == CF_FALSE) && (j != i) && list_equal(l, i, j)) {
                list_mate(l, i, j, CF_TRUE);
            }
        }
    }
    for (i = 0; i < l->now; ++i) {
        if (l->is[i].mate != 0u) {
            continue;
        }
        if ((i < l->was) && (l->is[i].gone == CF_FALSE) && (l->now >= l->was)) {
            list_mate(l, i, i, CF_FALSE);
        } else {
            ++alone;
        }
    }
    for (j = 0; (alone != 0u) && (j < l->was); ++j) {
        if (l->is[j].gone == CF_FALSE) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The candidate of the key that came with the list, NULL for one that another source
   put there and for a default. */
static const cf_candidate* list_gave(const edit_list* l, const char* key) {
    const cf_config* const c = l->p->e->base;
    const cf_entry* const  e = cf_ks_find(cfi_config_keys(c), key, strlen(key));
    const cf_candidate*    k = (e != NULL) ? e->chain : NULL;

    while ((k != NULL) &&
           (!cf_outcome_can_win(k->outcome) || (cfi_config_gave(c, k) != l->from))) {
        k = k->next;
    }
    return (l->from != NULL) ? k : NULL;
}

/* list_gave() where it is also what the key's value is of: over another source's value
   it says something else. */
static const cf_candidate* list_won(const edit_list* l, const char* key) {
    const cf_entry* const e =
        cf_ks_find(cfi_config_keys(l->p->e->base), key, strlen(key));
    const cf_candidate* const k = list_gave(l, key);

    return ((e != NULL) && (e->selected == k)) ? k : NULL;
}

/* Whether the key, `tail` behind the number of an element, is a member that no item
   says anything of: `now` is an element with the members that are said. */
static cf_bool list_unknown(const edit_list* l, size_t now, const char* tail) {
    char key[CF_KEY_MAX];

    return ((tail[0] != '\0') && (now < l->now) && list_key(l, now, tail, key) &&
            (edit_find(l->p, key) == NULL) && !edit_beyond(l->p, key, l->rootlen))
               ? CF_TRUE
               : CF_FALSE;
}

/* Whether a part of the tail is a number, so that it is in a list of the element. */
static cf_bool list_deeper(const char* tail) {
    const char* p     = tail;
    size_t      index = 0;

    while (p != NULL) {
        if (edit_index(&p[1], &index) != &p[1]) {
            return CF_TRUE;
        }
        p = strchr(&p[1], '.');
    }
    return CF_FALSE;
}

/* The value of `k`, as `key` of the source that is written, into the edit. */
static cf_bool list_carry(const edit_list* l, const char* key, const cf_candidate* k) {
    cf_edit* const e     = l->p->e;
    cf_value       value = k->value;
    const char*    text  = NULL;
    size_t         i;

    if (!cfi_config_rewrite(e->base, e->arena, key, k, l->to, &text, &value)) {
        return edit_refuse(e, CF_E_MEMORY, key, "no room for the change");
    }
    if (!cf_edit_unset(e, key)) {
        return CF_FALSE;
    }
    for (i = 0; (i < e->count) && (strcmp(e->items[i].key, key) != 0); ++i) {
    }
    if (i < e->count) {
        e->items[i].op    = CF_WRITE_SET;
        e->items[i].value = value;
        e->raws[i].text   = text;
        e->raws[i].length =
            ((k->flags & (unsigned)CFI_CAND_ARRAY_COUNT) != 0u) ? CF_TRUE : CF_FALSE;
    }
    return CF_TRUE;
}

/* The members that no item knows, each to where its element is now; `told` is whether
   every element that is has the one it was. */
static cf_bool list_members(const edit_list* l, cf_bool told, cf_bool carry) {
    char    at[CF_KEY_MAX];
    char    key[CF_KEY_MAX];
    cf_iter it;

    (void)cf_fmt(at, sizeof at, "%S", l->root, l->rootlen - 1u);
    (void)cf_iter_keys(&it, l->p->e->base, at);
    while (cf_iter_next(&it) != CF_FALSE) {
        size_t              was  = 0;
        const char* const   tail = list_tail(l, it.key, &was);
        const cf_candidate* k;
        size_t              now = 0;

        if ((tail == NULL) || (was >= l->was)) {
            continue;
        }
        while ((now < l->now) && (l->is[now].mate != (was + 1u))) {
            ++now;
        }
        if (!list_unknown(l, (now < l->now) ? now : 0u, tail)) {
            continue;
        }
        k = list_gave(l, it.key);
        if (k == NULL) {
            continue;
        }
        if ((now == l->now) ? !told
                            : ((l->is[now].same == CF_FALSE) && list_deeper(tail) &&
                               (carry != CF_FALSE))) {
            return edit_refuse(l->p->e, CF_E_CAPABILITY, it.key,
                               "the program does not know this member, and cannot say "
                               "which element of the changed list it belongs to");
        }
        if ((now < l->now) && (carry != CF_FALSE) &&
            (!list_key(l, now, tail, key) || !list_carry(l, key, k))) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* What the source that is written has of the list, and no item says, is unset: all of
   it, or what is behind the length of a list. */
static cf_bool list_unset(const edit_list* l, cf_bool all) {
    char    at[CF_KEY_MAX];
    cf_iter it;

    (void)cf_fmt(at, sizeof at, "%S", l->root, l->rootlen - 1u);
    (void)cf_iter_keys(&it, l->p->e->base, at);
    while (cf_iter_next(&it) != CF_FALSE) {
        if ((it.keylen >= l->rootlen) && (edit_find(l->p, it.key) == NULL) &&
            ((all != CF_FALSE) || edit_beyond(l->p, it.key, l->rootlen - 1u)) &&
            !cf_edit_unset(l->p->e, it.key)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The text of the list that a file has otherwise than as its value, for an item that
   says that value: at its own place, or of the same definition. */
static cf_bool list_raw(const edit_list* l, size_t now, edit_item* item) {
    cf_edit* const         e  = l->p->e;
    const cf_defset* const ds = cf_defs(e->base);
    const cf_def* const    d  = cf_defset_find(ds, item->it.key, strlen(item->it.key));
    char                   key[CF_KEY_MAX];
    size_t                 index = 0;
    cf_iter                it;
    const cf_candidate*    k = NULL;

    if ((l->is[now].mate != 0u) &&
        list_key(l, l->is[now].mate - 1u, list_tail(l, item->it.key, &index), key) &&
        edit_same(e->base, &item->it, key)) {
        k = list_won(l, key);
    }
    (void)cf_fmt(key, sizeof key, "%S", l->root, l->rootlen - 1u);
    (void)cf_iter_keys(&it, e->base, key);
    while ((k == NULL) && (cf_iter_next(&it) != CF_FALSE)) {
        const cf_candidate* const has = list_won(l, it.key);

        if ((has != NULL) && (has->written != NULL) &&
            (cf_defset_find(ds, it.key, it.keylen) == d) &&
            edit_same(e->base, &item->it, it.key)) {
            k = has;
        }
    }
    if ((k != NULL) && !cfi_config_rewrite(e->base, e->arena, item->it.key, k, l->to,
                                           &item->raw.text, &item->it.value)) {
        return edit_refuse(e, CF_E_MEMORY, item->it.key, "no room for the change");
    }
    return CF_TRUE;
}

/* Whether the item is the length of an empty list in an element that had none. */
static cf_bool list_none(const edit_list* l, size_t now, const cf_write_item* it) {
    char            key[CF_KEY_MAX];
    size_t          index = 0;
    const cf_entry* e;

    if ((l->is[now].mate == 0u) || (it->op != CF_WRITE_SET) ||
        (it->value.type != CF_TYPE_INT) || (it->value.u.i != 0) ||
        (cfi_defset_length(cf_defs(l->p->e->base), it->key, strlen(it->key)) == 0u) ||
        !list_key(l, l->is[now].mate - 1u, list_tail(l, it->key, &index), key) ||
        !edit_same(l->p->e->base, it, key)) {
        return CF_FALSE;
    }
    e = cf_ks_find(cfi_config_keys(l->p->e->base), key, strlen(key));
    return ((e == NULL) || (e->selected == NULL) ||
            ((e->selected->flags & (unsigned)CFI_CAND_ARRAY_COUNT) == 0u))
               ? CF_TRUE
               : CF_FALSE;
}

/* The items of the list marked. In its own file, with every element at its place, what
   is not changed is left as it stands there; else the list is given whole. */
static cf_bool list_marks(const edit_list* l, cf_bool patch) {
    size_t i;
    size_t k;

    for (i = 0; i < l->now; ++i) {
        for (k = l->is[i].first; k < l->is[i].last; ++k) {
            edit_item* const item = &l->p->items[k];

            item->mark = ((patch != CF_FALSE) && (i < l->was) &&
                          edit_same(l->p->e->base, &item->it, item->it.key))
                             ? EDIT_DROP
                             : EDIT_KEEP;
            if ((item->mark == EDIT_KEEP) && list_none(l, i, &item->it)) {
                /* The list that the element at this place had is no more. */
                item->it.op = CF_WRITE_DELETE;
                item->mark  = (cf_has(l->p->e->base, item->it.key) != CF_FALSE)
                                  ? EDIT_KEEP
                                  : EDIT_DROP;
            }
            if ((item->mark == EDIT_KEEP) && (item->it.op == CF_WRITE_SET) &&
                !list_raw(l, i, item)) {
                return CF_FALSE;
            }
        }
    }
    return CF_TRUE;
}

/* Where the items of each element are. */
static void list_items(edit_list* l, size_t first) {
    size_t i;
    size_t index = 0;

    for (i = first;
         (i < l->p->n) && (strncmp(l->p->items[i].it.key, l->root, l->rootlen) == 0);
         ++i) {
        if ((list_tail(l, l->p->items[i].it.key, &index) == NULL) ||
            (index >= l->now)) {
            l->p->items[i].mark = EDIT_KEEP; /* the length; an element behind it */
            continue;
        }
        if (l->is[index].last == 0u) {
            l->is[index].first = i;
        }
        l->is[index].last = i + 1u;
    }
}

/* The list whose length item `at` is. */
static cf_bool edit_list_of(const edit_part* p, size_t at, size_t root) {
    cf_edit* const         e      = p->e;
    const cf_config* const c      = e->base;
    edit_item* const       length = &p->items[at];
    const cf_entry* const  had =
        cf_ks_find(cfi_config_keys(c), length->it.key, strlen(length->it.key));
    const cf_def* const d      = cf_defset_list(cf_defs(c), length->it.key, root);
    const cf_i64        before = cf_get_int(c, length->it.key, 0);
    const cf_i64        after  = length->it.value.u.i;
    edit_list           l;
    cf_bool             told;
    cf_bool             patch;
    cf_bool             made; /* empty, where there was none */
    size_t              most;
    size_t              i;

    (void)memset(&l, 0, sizeof l);
    l.p       = p;
    l.root    = cf_arena_dup(e->arena, length->it.key, root + 1u);
    l.rootlen = root + 1u;
    l.to      = cfi_config_named(c, e->target);
    l.now     = (after > 0) ? (size_t)after : 0u;
    l.was     = (before > 0) ? (size_t)before : 0u;
    if ((had != NULL) && (had->selected != NULL)) {
        l.from = cfi_config_gave(c, had->selected);
    }
    most = (l.now > l.was) ? l.now : l.was;
    if (l.now > p->n) {
        return edit_refuse(e, CF_E_VALIDATE, length->it.key,
                           "the list is longer than the elements that were set");
    }
    l.is = (edit_element*)cf_arena_calloc(e->arena, (most + 1u) * sizeof *l.is);
    if ((l.root == NULL) || (l.is == NULL)) {
        return edit_refuse(e, CF_E_MEMORY, length->it.key, "no room for the change");
    }
    list_items(&l, edit_from(p, l.root, l.rootlen));
    told = list_mates(&l);
    made =
        ((l.now == 0u) && (l.was == 0u) && !edit_same(c, &length->it, length->it.key))
            ? CF_TRUE
            : CF_FALSE;
    patch = ((l.now == l.was) && (made == CF_FALSE)) ? CF_TRUE : CF_FALSE;
    for (i = 0; (patch != CF_FALSE) && (i < l.now); ++i) {
        patch = l.is[i].same;
    }
    if ((patch != CF_FALSE) && (l.moved == CF_FALSE)) {
        length->mark = EDIT_DROP; /* nothing changed */
        return list_marks(&l, CF_TRUE);
    }
    /* An element of a list that is added up from its sources is its source's own. */
    patch = ((l.moved == CF_FALSE) && (made == CF_FALSE) &&
             ((l.from == l.to) ||
              ((d != NULL) && (d->list_mode == CF_LIST_APPEND) && (l.now == l.was))))
                ? CF_TRUE
                : CF_FALSE;
    if ((patch != CF_FALSE) && (l.now == l.was)) {
        length->mark = EDIT_DROP;
    }
    return (list_marks(&l, patch) &&
            ((l.from != l.to) ||
             list_unset(&l, (patch == CF_FALSE) ? CF_TRUE : CF_FALSE)) &&
            list_members(&l, told, (patch == CF_FALSE) ? CF_TRUE : CF_FALSE))
               ? CF_TRUE
               : CF_FALSE;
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
            const char*  at  = p->items[mid].it.key;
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
        const cf_write_item* const it = &p->items[i].it;
        const size_t               n  = strlen(it->key);
        const size_t               root =
            ((it->op == CF_WRITE_SET) && (it->value.type == CF_TYPE_INT))
                ? cfi_defset_length(ds, it->key, n)
                : 0u;

        if ((root != 0u) && !edit_inside(p, it->key, root) &&
            !edit_list_of(p, i, root)) {
            return CF_FALSE;
        }
    }
    for (i = 0; i < p->n; ++i) {
        edit_item* const item = &p->items[i];

        if (item->mark != EDIT_OPEN) {
            continue;
        }
        item->mark =
            edit_same(p->e->base, &item->it, item->it.key) ? EDIT_DROP : EDIT_KEEP;
        if ((item->it.op == CF_WRITE_DELETE) && !edit_table(p, item->it.key)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The items to look at, sorted: those after the first `from`, and those before that
   were set again. */
static cf_bool edit_part_of(edit_part* p, cf_edit* e, size_t from) {
    size_t i;

    p->e     = e;
    p->n     = 0;
    p->items = (edit_item*)cf_arena_calloc(e->arena, e->count * sizeof *p->items);
    if (p->items == NULL) {
        return edit_refuse(e, CF_E_MEMORY, NULL, "no room for the change");
    }
    for (i = 0; i < e->count; ++i) {
        if ((i >= from) || (e->raws[i].again != CF_FALSE)) {
            p->items[p->n].it  = e->items[i];
            p->items[p->n].raw = e->raws[i];
            ++p->n;
        }
    }
    qsort(p->items, p->n, sizeof *p->items, edit_order);
    return CF_TRUE;
}

/* Whether item `at` of the edit, which had it before, is no more: it is under a table
   that was unset since, or behind the length that a list was given; or cf_edit_changes
   made it for what is there, and makes it again. */
static cf_bool edit_over(const edit_part* p, size_t at) {
    const char* const key  = p->e->items[at].key;
    const cf_bool     made = p->e->raws[at].made;
    char              table[CF_KEY_MAX + 8];
    size_t            i;

    for (i = 1; key[i] != '\0'; ++i) {
        const edit_item* it;

        if (key[i] != '.') {
            continue;
        }
        (void)cf_fmt(table, sizeof table, "%S.count", key, i);
        it = (made != CF_FALSE) ? edit_find(p, table) : NULL;
        if ((it != NULL) && (it->it.op == CF_WRITE_SET)) {
            return CF_TRUE;
        }
        table[i] = '\0';
        it       = edit_find(p, table);
        if ((it != NULL) && (it->it.op == CF_WRITE_DELETE) &&
            ((made != CF_FALSE) || !edit_stays(p, key, i))) {
            return CF_TRUE;
        }
    }
    return edit_beyond(p, key, 0);
}

/* The items that are not looked at and stay, in front; how many they are. */
static size_t edit_before(const edit_part* p, size_t from) {
    cf_edit* const e = p->e;
    size_t         n = 0;
    size_t         i;

    for (i = 0; i < from; ++i) {
        if ((e->raws[i].again == CF_FALSE) && !edit_over(p, i)) {
            e->items[n] = e->items[i];
            e->raws[n]  = e->raws[i];
            ++n;
        }
    }
    return n;
}

cf_bool cf_edit_changes(cf_edit* e, size_t from) {
    edit_part p;
    size_t    kept; /* the items in front that stay */
    size_t    had;
    size_t    i;

    if ((e == NULL) || (e->failed != CF_FALSE)) {
        return CF_FALSE;
    }
    if (e->count == 0u) {
        return CF_TRUE;
    }
    if (!edit_part_of(&p, e, (from < e->count) ? from : e->count)) {
        return CF_FALSE;
    }
    kept = edit_before(&p, (from < e->count) ? from : e->count);
    /* What is looked at stands behind them, so that a key is found in the edit. */
    for (i = 0; i < p.n; ++i) {
        e->items[kept + i] = p.items[i].it;
        e->raws[kept + i]  = p.items[i].raw;
    }
    e->count = kept + p.n;
    had      = e->count;
    if (edit_mark(&p) == CF_FALSE) {
        return CF_FALSE;
    }
    /* What was found to unset stands behind; the kept ones go in front of it. */
    for (i = 0; i < p.n; ++i) {
        if (p.items[i].mark == EDIT_KEEP) {
            e->items[kept] = p.items[i].it;
            e->raws[kept]  = p.items[i].raw;
            ++kept;
        }
    }
    for (i = had; i < e->count; ++i) {
        e->raws[i].made = CF_TRUE;
    }
    (void)memmove(&e->items[kept], &e->items[had], (e->count - had) * sizeof *e->items);
    (void)memmove(&e->raws[kept], &e->raws[had], (e->count - had) * sizeof *e->raws);
    e->count -= had - kept;
    for (i = 0; i < e->count; ++i) {
        e->raws[i].again = CF_FALSE;
    }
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
    ok = cfi_write(e->base, e->target, e->items, e->raws, e->count, note, err);
    cf_edit_abort(e);
    return ok;
}
