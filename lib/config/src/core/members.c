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
    } else if (d->list_mode != CF_LIST_NONE) {
        why = "a member of a table in a list is one value, not a list";
    } else if ((d->aliases != NULL) || (d->replaced_by != NULL) ||
               (d->migrate_from_key != NULL)) {
        why = "a member of a table in a list has no alias and no other name";
    } else {
        /* a member */
    }
    return why;
}

/* Whether a definition's key is a list of tables, or under one and of no
   element: `key` against the lists there are. */
static cf_bool under_table(const cf_defset* ds, const char* key, size_t list) {
    const size_t n = strlen(key);

    return ((table_of(ds, key, list) != NULL) &&
            ((list == n) || (key[list + 1u] != '*')))
               ? CF_TRUE
               : CF_FALSE;
}

cf_bool cfi_member_clash(const cf_defset* ds, const char* key) {
    const size_t n     = strlen(key);
    cf_bool      clash = CF_FALSE;
    size_t       from  = 0u;

    /* The lists there are, and this key at one or under it. */
    while (!clash && (ds->tables != NULL) && (from < n)) {
        const size_t to = segment_end(key, n, from);

        clash = under_table(ds, key, to);
        from  = to + 1u;
    }
    /* The lists this key makes, and the keys there are. */
    from = 0u;
    while (!clash && (from < n)) {
        const size_t to = segment_end(key, n, from);

        if ((key[from] == '*') && (table_of(ds, key, from - 1u) == NULL)) {
            size_t i;

            for (i = 0u; !clash && (i < ds->count); ++i) {
                const char* k = ds->defs[i].key;

                clash = ((strncmp(k, key, from - 1u) == 0) &&
                         ((k[from - 1u] == '\0') || (k[from - 1u] == '.')))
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
    const cf_entry* e;
    const cf_entry* before; /* the entry of the walk's last step, or NULL */
    size_t          from;   /* where the walk goes on in e's key */
    size_t          list;   /* the length of the list's own key */
    size_t          end;
    char            pattern[CF_KEY_MAX];
    size_t          patlen;
} member_at;

static cf_bool shares(const cf_entry* a, const cf_entry* b, size_t n) {
    return ((a != NULL) && (a->keylen >= n) && (b->keylen >= n) &&
            (memcmp(a->key, b->key, n) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

/* The next element of a list with a contract that m->e is the first entry
   of. The entries are in the order of their keys, so those of one element
   follow one another. */
static cf_bool element_next(const cf_defset* ds, member_at* m) {
    cf_bool found = CF_FALSE;

    while (!found && (m->from < m->e->keylen)) {
        const size_t from = m->from;
        const size_t to   = segment_end(m->e->key, m->e->keylen, from);

        m->from = to + 1u;
        if ((from != 0u) && (to < m->e->keylen) && segment_index(m->e->key, from, to) &&
            !shares(m->before, m->e, to + 1u)) {
            m->patlen =
                cfi_member_pattern(m->e->key, to, m->pattern, sizeof m->pattern - 1u);
            if ((m->patlen > 2u) &&
                (table_of(ds, m->pattern, m->patlen - 2u) != NULL)) {
                m->pattern[m->patlen] = '.';
                ++m->patlen;
                m->pattern[m->patlen] = '\0';
                m->list               = from - 1u;
                m->end                = to + 1u;
                found                 = CF_TRUE;
            }
        }
    }
    return found;
}

static void element_start(member_at* m, const cf_entry* e, const cf_entry* before) {
    m->e      = e;
    m->before = before;
    m->from   = 0u;
}

/* The key of member `d` in the element, or 0 when it has no room. */
static size_t element_key(const member_at* m, const cf_def* d, char* key, size_t cap) {
    const size_t n = cf_fmt(key, cap, "%S%s", m->e->key, m->end, &d->key[m->patlen]);

    return (n < cap) ? n : 0u;
}

static cf_bool has_default(const cf_keyspace* ks, const char* key, size_t n) {
    const cf_entry*     e = cf_ks_find(ks, key, n);
    const cf_candidate* c = (e != NULL) ? e->chain : NULL;

    while ((c != NULL) && ((c->flags & CF_CAND_DEFAULT) == 0u)) {
        c = c->next;
    }
    return (c != NULL) ? CF_TRUE : CF_FALSE;
}

cf_bool cfi_members_defaults(cf_keyspace* ks, const cf_defset* ds, cf_error* err) {
    const size_t count  = cf_ks_count(ks);
    const size_t before = cf_ks_candidate_count(ks);
    member_at    m;
    size_t       i;

    for (i = 0u; i < count; ++i) {
        element_start(&m, cf_ks_at(ks, i), (i != 0u) ? cf_ks_at(ks, i - 1u) : NULL);
        while (element_next(ds, &m)) {
            size_t        k = members_from(ds, m.pattern, m.patlen);
            const cf_def* d = member_next(ds, m.pattern, m.patlen, &k);

            for (; d != NULL; d = member_next(ds, m.pattern, m.patlen, &k)) {
                char         key[CF_KEY_MAX];
                const size_t n = element_key(&m, d, key, sizeof key);
                cf_bool      added;

                if (!d->has_default || has_default(ks, key, n)) {
                    continue;
                }
                /* The entries that are walked stay as they are until all is
                   resolved again. */
                ks->resolved = CF_FALSE;
                added = ((n != 0u) && cf_ks_add_default(ks, key, n, CFI_DEFAULT_RANK,
                                                        &d->default_value))
                            ? CF_TRUE
                            : CF_FALSE;
                ks->resolved = CF_TRUE;
                if (!added) {
                    return cf_error_set(err, CF_E_MEMORY, d->key, NULL,
                                        "no room for the defaults of a list's tables");
                }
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

/* The length of a list with a contract, settled: `e` is its entry. */
static cf_bool table_length(const cf_defset* ds, const cf_entry* e) {
    const cf_def* d = NULL;

    if ((e->selected != NULL) && (e->selected->value.type == CF_TYPE_INT) &&
        (e->keylen > COUNT_TAIL_LEN) &&
        (memcmp(&e->key[e->keylen - COUNT_TAIL_LEN], COUNT_TAIL, COUNT_TAIL_LEN) ==
         0)) {
        const struct cf_member_table* t = ds->tables;

        d = cfi_member_find(ds, e->key, e->keylen);
        while ((t != NULL) && (&t->count != d)) {
            t = t->next;
        }
        d = (t != NULL) ? d : NULL;
    }
    return (d != NULL) ? CF_TRUE : CF_FALSE;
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

            while ((e != NULL) && shares(length, e, n)) {
                if ((e->keylen > n) && cf_is_digit((unsigned char)e->key[n])) {
                    drop_below(e, length->selected);
                }
                ++k;
                e = cf_ks_at_mut(ks, k);
            }
        }
    }
}

/* The required members of one element. */
static cf_bool element_whole(const cf_keyspace* ks, const cf_defset* ds,
                             const member_at* m, cfi_errors* errors, cf_error* err) {
    size_t        k = members_from(ds, m->pattern, m->patlen);
    const cf_def* d = member_next(ds, m->pattern, m->patlen, &k);

    for (; d != NULL; d = member_next(ds, m->pattern, m->patlen, &k)) {
        char            key[CF_KEY_MAX];
        const cf_entry* e;

        if ((d->flags & CF_REQUIRED) == 0u) {
            continue;
        }
        e = cf_ks_find(ks, key, element_key(m, d, key, sizeof key));
        if (((e == NULL) || (e->selected == NULL)) && !cfi_entry_failed(e)) {
            (void)cf_error_set(err, CF_E_REQUIRED, key, m->e->selected->at,
                               "'%s' is required and has no value", key);
            if (!cfi_errors_keep(errors, err)) {
                return CF_FALSE;
            }
        }
    }
    return CF_TRUE;
}

/* The elements that have a value under a list's length. */
static size_t elements_of(const cf_keyspace* ks, const cf_entry* length) {
    const size_t    n     = length->keylen - (COUNT_TAIL_LEN - 1u);
    size_t          k     = cf_ks_lower_bound(ks, length->key, n);
    size_t          found = 0u;
    const cf_entry* last  = NULL;
    const cf_entry* e     = cf_ks_at(ks, k);

    while ((e != NULL) && shares(length, e, n)) {
        const size_t to = segment_end(e->key, e->keylen, n);

        if ((e->selected != NULL) && segment_index(e->key, n, to)) {
            if (!shares(last, e, (to < e->keylen) ? (to + 1u) : to)) {
                ++found;
            }
            last = e;
        }
        ++k;
        e = cf_ks_at(ks, k);
    }
    return found;
}

cf_bool cfi_members_whole(const cf_keyspace* ks, const cf_defset* ds, cf_bool open,
                          cf_apply_report* report, cfi_errors* errors, cf_error* err) {
    const cf_entry* before = NULL;
    member_at       m;
    size_t          i;

    for (i = 0u; i < cf_ks_count(ks); ++i) {
        const cf_entry* e = cf_ks_at(ks, i);

        if (e->selected == NULL) {
            continue;
        }
        element_start(&m, e, before);
        while (element_next(ds, &m)) {
            if (!shares(before, e, m.list + 1u)) {
                char            key[CF_KEY_MAX];
                const size_t    n = cf_fmt(key, sizeof key, "%S.count", e->key, m.list);
                const cf_entry* length =
                    (n < sizeof key) ? cf_ks_find(ks, key, n) : NULL;

                if (((length == NULL) || (length->selected == NULL)) &&
                    !cfi_entry_failed(length)) {
                    (void)cf_error_set(err, CF_E_VALIDATE, key, e->selected->at,
                                       "'%s' has no value: a list with elements "
                                       "has its length there",
                                       key);
                    if (!cfi_errors_keep(errors, err)) {
                        return CF_FALSE;
                    }
                }
            }
            if (!open && !element_whole(ks, ds, &m, errors, err)) {
                return CF_FALSE;
            }
        }
        if (((e->selected->flags & CF_CAND_DEFAULT) != 0u) &&
            (cfi_member_find(ds, e->key, e->keylen) != NULL)) {
            ++report->defaults_used;
        }
        if (table_length(ds, e)) {
            const size_t found = elements_of(ks, e);

            if ((cf_u64)found != (cf_u64)e->selected->value.u.i) {
                (void)cf_error_set(err, CF_E_VALIDATE, e->key, e->selected->at,
                                   "'%s' is %I, and %zu elements have a value", e->key,
                                   e->selected->value.u.i, found);
                if (!cfi_errors_keep(errors, err)) {
                    return CF_FALSE;
                }
            }
        }
        before = e;
    }
    return CF_TRUE;
}
