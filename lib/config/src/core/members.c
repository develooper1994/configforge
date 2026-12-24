/*
 * members.c - a contract for the tables of a list (C-50, D-270). C89.
 *
 * A definition whose key has a "*" for a segment, "upstream.*.host", is of
 * that member in every element of the list "upstream". A key is one of them
 * when its indices, written as "*", spell the definition's key: the look-up
 * turns the one into the other and finds it as it finds any. What an element
 * has not is filled in from the defaults before the contract is applied, and
 * what it has is held against the list's length and the required members
 * after it, when every winner is known.
 */

#include "configforge/cf_define.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_port.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#define COUNT_TAIL ".count"
#define COUNT_TAIL_LEN (sizeof(COUNT_TAIL) - 1u)

/* A list of tables: what its length is, under "<list>.count". */
struct cf_member_table {
    cf_def                  count;
    size_t                  keylen; /* the list's own */
    struct cf_member_table* next;
};

/* ------------------------------------------------------------------ *
 * Keys
 * ------------------------------------------------------------------ */

/* Where the segment that starts at `from` ends. */
static size_t segment_end(const char* key, size_t n, size_t from) {
    size_t i = from;

    while ((i < n) && (key[i] != '.')) {
        ++i;
    }
    return i;
}

/* Whether key[from, to) is an index as a list's element has it. */
static cf_bool segment_index(const char* key, size_t from, size_t to) {
    size_t i;

    if ((from == to) || ((key[from] == '0') && ((to - from) != 1u))) {
        return CF_FALSE;
    }
    for (i = from; i < to; ++i) {
        if (!cf_is_digit((unsigned char)key[i])) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

cf_bool cfi_member_key(const char* key) {
    return ((key != NULL) && (strchr(key, '*') != NULL)) ? CF_TRUE : CF_FALSE;
}

/* A "*" is a whole segment and neither the first nor the last; what is left
   is a key with no index in it. */
cf_bool cfi_member_key_valid(const char* key, size_t n) {
    char   plain[CF_KEY_MAX];
    size_t from = 0u;

    if (n >= sizeof plain) {
        return CF_FALSE;
    }
    (void)memcpy(plain, key, n + 1u);
    while (from < n) {
        const size_t to = segment_end(key, n, from);

        if (segment_index(key, from, to)) {
            return CF_FALSE;
        }
        if ((to - from == 1u) && (key[from] == '*')) {
            if ((from == 0u) || (to == n)) {
                return CF_FALSE;
            }
            plain[from] = 'x';
        }
        from = to + 1u;
    }
    return cf_key_valid(plain, n);
}

/* `key` with each of its indices as "*", in `out`; its length, or 0 for one
   that has none or does not fit, which no definition's does. */
size_t cfi_member_pattern(const char* key, size_t n, char* out, size_t cap) {
    size_t  from  = 0u;
    size_t  k     = 0u;
    cf_bool found = CF_FALSE;

    while (from < n) {
        const size_t  to    = segment_end(key, n, from);
        const cf_bool index = segment_index(key, from, to);
        const size_t  len   = (index != CF_FALSE) ? 1u : (to - from);

        if ((k + len + 2u) > cap) {
            return 0u;
        }
        if (from != 0u) {
            out[k] = '.';
            ++k;
        }
        if (index != CF_FALSE) {
            out[k] = '*';
            found  = CF_TRUE;
        } else {
            (void)memcpy(&out[k], &key[from], len);
        }
        k += len;
        from = to + 1u;
    }
    out[k] = '\0';
    return (found != CF_FALSE) ? k : 0u;
}

static const struct cf_member_table* table_of(const cf_defset* ds, const char* list,
                                              size_t n) {
    const struct cf_member_table* t = ds->tables;

    while ((t != NULL) && ((t->keylen != n) || (memcmp(t->count.key, list, n) != 0))) {
        t = t->next;
    }
    return t;
}

const cf_def* cfi_member_find(const cf_defset* ds, const char* key, size_t n) {
    char                          pattern[CF_KEY_MAX];
    const struct cf_member_table* t  = NULL;
    const char*                   as = key;
    const cf_def*                 d  = NULL;
    const size_t len = cfi_member_pattern(key, n, pattern, sizeof pattern);
    size_t       k   = n;

    if (len != 0u) {
        d  = cfi_defset_exact(ds, pattern, len);
        as = pattern;
        k  = len;
    }
    if ((d == NULL) && (len != 0u)) {
        /* An element of a list in a table: any index is as good as another. */
        if (pattern[len - 1u] == '*') {
            pattern[len - 1u] = '0';
            d                 = cfi_defset_in_list(ds, pattern, len);
            pattern[len - 1u] = '*';
        } else {
            d = cfi_defset_in_list(ds, pattern, len);
        }
    }
    if ((d == NULL) && (k > COUNT_TAIL_LEN) &&
        (memcmp(&as[k - COUNT_TAIL_LEN], COUNT_TAIL, COUNT_TAIL_LEN) == 0)) {
        t = table_of(ds, as, k - COUNT_TAIL_LEN);
        d = (t != NULL) ? &t->count : NULL;
    }
    return d;
}

/* ------------------------------------------------------------------ *
 * Defining
 * ------------------------------------------------------------------ */

const char* cfi_member_refused(const cf_def* d) {
    const char* why = NULL;

    if (!cfi_member_key_valid(d->key, strlen(d->key))) {
        why = "a '*' stands for the index of a table in a list: a whole segment, "
              "after the list's key and before the member's";
    } else if (d->list_mode == CF_LIST_APPEND) {
        why = "a list in a table of a list replaces the one below it, and is not "
              "appended to it";
    } else if ((d->aliases != NULL) || (d->replaced_by != NULL) ||
               (d->migrate_from_key != NULL)) {
        why = "a member of a table in a list has no alias and no other name";
    } else {
        /* a member */
    }
    return why;
}

/* The list of tables whose length the key is, or NULL. */
static const struct cf_member_table* table_measured(const cf_defset* ds,
                                                    const char* key, size_t n) {
    return ((n > COUNT_TAIL_LEN) &&
            (memcmp(&key[n - COUNT_TAIL_LEN], COUNT_TAIL, COUNT_TAIL_LEN) == 0))
               ? table_of(ds, key, n - COUNT_TAIL_LEN)
               : NULL;
}

/* Whether a definition may stand beside those of the elements of the list at
   key[0, list): only one of the list's length may. */
static cf_bool beside_elements(const cf_def* d, size_t list) {
    const char* rest = &d->key[list];

    return ((rest[0] == '.') && ((rest[1] == '*') || ((strcmp(rest, COUNT_TAIL) == 0) &&
                                                      (d->type == CF_TYPE_INT) &&
                                                      (d->list_mode == CF_LIST_NONE))))
               ? CF_TRUE
               : CF_FALSE;
}

cf_bool cfi_member_clash(const cf_defset* ds, const cf_def* d) {
    const char*  key   = d->key;
    const size_t n     = strlen(key);
    cf_bool      clash = CF_FALSE;
    size_t       from  = 0u;

    /* The lists there are, and this key at one or under it. */
    while (!clash && (ds->tables != NULL) && (from < n)) {
        const size_t to = segment_end(key, n, from);

        clash = ((table_of(ds, key, to) != NULL) && !beside_elements(d, to)) ? CF_TRUE
                                                                             : CF_FALSE;
        from  = to + 1u;
    }
    /* The lists this key makes, and the keys there are. */
    from = 0u;
    while (!clash && (from < n)) {
        const size_t to = segment_end(key, n, from);

        if ((key[from] == '*') && (table_of(ds, key, from - 1u) == NULL)) {
            size_t i;

            for (i = 0u; !clash && (i < ds->count); ++i) {
                const cf_def* other = &ds->defs[i];
                const char*   k     = other->key;

                clash = ((strncmp(k, key, from - 1u) == 0) &&
                         ((k[from - 1u] == '\0') || (k[from - 1u] == '.')) &&
                         !beside_elements(other, from - 1u))
                            ? CF_TRUE
                            : CF_FALSE;
            }
        }
        from = to + 1u;
    }
    return clash;
}

/* "upstream.*", which opens the tables of a list, is a member's key without
   the member. */
cf_bool cfi_member_prefix_valid(const char* prefix, size_t n) {
    char key[CF_KEY_MAX];

    if ((n + sizeof ".x") > sizeof key) {
        return CF_FALSE;
    }
    (void)memcpy(key, prefix, n);
    (void)memcpy(&key[n], ".x", sizeof ".x");
    return cfi_member_key_valid(key, n + sizeof ".x" - 1u);
}

cf_bool cfi_member_defined(cf_defset* ds, const char* key) {
    const size_t n    = strlen(key);
    size_t       from = 0u;

    while (from < n) {
        const size_t to = segment_end(key, n, from);

        if ((key[from] == '*') && (table_of(ds, key, from - 1u) == NULL)) {
            const size_t            len = from - 1u;
            struct cf_member_table* t =
                (struct cf_member_table*)cf_arena_calloc(ds->arena, sizeof *t);
            char* length = (char*)cf_arena_alloc(ds->arena, len + sizeof COUNT_TAIL);

            if ((t == NULL) || (length == NULL)) {
                return CF_FALSE;
            }
            (void)memcpy(length, key, len);
            (void)memcpy(&length[len], COUNT_TAIL, sizeof COUNT_TAIL);
            cf_def_init(&t->count, CF_TYPE_INT, length);
            t->count.has_range = CF_TRUE;
            t->count.imin      = 0;
            t->count.imax      = CF_I64_MAX;
            t->keylen          = len;
            t->next            = ds->tables;
            ds->tables         = t;
        }
        from = to + 1u;
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Applying
 * ------------------------------------------------------------------ */

/* The first definition under "<list>.*.", which is `n` bytes of `pattern`:
   they follow one another when the set is sealed. */
static size_t members_from(const cf_defset* ds, const char* pattern, size_t n) {
    size_t lo = 0u;
    size_t hi = ds->sealed ? ds->count : 0u;

    while (lo < hi) {
        const size_t mid = lo + ((hi - lo) / 2u);
        const char*  key = ds->defs[mid].key;

        if (cf_key_cmp(key, strlen(key), pattern, n) < 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* The next definition from *i that is of a value every element has, and not
   of one in a list the element has in turn; NULL after the last. */
static const cf_def* member_next(const cf_defset* ds, const char* pattern, size_t n,
                                 size_t* i) {
    const cf_def* found = NULL;

    while ((found == NULL) && (*i < ds->count)) {
        const cf_def* d = &ds->defs[*i];

        if (strncmp(d->key, pattern, n) == 0) {
            if (strchr(&d->key[n], '*') == NULL) {
                found = d;
            }
        } else if (ds->sealed) {
            *i = ds->count;
            break;
        } else {
            /* unsealed, they are in any order */
        }
        ++*i;
    }
    return found;
}

/* An element of a contract's list, as a walk over the key space meets it:
   key[0, end) is "<list>.<index>." and `pattern` the same with "*". */
typedef struct member_at {
    const char*     key;
    size_t          keylen;
    const cf_entry* before; /* the entry of the walk's last step, or NULL */
    size_t          from;   /* where the walk goes on in the key */
    size_t          list;   /* the length of the list's own key */
    size_t          end;
    char            pattern[CF_KEY_MAX];
    size_t          patlen;
} member_at;

static cf_bool shares(const cf_entry* a, const char* key, size_t n) {
    return ((a != NULL) && (a->keylen >= n) && (memcmp(a->key, key, n) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

/* The element that ends at key[to], when its list has a contract. */
static cf_bool element_at(const cf_defset* ds, member_at* m, size_t from, size_t to) {
    m->patlen = cfi_member_pattern(m->key, to, m->pattern, sizeof m->pattern - 1u);
    if ((m->patlen <= 2u) || (table_of(ds, m->pattern, m->patlen - 2u) == NULL)) {
        return CF_FALSE;
    }
    m->pattern[m->patlen] = '.';
    ++m->patlen;
    m->pattern[m->patlen] = '\0';
    m->list               = from - 1u;
    m->end                = to + 1u;
    return CF_TRUE;
}

/* The next element of a list with a contract that the entry is the first
   of. The entries are in the order of their keys, so those of one element
   follow one another. */
static cf_bool element_next(const cf_defset* ds, member_at* m) {
    cf_bool found = CF_FALSE;

    while (!found && (m->from < m->keylen)) {
        const size_t from = m->from;
        const size_t to   = segment_end(m->key, m->keylen, from);

        m->from = to + 1u;
        if ((from != 0u) && (to < m->keylen) && segment_index(m->key, from, to) &&
            !shares(m->before, m->key, to + 1u)) {
            found = element_at(ds, m, from, to);
        }
    }
    return found;
}

static void element_start(member_at* m, const cf_entry* e, const cf_entry* before) {
    m->key    = e->key;
    m->keylen = e->keylen;
    m->before = before;
    m->from   = 0u;
}

/* The key of member `d` in the element, or 0 when it has no room. */
static size_t element_key(const member_at* m, const cf_def* d, char* key, size_t cap) {
    const size_t n = cf_fmt(key, cap, "%S%s", m->key, m->end, &d->key[m->patlen]);

    return (n < cap) ? n : 0u;
}

cf_bool cfi_table_length(const cf_defset* ds, const cf_def* d) {
    return (table_measured(ds, d->key, strlen(d->key)) != NULL) ? CF_TRUE : CF_FALSE;
}

/* Whether `e` is the length of a list of tables. */
static cf_bool is_length(const cf_defset* ds, const cf_entry* e) {
    char   pattern[CF_KEY_MAX];
    size_t n;

    if (table_measured(ds, e->key, e->keylen) != NULL) {
        return CF_TRUE;
    }
    n = cfi_member_pattern(e->key, e->keylen, pattern, sizeof pattern);
    return ((n != 0u) && (table_measured(ds, pattern, n) != NULL)) ? CF_TRUE : CF_FALSE;
}

/* The length of a list of tables that `e` is, as its winner has it, before
   or after that is an integer; 0 when it is none, or is not one yet. */
static cf_u64 table_count(const cf_defset* ds, const cf_entry* e) {
    cf_value v;

    if ((e->selected == NULL) || !is_length(ds, e)) {
        return 0u;
    }
    v = e->selected->value;
    if ((v.type == CF_TYPE_TEXT) && ((e->selected->flags & CF_CAND_TEXTUAL) != 0u) &&
        !cf_value_infer(v.u.t.p, v.u.t.n, &v)) {
        return 0u;
    }
    return ((v.type == CF_TYPE_INT) && (v.u.i > 0)) ? (cf_u64)v.u.i : 0u;
}

/* The elements that have an entry under a list's length, and a value where
   that is asked. */
static size_t elements_of(const cf_keyspace* ks, const cf_entry* length,
                          cf_bool valued) {
    const size_t    n     = length->keylen - (COUNT_TAIL_LEN - 1u);
    size_t          k     = cf_ks_lower_bound(ks, length->key, n);
    size_t          found = 0u;
    const cf_entry* last  = NULL;
    const cf_entry* e     = cf_ks_at(ks, k);

    while ((e != NULL) && shares(length, e->key, n) && (e->keylen >= n)) {
        const size_t to = segment_end(e->key, e->keylen, n);

        if ((!valued || (e->selected != NULL)) && segment_index(e->key, n, to)) {
            if (!shares(last, e->key, (to < e->keylen) ? (to + 1u) : to)) {
                ++found;
            }
            last = e;
        }
        ++k;
        e = cf_ks_at(ks, k);
    }
    return found;
}

/* A walk over the elements of a list that no source gave a member of, "{}" in
   a document: `key` is "<list>.<index>." of the one it is at. */
typedef struct empty_walk {
    member_at m;
    char      key[CF_KEY_MAX];
    cf_u64    index;
    cf_u64    count;
} empty_walk;

/* Such elements in one configuration: a length is a few bytes, and this is
   the most that it can ask for. */
#define EMPTY_TABLES_MAX 4096u

static void empty_start(const cf_keyspace* ks, const cf_defset* ds,
                        const cf_entry* length, size_t* room, empty_walk* w) {
    const cf_u64 count = table_count(ds, length);
    const size_t found = (count != 0u) ? elements_of(ks, length, CF_FALSE) : 0u;

    w->index = 0u;
    w->count = 0u;
    if ((count > (cf_u64)found) && ((count - (cf_u64)found) <= (cf_u64)*room)) {
        *room -= (size_t)(count - (cf_u64)found);
        w->count = count;
    }
}

static cf_bool empty_next(const cf_keyspace* ks, const cf_defset* ds,
                          const cf_entry* length, empty_walk* w) {
    const size_t list = length->keylen - COUNT_TAIL_LEN;
    cf_bool      next = CF_FALSE;

    while (!next && (w->index < w->count)) {
        const size_t n =
            cf_fmt(w->key, sizeof w->key, "%S.%U.", length->key, list, w->index);

        if (n >= sizeof w->key) {
            w->index = w->count;
        } else {
            const cf_entry* e = cf_ks_at(ks, cf_ks_lower_bound(ks, w->key, n - 1u));

            ++w->index;
            if (!((e != NULL) && (e->keylen == (n - 1u)) &&
                  shares(e, w->key, n - 1u)) &&
                !shares(cf_ks_at(ks, cf_ks_lower_bound(ks, w->key, n)), w->key, n)) {
                w->m.key    = w->key;
                w->m.keylen = n;
                next        = element_at(ds, &w->m, list + 1u, n - 1u);
            }
        }
    }
    return next;
}

static cf_bool has_default(const cf_keyspace* ks, const char* key, size_t n) {
    const cf_entry*     e = cf_ks_find(ks, key, n);
    const cf_candidate* c = (e != NULL) ? e->chain : NULL;

    while ((c != NULL) && ((c->flags & CF_CAND_DEFAULT) == 0u)) {
        c = c->next;
    }
    return (c != NULL) ? CF_TRUE : CF_FALSE;
}

static cf_bool default_add(cf_keyspace* ks, const char* key, size_t n,
                           const cf_value* v) {
    return (has_default(ks, key, n) ||
            cf_ks_add_default(ks, key, n, CFI_DEFAULT_RANK, v))
               ? CF_TRUE
               : CF_FALSE;
}

/* The default of member `d` in an element; a list's are its values and their
   count, as cf_defaults_load gives those of a list that is in no table. */
static cf_bool member_default(cf_keyspace* ks, const member_at* m, const cf_def* d) {
    char     key[CF_KEY_MAX];
    size_t   n = element_key(m, d, key, sizeof key);
    size_t   i;
    size_t   k;
    cf_value count;

    if (n == 0u) {
        return CF_FALSE;
    }
    if (d->list_mode == CF_LIST_NONE) {
        return default_add(ks, key, n, &d->default_value);
    }
    for (i = 0u; i < d->list_default_count; ++i) {
        k = cf_fmt(&key[n], sizeof key - n, ".%zu", i);
        if ((k >= (sizeof key - n)) ||
            !default_add(ks, key, n + k, &d->list_defaults[i])) {
            return CF_FALSE;
        }
    }
    k = cf_fmt(&key[n], sizeof key - n, COUNT_TAIL);
    cf_value_int(&count, (cf_i64)d->list_default_count);
    return ((k < (sizeof key - n)) && default_add(ks, key, n + k, &count)) ? CF_TRUE
                                                                           : CF_FALSE;
}

static cf_bool element_defaults(cf_keyspace* ks, const cf_defset* ds,
                                const member_at* m, cf_error* err) {
    size_t        k  = members_from(ds, m->pattern, m->patlen);
    const cf_def* d  = member_next(ds, m->pattern, m->patlen, &k);
    cf_bool       ok = CF_TRUE;

    /* The entries that are walked stay as they are until all is resolved
       again. */
    ks->resolved = CF_FALSE;
    while (ok && (d != NULL)) {
        if (d->has_default && !member_default(ks, m, d)) {
            ok = cf_error_set(err, CF_E_MEMORY, d->key, NULL,
                              "no room for the defaults of a list's tables");
        }
        d = member_next(ds, m->pattern, m->patlen, &k);
    }
    ks->resolved = CF_TRUE;
    return ok;
}

cf_bool cfi_members_defaults(cf_keyspace* ks, const cf_defset* ds, cf_error* err) {
    const size_t count  = cf_ks_count(ks);
    const size_t before = cf_ks_candidate_count(ks);
    size_t       room   = EMPTY_TABLES_MAX;
    member_at    m;
    empty_walk   w;
    size_t       i;

    for (i = 0u; i < count; ++i) {
        const cf_entry* e = cf_ks_at(ks, i);

        element_start(&m, e, (i != 0u) ? cf_ks_at(ks, i - 1u) : NULL);
        while (element_next(ds, &m)) {
            if (!element_defaults(ks, ds, &m, err)) {
                return CF_FALSE;
            }
        }
        empty_start(ks, ds, e, &room, &w);
        while (empty_next(ks, ds, e, &w)) {
            if (!element_defaults(ks, ds, &w.m, err)) {
                return CF_FALSE;
            }
        }
    }
    if (cf_ks_candidate_count(ks) != before) {
        ks->resolved = CF_FALSE;
        if (!cf_ks_resolve(ks)) {
            return cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                                "no room for the defaults of a list's tables");
        }
    }
    return CF_TRUE;
}

/* Whether `e` is the length of a list with a contract, settled. */
static cf_bool table_length(const cf_defset* ds, const cf_entry* e) {
    return ((e->selected != NULL) && (e->selected->value.type == CF_TYPE_INT) &&
            is_length(ds, e))
               ? CF_TRUE
               : CF_FALSE;
}

/* Whether `c` is of a source under the one that `list` is of. */
static cf_bool is_below(const cf_candidate* c, const cf_candidate* list) {
    if ((c->flags & (CF_CAND_DEFAULT | CF_CAND_PINNED)) != 0u) {
        return CF_FALSE;
    }
    if ((list->flags & CF_CAND_PINNED) != 0u) {
        return CF_TRUE; /* the running list, kept whole until a restart */
    }
    return ((c->source > list->source) ||
            ((c->source == list->source) && (c->origin < list->origin)))
               ? CF_TRUE
               : CF_FALSE;
}

static void drop_below(cf_entry* e, const cf_candidate* list) {
    cf_candidate* c;
    cf_candidate* chosen = NULL;

    for (c = e->chain; c != NULL; c = c->next) {
        if (cf_outcome_can_win(c->outcome)) {
            if (is_below(c, list)) {
                c->outcome = CF_OUT_TRUNCATED;
                c->reason  = "of a list that a source above it replaces";
            } else if (chosen == NULL) {
                c->outcome = CF_OUT_SELECTED;
                chosen     = c;
            } else {
                c->outcome = CF_OUT_SHADOWED;
            }
        }
    }
    e->selected = chosen;
}

/* A list comes whole from the source that has its length: a member that an
   element there leaves out is not taken from the element of the same index
   in a source below, which is another. What is above it changes members. An
   outer list's length sorts after those in it, so it is met first. */
void cfi_members_own(cf_keyspace* ks, const cf_defset* ds) {
    size_t i = cf_ks_count(ks);

    while (i > 0u) {
        const cf_entry* length;

        --i;
        length = cf_ks_at(ks, i);
        if (table_length(ds, length)) {
            const size_t n = length->keylen - (COUNT_TAIL_LEN - 1u);
            size_t       k = cf_ks_lower_bound(ks, length->key, n);
            cf_entry*    e = cf_ks_at_mut(ks, k);

            while ((e != NULL) && shares(length, e->key, n)) {
                if ((e->keylen > n) && cf_is_digit((unsigned char)e->key[n])) {
                    drop_below(e, length->selected);
                }
                ++k;
                e = cf_ks_at_mut(ks, k);
            }
        }
    }
}

/* What is asked of the members of one element when all of them are read: a
   required one has a value, and a list has the elements its length says. */
static cf_bool element_whole(const cf_keyspace* ks, const cf_defset* ds,
                             const member_at* m, cf_bool open, const char* at,
                             cf_apply_report* report, cfi_errors* errors,
                             cf_error* err) {
    size_t        k = members_from(ds, m->pattern, m->patlen);
    const cf_def* d = member_next(ds, m->pattern, m->patlen, &k);

    for (; d != NULL; d = member_next(ds, m->pattern, m->patlen, &k)) {
        char            key[CF_KEY_MAX];
        size_t          n = element_key(m, d, key, sizeof key);
        const cf_entry* e;
        cf_bool         ok = CF_TRUE;

        if (d->list_mode != CF_LIST_NONE) {
            char    length[CF_KEY_MAX];
            cf_def  here         = *d;
            cf_bool default_used = CF_FALSE;

            here.key = key;
            n        = cf_fmt(length, sizeof length, "%s.count", key);
            e        = cf_ks_find(ks, length, (n < sizeof length) ? n : 0u);
            if (!cfi_entry_failed(e)) {
                ok = cfi_list_whole(ks, &here, e, &default_used, err);
            }
            report->defaults_used += default_used ? 1u : 0u;
        } else {
            e = cf_ks_find(ks, key, n);
        }
        if (ok && !open && ((d->flags & CF_REQUIRED) != 0u) &&
            ((e == NULL) || (e->selected == NULL)) && !cfi_entry_failed(e)) {
            ok = cf_error_set(err, CF_E_REQUIRED, key, at,
                              "'%s' is required and has no value", key);
        }
        if (!ok && !cfi_errors_keep(errors, err)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* A list has its length and as many elements; one that no source gave a
   member of is a table still. */
static cf_bool table_whole(const cf_keyspace* ks, const cf_defset* ds,
                           const cf_entry* length, cf_bool open, size_t* room,
                           cf_apply_report* report, cfi_errors* errors, cf_error* err) {
    const cf_i64 count = length->selected->value.u.i;
    const size_t found = elements_of(ks, length, CF_TRUE);
    empty_walk   w;

    if ((cf_u64)found == (cf_u64)count) {
        return CF_TRUE;
    }
    empty_start(ks, ds, length, room, &w);
    if (w.count == 0u) {
        (void)cf_error_set(err, CF_E_VALIDATE, length->key, length->selected->at,
                           "'%s' is %I, and %zu elements have a value", length->key,
                           count, found);
        return cfi_errors_keep(errors, err);
    }
    while (empty_next(ks, ds, length, &w)) {
        if (!element_whole(ks, ds, &w.m, open, length->selected->at, report, errors,
                           err)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* An element without its list's length. */
static cf_bool table_unmeasured(const cf_keyspace* ks, const member_at* m,
                                const cf_entry* e, cfi_errors* errors, cf_error* err) {
    char            key[CF_KEY_MAX];
    const size_t    n      = cf_fmt(key, sizeof key, "%S.count", e->key, m->list);
    const cf_entry* length = (n < sizeof key) ? cf_ks_find(ks, key, n) : NULL;

    if (((length != NULL) && (length->selected != NULL)) || cfi_entry_failed(length)) {
        return CF_TRUE;
    }
    (void)cf_error_set(err, CF_E_VALIDATE, key, e->selected->at,
                       "'%s' has no value: a list with elements has its length there",
                       key);
    return cfi_errors_keep(errors, err);
}

cf_bool cfi_members_whole(const cf_keyspace* ks, const cf_defset* ds, cf_bool open,
                          cf_apply_report* report, cfi_errors* errors, cf_error* err) {
    const cf_entry* before = NULL;
    size_t          room   = EMPTY_TABLES_MAX;
    member_at       m;
    size_t          i;

    for (i = 0u; i < cf_ks_count(ks); ++i) {
        const cf_entry* e = cf_ks_at(ks, i);
        const cf_def*   d;

        if (e->selected == NULL) {
            continue;
        }
        element_start(&m, e, before);
        while (element_next(ds, &m)) {
            if ((!shares(before, e->key, m.list + 1u) &&
                 !table_unmeasured(ks, &m, e, errors, err)) ||
                !element_whole(ks, ds, &m, open, e->selected->at, report, errors,
                               err)) {
                return CF_FALSE;
            }
        }
        d = ((e->selected->flags & CF_CAND_DEFAULT) != 0u)
                ? cfi_member_find(ds, e->key, e->keylen)
                : NULL;
        if ((d != NULL) && (cf_defset_list(ds, e->key, e->keylen) == NULL)) {
            ++report->defaults_used;
        }
        if (table_length(ds, e) &&
            !table_whole(ks, ds, e, open, &room, report, errors, err)) {
            return CF_FALSE;
        }
        before = e;
    }
    return CF_TRUE;
}
