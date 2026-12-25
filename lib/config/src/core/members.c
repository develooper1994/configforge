/*
 * members.c - a contract for the tables of a list (C-50, D-270), and for tables
 * whose names the user picks (D-290). C89.
 *
 * A definition whose key has a "*" for a segment, "upstream.*.host", is of
 * that member in every element of the list "upstream". A key is one of them
 * when its indices, written as "*", spell the definition's key: the look-up
 * turns the one into the other and finds it as it finds any. What an element
 * has not is filled in from the defaults before the contract is applied, and
 * what it has is held against the list's length and the required members
 * after it, when every winner is known.
 *
 * "server.<name>.host" is the same of a map: any segment under "server" is a
 * name, and is written as "<name>" to look the key up. What sources say of one
 * name adds up, member by member, as keys do anywhere: a map has no length, and
 * no source owns it.
 */

#include "configforge/cf_define.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

cf_bool cfi_member_key(const char* key) {
    return ((key != NULL) && ((strchr(key, '*') != NULL) || (strchr(key, '<') != NULL)))
               ? CF_TRUE
               : CF_FALSE;
}

#if CF_WITH_MEMBERS

cf_bool cfi_members_here(const char* key, cf_error* err) {
    (void)key;
    (void)err;
    return CF_TRUE;
}

#define COUNT_TAIL ".count"
#define COUNT_TAIL_LEN (sizeof(COUNT_TAIL) - 1u)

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

/* Whether key[from, to) is the word that stands for a name: "<name>". What is in
   it is looked at as a key is. */
static cf_bool segment_word(const char* key, size_t from, size_t to) {
    return (((to - from) > 2u) && (key[from] == '<') && (key[to - 1u] == '>'))
               ? CF_TRUE
               : CF_FALSE;
}

/* A "*" is a whole segment and neither the first nor the last, a "<name>" one that
   is not the first; what is left is a key with no index in it. */
cf_bool cfi_member_key_valid(const char* key, size_t n) {
    char   plain[CF_KEY_MAX];
    size_t from = 0u;

    if (n >= sizeof plain) {
        return CF_FALSE;
    }
    (void)memcpy(plain, key, n + 1u);
    while (from < n) {
        const size_t to = segment_end(key, n, from);

        if (segment_index(key, from, to) != CF_FALSE) {
            return CF_FALSE;
        }
        if (((to - from) == 1u) && (key[from] == '*')) {
            if ((from == 0u) || (to == n)) {
                return CF_FALSE;
            }
            plain[from] = 'x';
        } else if ((from != 0u) && segment_word(key, from, to)) {
            plain[from]    = 'x';
            plain[to - 1u] = 'x';
        } else {
            /* a name */
        }
        from = to + 1u;
    }
    return cf_key_valid(plain, n);
}

/* The list of tables or the map key[0, n). A list has what its length is, under
   "<list>.count"; a map "<map>.<name>", and no type. */
static const struct cf_list_projection* group_of(const cf_defset* ds, const char* key,
                                                 size_t n) {
    return cfi_lists_find(ds->tables, key, n);
}

static cf_bool is_map(const struct cf_list_projection* t) {
    return ((t != NULL) && (t->count.type == CF_TYPE_NULL)) ? CF_TRUE : CF_FALSE;
}

static cf_bool has_maps(const cf_defset* ds) {
    return ((ds->tables != NULL) && (ds->tables->maps != 0u)) ? CF_TRUE : CF_FALSE;
}

/* What the names of the map key[0, n) are written as, "<name>"; NULL where that is
   none. */
static const char* map_word(const cf_defset* ds, const char* key, size_t n) {
    const struct cf_list_projection* t = group_of(ds, key, n);

    return is_map(t) ? &t->count.key[t->keylen + 1u] : NULL;
}

/* `key` with each of its indices as "*" and each name in a map as its word, in
   `out`; its length, or 0 for one that has none or does not fit, which no
   definition's does. */
size_t cfi_member_pattern(const cf_defset* ds, const char* key, size_t n, char* out,
                          size_t cap) {
    const cf_bool maps  = has_maps(ds);
    size_t        from  = 0u;
    size_t        k     = 0u;
    cf_bool       found = CF_FALSE;

    while (from < n) {
        const size_t  to   = segment_end(key, n, from);
        const char*   word = (maps && (from != 0u)) ? map_word(ds, out, k) : NULL;
        const cf_bool index =
            ((word == NULL) && segment_index(key, from, to)) ? CF_TRUE : CF_FALSE;
        const size_t len = (word != NULL)        ? strlen(word)
                           : (index != CF_FALSE) ? 1u
                                                 : (to - from);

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
        } else if (word != NULL) {
            (void)memcpy(&out[k], word, len);
            found = CF_TRUE;
        } else {
            (void)memcpy(&out[k], &key[from], len);
        }
        k += len;
        from = to + 1u;
    }
    out[k] = '\0';
    return (found != CF_FALSE) ? k : 0u;
}

/* The list of tables key[0, n), or NULL. */
static const struct cf_list_projection* table_of(const cf_defset* ds, const char* list,
                                                 size_t n) {
    const struct cf_list_projection* t = group_of(ds, list, n);

    return is_map(t) ? NULL : t;
}

/* Whether key[0, n) has the names that a user picks under it, "count" being one. */
cf_bool cfi_member_map(const cf_defset* ds, const char* key, size_t n) {
    char   pattern[CF_KEY_MAX];
    size_t len;

    if (!has_maps(ds)) {
        return CF_FALSE;
    }
    len = cfi_member_pattern(ds, key, n, pattern, sizeof pattern);
    return (map_word(ds, (len != 0u) ? pattern : key, (len != 0u) ? len : n) != NULL)
               ? CF_TRUE
               : CF_FALSE;
}

cf_bool cfi_member_is(const cf_defset* ds, const char* def, const char* key, size_t n) {
    size_t i = 0u;
    size_t k = 0u;

    if ((ds->tables == NULL) || has_maps(ds)) {
        return CF_FALSE;
    }
    while (k < n) {
        const size_t to = segment_end(key, n, k);

        if (segment_index(key, k, to) != CF_FALSE) {
            k = (def[i] == '*') ? to : k;
            i += (k == to) ? 1u : 0u;
        } else {
            while ((k < to) && (def[i] == key[k]) && (def[i] != '\0')) {
                ++i;
                ++k;
            }
        }
        if ((k != to) || ((to < n) && (def[i] != '.'))) {
            return CF_FALSE;
        }
        i += (to < n) ? 1u : 0u;
        k = to + 1u;
    }
    return (def[i] == '\0') ? CF_TRUE : CF_FALSE;
}

const cf_def* cfi_member_find(const cf_defset* ds, const char* key, size_t n) {
    char                             pattern[CF_KEY_MAX];
    const struct cf_list_projection* t  = NULL;
    const char*                      as = key;
    const cf_def*                    d  = NULL;
    const size_t len = cfi_member_pattern(ds, key, n, pattern, sizeof pattern);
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
    const char*  why = NULL;
    const size_t n   = strlen(d->key);

    if (!cfi_member_key_valid(d->key, n)) {
        why = (strchr(d->key, '<') != NULL)
                  ? "a '<name>' stands for a name that the user picks: a whole segment "
                    "after the key of what is named"
                  : "a '*' stands for the index of a table in a list: a whole segment, "
                    "after the list's key and before the member's";
    } else if ((d->key[n - 1u] == '>') &&
               (d->has_default || ((d->flags & (unsigned)CF_REQUIRED) != 0u))) {
        why = "a value of each name has no default and is not required, for no name is "
              "known that lacks it";
    } else if (d->list_mode == CF_LIST_APPEND) {
        why = "a list in a table of a list replaces the one below it, and is not "
              "appended to it";
    } else if ((d->aliases != NULL) || (d->replaced_by != NULL) ||
               (d->migrate_from_key != NULL)) {
        why = "a key with a '*' or a '<name>' has no alias and no other name";
    } else {
        /* a member */
    }
    return why;
}

/* The list of tables whose length the key is, or NULL. */
static const struct cf_list_projection* table_measured(const cf_defset* ds,
                                                       const char* key, size_t n) {
    return ((n > COUNT_TAIL_LEN) &&
            (memcmp(&key[n - COUNT_TAIL_LEN], COUNT_TAIL, COUNT_TAIL_LEN) == 0))
               ? table_of(ds, key, n - COUNT_TAIL_LEN)
               : NULL;
}

/* Whether a definition may stand beside those of the elements of the list at
   key[0, list), where `word` is "*": only one of the list's length may. Of a map only
   those of its own word do, for any other name is one that a user may pick. */
static cf_bool beside_elements(const cf_def* d, size_t list, const char* word) {
    const char*  rest = &d->key[list];
    const size_t n    = segment_end(word, strlen(word), 0u);

    if (word[0] == '<') {
        return ((rest[0] == '.') && (strncmp(&rest[1], word, n) == 0) &&
                ((rest[1u + n] == '.') || (rest[1u + n] == '\0')))
                   ? CF_TRUE
                   : CF_FALSE;
    }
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
        const size_t                     to = segment_end(key, n, from);
        const struct cf_list_projection* t  = group_of(ds, key, to);

        clash = ((t != NULL) &&
                 !beside_elements(d, to, is_map(t) ? &t->count.key[to + 1u] : "*"))
                    ? CF_TRUE
                    : CF_FALSE;
        from  = to + 1u;
    }
    /* The lists this key makes, and the keys there are. */
    from = 0u;
    while (!clash && (from < n)) {
        const size_t to = segment_end(key, n, from);

        if (((key[from] == '*') || (key[from] == '<')) &&
            (group_of(ds, key, from - 1u) == NULL)) {
            size_t i;

            for (i = 0u; !clash && (i < ds->count); ++i) {
                const cf_def* other = &ds->defs[i];
                const char*   k     = other->key;

                clash = ((strncmp(k, key, from - 1u) == 0) &&
                         ((k[from - 1u] == '\0') || (k[from - 1u] == '.')) &&
                         !beside_elements(other, from - 1u, &key[from]))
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

/* The map key[0, n), whose word ends at key[to]. */
static cf_bool map_defined(cf_defset* ds, const char* key, size_t n, size_t to) {
    struct cf_list_projection* t =
        (struct cf_list_projection*)cf_arena_calloc(ds->arena, sizeof *t);
    const char* named = cf_arena_dup(ds->arena, key, to);

    if ((t == NULL) || (named == NULL)) {
        return CF_FALSE;
    }
    cf_def_init(&t->count, CF_TYPE_NULL, named);
    t->keylen = n;
    if (!cfi_lists_add(ds->arena, &ds->tables, t)) {
        return CF_FALSE;
    }
    ++ds->tables->maps;
    return CF_TRUE;
}

cf_bool cfi_member_defined(cf_defset* ds, const char* key) {
    const size_t n    = strlen(key);
    size_t       from = 0u;

    while (from < n) {
        const size_t to = segment_end(key, n, from);

        if ((key[from] == '<') && (group_of(ds, key, from - 1u) == NULL)) {
            if (!map_defined(ds, key, from - 1u, to)) {
                return CF_FALSE;
            }
        }
        if ((key[from] == '*') && (group_of(ds, key, from - 1u) == NULL)) {
            const size_t               len = from - 1u;
            struct cf_list_projection* t =
                (struct cf_list_projection*)cf_arena_calloc(ds->arena, sizeof *t);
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
            if (!cfi_lists_add(ds->arena, &ds->tables, t)) {
                return CF_FALSE;
            }
        }
        from = to + 1u;
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Applying
 * ------------------------------------------------------------------ */

/* The first definition under "<list>.*." or "<map>.<name>.", which is `n` bytes of
   `pattern`: they follow one another when the set is sealed. */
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
            if (cfi_member_key(&d->key[n]) == CF_FALSE) {
                found = d;
            }
        } else if (ds->sealed != CF_FALSE) {
            *i = ds->count;
            break;
        } else {
            /* unsealed, they are in any order */
        }
        ++*i;
    }
    return found;
}

/* An element of a contract's list or map, as a walk over the key space meets it:
   key[0, end) is "<list>.<index>." and `pattern` the same with "*". */
typedef struct member_at {
    const char* key;
    size_t      keylen;
    size_t      from; /* where the walk goes on in the key */
    size_t      list; /* the length of the list's own key */
    size_t      end;
    char        pattern[CF_KEY_MAX];
    size_t      patlen;
    cf_bool     named; /* in a map */
    const char* seen;  /* the key that `pattern` was made for, NULL for none */
    size_t      seen_from;
} member_at;

static cf_bool shares(const cf_entry* a, const char* key, size_t n) {
    return ((a != NULL) && (a->keylen >= n) && (memcmp(a->key, key, n) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

/* The element that ends at key[to], when its list or map has a contract. */
static cf_bool element_at(const cf_defset* ds, member_at* m, size_t from, size_t to) {
    size_t last;

    /* Another element of the list that the one before was of: all but the index is as
       it was. */
    if ((m->seen != NULL) && (m->seen_from == from) && !m->named &&
        (memcmp(m->seen, m->key, from) == 0) && segment_index(m->key, from, to)) {
        m->seen = m->key;
        m->list = from - 1u;
        m->end  = to + 1u;
        return CF_TRUE;
    }
    m->seen   = NULL;
    m->patlen = cfi_member_pattern(ds, m->key, to, m->pattern, sizeof m->pattern - 1u);
    last      = m->patlen;
    while ((last > 0u) && (m->pattern[last - 1u] != '.')) {
        --last;
    }
    if ((last < 2u) || ((m->pattern[last] != '*') && (m->pattern[last] != '<')) ||
        (group_of(ds, m->pattern, last - 1u) == NULL)) {
        return CF_FALSE;
    }
    m->named              = (m->pattern[last] == '<') ? CF_TRUE : CF_FALSE;
    m->pattern[m->patlen] = '.';
    ++m->patlen;
    m->pattern[m->patlen] = '\0';
    m->list               = from - 1u;
    m->end                = to + 1u;
    m->seen               = m->key;
    m->seen_from          = from;
    return CF_TRUE;
}

/* The element's entry of member `suffix`, or NULL: *at is the place of the element's
   first entry at the first call, and goes on from call to call, the members being
   asked for in the order of their names, which is the entries' too. */
static const cf_entry* member_entry(const cf_keyspace* ks, const member_at* m,
                                    const char* suffix, size_t* at) {
    const size_t n = strlen(suffix);
    int          r = -1;

    while ((*at < ks->count) && (r < 0) && shares(&ks->entries[*at], m->key, m->end)) {
        const cf_entry* e = &ks->entries[*at];

        r = cf_key_cmp(&e->key[m->end], e->keylen - m->end, suffix, n);
        *at += (r < 0) ? 1u : 0u;
    }
    return (r == 0) ? &ks->entries[*at] : NULL;
}

/* The next element of a list with a contract that the entry is the first
   of. The entries are in the order of their keys, so those of one element
   follow one another. */
static cf_bool element_next(const cf_defset* ds, member_at* m) {
    const cf_bool maps  = has_maps(ds);
    cf_bool       found = CF_FALSE;

    while (!found && (m->from < m->keylen)) {
        const size_t from = m->from;
        const size_t to   = segment_end(m->key, m->keylen, from);

        m->from = to + 1u;
        if ((from != 0u) && (to < m->keylen) &&
            (maps || segment_index(m->key, from, to))) {
            found = element_at(ds, m, from, to);
        }
    }
    return found;
}

static void element_start(member_at* m, const cf_entry* e, const cf_entry* before) {
    size_t i = 0u;

    m->key    = e->key;
    m->keylen = e->keylen;
    m->from   = 0u;
    /* The segments the entry before has too are of elements that were met. */
    while ((before != NULL) && (i < e->keylen) && (i < before->keylen) &&
           (e->key[i] == before->key[i])) {
        ++i;
        m->from = (e->key[i - 1u] == '.') ? i : m->from;
    }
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
cf_bool cfi_members_length(const cf_defset* ds, const cf_entry* e) {
    char   pattern[CF_KEY_MAX];
    size_t n;

    if ((e->keylen <= COUNT_TAIL_LEN) || (memcmp(&e->key[e->keylen - COUNT_TAIL_LEN],
                                                 COUNT_TAIL, COUNT_TAIL_LEN) != 0)) {
        return CF_FALSE;
    }
    if (table_measured(ds, e->key, e->keylen) != NULL) {
        return CF_TRUE;
    }
    n = cfi_member_pattern(ds, e->key, e->keylen, pattern, sizeof pattern);
    return ((n != 0u) && (table_measured(ds, pattern, n) != NULL)) ? CF_TRUE : CF_FALSE;
}

/* The length that `c` gives a list, before or after it is an integer; 0 when it
   is not one. */
static cf_u64 length_of(const cf_candidate* c) {
    cf_value v = c->value;

    if ((v.type == CF_TYPE_TEXT) && ((c->flags & CF_CAND_TEXTUAL) != 0u) &&
        !cf_value_infer(v.u.t.p, v.u.t.n, &v)) {
        return 0u;
    }
    return ((v.type == CF_TYPE_INT) && (v.u.i > 0)) ? (cf_u64)v.u.i : 0u;
}

/* Whether the index key[from, to) is below a length. */
static cf_bool index_below(const char* key, size_t from, size_t to, cf_u64 length) {
    cf_u64 index = 0u;
    size_t i;

    if ((to - from) > 19u) {
        return CF_FALSE; /* past what a length may be */
    }
    for (i = from; i < to; ++i) {
        index = (index * 10u) + ((cf_u64)(unsigned char)key[i] - (cf_u64)'0');
    }
    return (index < length) ? CF_TRUE : CF_FALSE;
}

/* The elements below `count` that have an entry under a list's length, and a value
   where that is asked. */
static size_t elements_of(const cf_keyspace* ks, const cf_entry* length, cf_u64 count,
                          cf_bool valued) {
    const size_t    n     = length->keylen - (COUNT_TAIL_LEN - 1u);
    size_t          k     = cf_ks_lower_bound(ks, length->key, n);
    size_t          found = 0u;
    const cf_entry* last  = NULL;
    size_t          met   = 0u; /* "<list>.<index>." of the last, when it has members */
    const cf_entry* e     = cf_ks_at(ks, k);

    while (shares(e, length->key, n) != CF_FALSE) {
        /* another member of the last one */
        const cf_bool more =
            ((met != 0u) && shares(e, last->key, met)) ? CF_TRUE : CF_FALSE;
        const size_t to =
            (more != CF_FALSE) ? e->keylen : segment_end(e->key, e->keylen, n);

        if ((more == CF_FALSE) && (!valued || (e->selected != NULL)) &&
            segment_index(e->key, n, to) && index_below(e->key, n, to, count)) {
            if (!shares(last, e->key, (to < e->keylen) ? (to + 1u) : to)) {
                ++found;
            }
            last = e;
            met  = (to < e->keylen) ? (to + 1u) : 0u;
        } else {
            /* another member of the last, or one that is not counted */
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
    cf_bool   valued; /* one with members that have no value is empty too */
} empty_walk;

/* Such elements in one configuration: a length is a few bytes, and this is
   the most that it can ask for. */
#define EMPTY_TABLES_MAX 4096u

static void empty_start(cf_u64 count, cf_bool valued, empty_walk* w) {
    w->index  = 0u;
    w->count  = count;
    w->valued = valued;
    w->m.seen = NULL; /* its key is written over for each element */
}

/* Whether the element key[0, n), which ends in a dot, has an entry of its own or of
   a member, and a value where that is asked. */
static cf_bool element_there(const cf_keyspace* ks, const char* key, size_t n,
                             cf_bool valued) {
    size_t          k = cf_ks_lower_bound(ks, key, n - 1u);
    const cf_entry* e = cf_ks_at(ks, k);
    cf_bool there = ((e != NULL) && (e->keylen == (n - 1u)) && shares(e, key, n - 1u) &&
                     (!valued || (e->selected != NULL)))
                        ? CF_TRUE
                        : CF_FALSE;

    k = cf_ks_lower_bound(ks, key, n);
    e = cf_ks_at(ks, k);
    while (!there && shares(e, key, n)) {
        there = (!valued || (e->selected != NULL)) ? CF_TRUE : CF_FALSE;
        ++k;
        e = cf_ks_at(ks, k);
    }
    return there;
}

static cf_bool empty_next(const cf_keyspace* ks, const cf_defset* ds,
                          const cf_entry* length, empty_walk* w) {
    cf_bool next = CF_FALSE;

    while (!next && (w->index < w->count)) {
        const size_t list = length->keylen - COUNT_TAIL_LEN;
        const size_t n =
            cf_fmt(w->key, sizeof w->key, "%S.%U.", length->key, list, w->index);

        if (n >= sizeof w->key) {
            w->index = w->count;
        } else {
            ++w->index;
            if (!element_there(ks, w->key, n, w->valued)) {
                w->m.key    = w->key;
                w->m.keylen = n;
                w->m.seen   = NULL;
                next        = element_at(ds, &w->m, list + 1u, n - 1u);
            }
        }
    }
    return next;
}

/* The length up to which the empty elements of the list are given their defaults,
   or 0. It is not settled yet: a winner that is refused leaves the list to a source
   below, whose length counts too. What is past the end in the end is cut. `room` is
   what the winners may ask for, `spare` the others. */
static cf_u64 empty_length(const cf_keyspace* ks, const cf_defset* ds,
                           const cf_entry* e, size_t* room, size_t* spare) {
    const cf_candidate* c;
    cf_u64              most = 0u;
    cf_u64              cost = 0u;

    if (!cfi_members_length(ds, e)) {
        return 0u;
    }
    for (c = e->chain; c != NULL; c = c->next) {
        const cf_u64 count = length_of(c);
        size_t*      from  = (c == e->selected) ? room : spare;

        if (count > most) {
            const cf_u64 empty = count - (cf_u64)elements_of(ks, e, count, CF_FALSE);

            if (empty <= (cf_u64)*from) {
                *from -= (size_t)empty;
                most = count;
                cost = empty;
            }
        }
    }
    return (cost != 0u) ? most : 0u;
}

static cf_bool has_default(const cf_entry* e) {
    const cf_candidate* c = (e != NULL) ? e->chain : NULL;

    while ((c != NULL) && ((c->flags & CF_CAND_DEFAULT) == 0u)) {
        c = c->next;
    }
    return (c != NULL) ? CF_TRUE : CF_FALSE;
}

/* One whose key is longer than this configuration's may be is not given, and asked
   for when it is known that the element is in the list. */
static cf_bool default_add(cf_keyspace* ks, const char* key, size_t n,
                           const cf_value* v) {
    return ((n > cfi_ks_key_limit(ks)) || has_default(cf_ks_find(ks, key, n)) ||
            cf_ks_add_default(ks, key, n, CFI_DEFAULT_RANK, v))
               ? CF_TRUE
               : CF_FALSE;
}

/* The default of member `d` in an element; a list's are its values and their
   count, as cf_defaults_load gives those of a list that is in no table. */
static cf_bool member_default(cf_keyspace* ks, const member_at* m, const cf_def* d,
                              size_t* at) {
    char     key[CF_KEY_MAX];
    size_t   n;
    size_t   i;
    size_t   k;
    cf_value count;

    if (d->list_mode == CF_LIST_NONE) {
        const cf_entry* e = member_entry(ks, m, &d->key[m->patlen], at);

        if (e != NULL) {
            /* Its key is there to be shared, and the value is the contract's. */
            return (has_default(e) ||
                    cfi_ks_add_kept_default(ks, e->key, e->keylen, CFI_DEFAULT_RANK,
                                            &d->default_value))
                       ? CF_TRUE
                       : CF_FALSE;
        }
    }
    n = element_key(m, d, key, sizeof key);
    if (n == 0u) {
        return CF_TRUE;
    }
    if (d->list_mode == CF_LIST_NONE) {
        return default_add(ks, key, n, &d->default_value);
    }
    for (i = 0u; i < d->list_default_count; ++i) {
        k = cf_fmt(&key[n], (sizeof key) - n, ".%zu", i);
        if ((k < ((sizeof key) - n)) &&
            !default_add(ks, key, n + k, &d->list_defaults[i])) {
            return CF_FALSE;
        }
    }
    k = cf_fmt(&key[n], (sizeof key) - n, COUNT_TAIL);
    cf_value_int(&count, (cf_i64)d->list_default_count);
    return ((k >= ((sizeof key) - n)) || default_add(ks, key, n + k, &count))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool element_defaults(cf_keyspace* ks, const cf_defset* ds,
                                const member_at* m, size_t entry, cf_error* err) {
    size_t        at = entry;
    size_t        k  = members_from(ds, m->pattern, m->patlen);
    const cf_def* d  = member_next(ds, m->pattern, m->patlen, &k);
    cf_bool       ok = CF_TRUE;

    /* The entries that are walked stay as they are until all is resolved
       again. */
    ks->resolved = CF_FALSE;
    while (ok && (d != NULL)) {
        if (d->has_default && !member_default(ks, m, d, &at)) {
            ok = cf_error_set(err, CF_E_MEMORY, d->key, NULL,
                              "no room for the defaults of a list's tables");
        }
        at = ds->sealed ? at : entry; /* unsealed, they are in any order */
        d  = member_next(ds, m->pattern, m->patlen, &k);
    }
    ks->resolved = CF_TRUE;
    return ok;
}

cf_bool cfi_members_defaults(cf_keyspace* ks, const cf_defset* ds, cf_error* err) {
    const size_t count  = cf_ks_count(ks);
    const size_t before = cf_ks_candidate_count(ks);
    size_t       room   = EMPTY_TABLES_MAX;
    size_t       spare  = EMPTY_TABLES_MAX;
    member_at    m;
    empty_walk   w;
    size_t       i;

    const cf_cand_rec* const was = ks->cands;

    m.seen = NULL;
    for (i = 0u; i < count; ++i) {
        const cf_entry* e = cf_ks_at(ks, i);

        element_start(&m, e, (i != 0u) ? cf_ks_at(ks, i - 1u) : NULL);
        while (element_next(ds, &m) != CF_FALSE) {
            if (!element_defaults(ks, ds, &m, i, err)) {
                return CF_FALSE;
            }
        }
        empty_start(empty_length(ks, ds, e, &room, &spare), CF_FALSE, &w);
        while (empty_next(ks, ds, e, &w) != CF_FALSE) {
            if (!element_defaults(ks, ds, &w.m, count, err)) {
                return CF_FALSE;
            }
        }
    }
    if (cf_ks_candidate_count(ks) != before) {
        ks->resolved = CF_FALSE;
        if (!cfi_ks_take_defaults(ks, before, was)) {
            return cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                                "no room for the defaults of a list's tables");
        }
    }
    return CF_TRUE;
}

/* Whether `e` is the length of a list with a contract, settled. */
static cf_bool table_length(const cf_defset* ds, const cf_entry* e) {
    return ((e->selected != NULL) && (e->selected->value.type == CF_TYPE_INT) &&
            cfi_members_length(ds, e))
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

/* What of `e` is not of the list whose settled length is `list`, or of any when that
   is NULL: what a source under the list's says, or a default for an element of a
   list or a map that nothing is left of. `why` is what explain() says of it. */
static void drop_others(const cf_keyspace* ks, const cf_defset* ds, cf_entry* e,
                        const cf_candidate* list, const char* why,
                        const cfi_names* names) {
    cf_candidate* c;
    cf_bool       dropped = CF_FALSE;

    for (c = e->chain; c != NULL; c = c->next) {
        if (cf_outcome_can_win(c->outcome) &&
            (((list != NULL) && is_below(c, list)) ||
             ((list == NULL) && ((c->flags & (unsigned)CF_CAND_DEFAULT) != 0u)))) {
            c->outcome = CF_OUT_TRUNCATED;
            c->reason  = why;
            dropped    = CF_TRUE;
        }
    }
    if (dropped != CF_FALSE) {
        cfi_entry_choose(e, cf_defset_find(ds, e->key, e->keylen), names,
                         cf_ks_arena(ks));
    }
}

/* Whether a source has a value under key[0, n), "<map>.<name>.": one of a list that
   is replaced, or that its policy refuses, is none, and a value that is refused for
   itself is one. */
static cf_bool name_given(const cf_keyspace* ks, const char* key, size_t n) {
    size_t          k     = cf_ks_lower_bound(ks, key, n);
    const cf_entry* e     = cf_ks_at(ks, k);
    cf_bool         given = CF_FALSE;

    while (!given && shares(e, key, n)) {
        const cf_candidate* c;

        for (c = e->chain; c != NULL; c = c->next) {
            if (((c->flags & (unsigned)CF_CAND_DEFAULT) == 0u) &&
                (c->outcome != CF_OUT_TRUNCATED) && (c->outcome != CF_OUT_NULL) &&
                ((c->outcome != CF_OUT_REJECTED) ||
                 (CF_CAND_REFUSAL(c) != CF_REFUSAL_NONE))) {
                given = CF_TRUE;
            }
        }
        ++k;
        e = cf_ks_at(ks, k);
    }
    return given;
}

/* The defaults of the names that no source has after all. */
static void names_own(cf_keyspace* ks, const cf_defset* ds, const cfi_names* names) {
    const cf_entry* before = NULL;
    member_at       m;
    size_t          i;

    m.seen = NULL;
    for (i = 0u; i < cf_ks_count(ks); ++i) {
        const cf_entry* e = cf_ks_at(ks, i);

        element_start(&m, e, before);
        while (element_next(ds, &m) != CF_FALSE) {
            if (m.named && !name_given(ks, e->key, m.end)) {
                size_t    k     = i;
                cf_entry* under = cf_ks_at_mut(ks, k);

                while (shares(under, e->key, m.end) != CF_FALSE) {
                    drop_others(ks, ds, under, NULL, "of a name that no source has",
                                names);
                    ++k;
                    under = cf_ks_at_mut(ks, k);
                }
            }
        }
        before = e;
    }
}

/* A list comes whole from the source that has its length: a member that an
   element there leaves out is not taken from the element of the same index
   in a source below, which is another. What is above it changes members. An
   outer list's length sorts after those in it, so it is met first, and a list
   in an element that is replaced has no length when it is met itself. */
void cfi_members_own(cf_keyspace* ks, const cf_defset* ds, const cfi_names* names) {
    size_t i = cf_ks_count(ks);

    while (i > 0u) {
        const cf_entry* length;

        --i;
        length = cf_ks_at(ks, i);
        if (((length->selected == NULL) ||
             (length->selected->value.type == CF_TYPE_INT)) &&
            cfi_members_length(ds, length)) {
            const size_t n = length->keylen - (COUNT_TAIL_LEN - 1u);
            size_t       k = cf_ks_lower_bound(ks, length->key, n);
            cf_entry*    e = cf_ks_at_mut(ks, k);

            while (shares(e, length->key, n) != CF_FALSE) {
                if ((e->keylen > n) && cf_is_digit((unsigned char)e->key[n])) {
                    drop_others(ks, ds, e, length->selected,
                                (length->selected != NULL)
                                    ? "of a list that a source above it replaces"
                                    : "of a list that has no length",
                                names);
                }
                ++k;
                e = cf_ks_at_mut(ks, k);
            }
        }
    }
    if (has_maps(ds) != CF_FALSE) {
        names_own(ks, ds, names);
    }
}

/* A member with a default or a required one, which an element has no key or no
   entry for: the default was not given. */
static cf_bool member_missed(const cf_keyspace* ks, const member_at* m, const cf_def* d,
                             const char* at, cf_error* err) {
    const size_t limit = cfi_ks_key_limit(ks);
    const size_t n     = m->end + strlen(&d->key[m->patlen]) +
                         ((d->list_mode != CF_LIST_NONE) ? COUNT_TAIL_LEN : 0u);

    return ((n > limit) || (n >= (size_t)CF_KEY_MAX))
               ? cf_error_set(err, CF_E_KEY, d->key, at,
                              "a key of '%s' has %zu bytes here, and may have %zu",
                              d->key, n, limit)
               : cf_error_set(err, CF_E_VALIDATE, d->key, at,
                              "no default for '%s': more than %u tables without a "
                              "member",
                              d->key, EMPTY_TABLES_MAX);
}

/* The list d, `key` here, has the elements its length says; its length, if any, is
 *length. */
static cf_bool list_whole(const cf_keyspace* ks, const cf_def* d, const char* key,
                          const cf_entry** length, cf_apply_report* report,
                          cf_error* err) {
    char         name[CF_KEY_MAX];
    cf_def       here         = *d;
    cf_bool      default_used = CF_FALSE;
    cf_bool      ok           = CF_TRUE;
    const size_t n            = cf_fmt(name, sizeof name, "%s.count", key);

    here.key = key;
    *length  = cf_ks_find(ks, name, (n < sizeof name) ? n : 0u);
    if ((n < sizeof name) && !cfi_entry_failed(*length)) {
        ok = cfi_list_whole(ks, &here, *length, &default_used, err);
    }
    report->defaults_used += default_used ? 1u : 0u;
    return ok;
}

/* The list that a map has under each name, "labels.<name>": the element is it. */
static cf_bool named_whole(const cf_keyspace* ks, const cf_defset* ds,
                           const member_at* m, cf_apply_report* report,
                           cfi_errors* errors, cf_error* err) {
    const cf_def* d =
        m->named ? cfi_defset_exact(ds, m->pattern, m->patlen - 1u) : NULL;
    const cf_entry* length;
    char            key[CF_KEY_MAX];

    if ((d == NULL) || (d->list_mode == CF_LIST_NONE) || (m->end > sizeof key)) {
        return CF_TRUE;
    }
    (void)memcpy(key, m->key, m->end - 1u);
    key[m->end - 1u] = '\0';
    return (list_whole(ks, d, key, &length, report, err) ||
            cfi_errors_keep(errors, err))
               ? CF_TRUE
               : CF_FALSE;
}

/* What is asked of the members of one element when all of them are read: a
   required one has a value, and a list has the elements its length says. */
static cf_bool element_whole(const cf_keyspace* ks, const cf_defset* ds,
                             const member_at* m, size_t entry, cf_bool open,
                             const char* at, cf_apply_report* report,
                             cfi_errors* errors, cf_error* err) {
    size_t        next = entry;
    size_t        k    = members_from(ds, m->pattern, m->patlen);
    const cf_def* d    = member_next(ds, m->pattern, m->patlen, &k);

    for (; d != NULL; d = member_next(ds, m->pattern, m->patlen, &k)) {
        char            key[CF_KEY_MAX];
        size_t          n  = m->end + strlen(&d->key[m->patlen]);
        const cf_entry* e  = NULL;
        cf_bool         ok = CF_TRUE;

        if (n >= sizeof key) {
            /* too long for a key */
        } else if (d->list_mode != CF_LIST_NONE) {
            (void)element_key(m, d, key, sizeof key);
            n += COUNT_TAIL_LEN;
            ok = list_whole(ks, d, key, &e, report, err);
        } else {
            next = ds->sealed ? next : entry;
            e    = member_entry(ks, m, &d->key[m->patlen], &next);
        }
        if ((n >= sizeof key) || (d->has_default && (e == NULL) && ok)) {
            if (d->has_default || ((d->flags & CF_REQUIRED) != 0u)) {
                ok = member_missed(ks, m, d, at, err);
            }
        } else if (ok && !open && ((d->flags & CF_REQUIRED) != 0u) &&
                   ((e == NULL) || (e->selected == NULL)) && !cfi_entry_failed(e)) {
            (void)element_key(m, d, key, sizeof key);
            ok = (cfi_said_null(ks, d, key, e) ||
                  cf_error_set(err, CF_E_REQUIRED, key, at,
                               "'%s' is required and has no value", key))
                     ? CF_TRUE
                     : CF_FALSE;
        } else {
            /* it has a value, or need have none */
        }
        if (!ok && !cfi_errors_keep(errors, err)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* What the relations of the contract say of one element (D-305). */
static cf_bool element_related(const cf_keyspace* ks, const cf_defset* ds,
                               const cfi_names* names, const member_at* m, cf_bool open,
                               cf_error* err) {
    cfi_element of;

    of.key     = m->key;
    of.n       = m->end - 1u;
    of.pattern = m->pattern;
    of.patlen  = m->patlen - 1u;
    return ds->members_related ? ds->relate(ks, ds, names, &of, open, err) : CF_TRUE;
}

/* The same of a value that a map has under a name, "labels.<name>", which has nothing
   to be related to but may have a pattern. */
static cf_bool value_related(const cf_keyspace* ks, const cf_defset* ds,
                             const cfi_names* names, const cf_entry* e, cf_bool open,
                             cf_error* err) {
    char        pattern[CF_KEY_MAX];
    cfi_element of;

    if (!ds->members_related || !has_maps(ds)) {
        return CF_TRUE;
    }
    of.key     = e->key;
    of.n       = e->keylen;
    of.pattern = pattern;
    of.patlen  = cfi_member_pattern(ds, e->key, e->keylen, pattern, sizeof pattern);
    return ((of.patlen != 0u) && (pattern[of.patlen - 1u] == '>'))
               ? ds->relate(ks, ds, names, &of, open, err)
               : CF_TRUE;
}

/* A list has its length and as many elements; one that no source gave a
   member of is a table still. */
static cf_bool table_whole(const cf_keyspace* ks, const cf_defset* ds,
                           const cfi_names* names, const cf_entry* length, cf_bool open,
                           size_t* room, cf_apply_report* report, cf_error* err) {
    cfi_errors*  errors = names->errors;
    const cf_i64 count  = length->selected->value.u.i;
    const size_t found  = elements_of(ks, length, (cf_u64)count, CF_TRUE);
    empty_walk   w;

    if ((cf_u64)found == (cf_u64)count) {
        return CF_TRUE;
    }
    if (((cf_u64)count - (cf_u64)found) > (cf_u64)*room) {
        const cf_def* d = cf_defset_find(ds, length->key, length->keylen);

        if ((d != NULL) && ((d->flags & CF_SENSITIVE) != 0u)) {
            (void)cf_error_set(err, CF_E_VALIDATE, length->key, length->selected->at,
                               "'%s' is not the %zu elements that have a value",
                               length->key, found);
        } else {
            (void)cf_error_set(err, CF_E_VALIDATE, length->key, length->selected->at,
                               "'%s' is %I, and %zu elements have a value", length->key,
                               count, found);
        }
        return cfi_errors_keep(errors, err);
    }
    *room -= (size_t)((cf_u64)count - (cf_u64)found);
    empty_start((cf_u64)count, CF_TRUE, &w);
    while (empty_next(ks, ds, length, &w) != CF_FALSE) {
        if (!element_whole(ks, ds, &w.m, cf_ks_lower_bound(ks, w.m.key, w.m.end), open,
                           length->selected->at, report, errors, err) ||
            !element_related(ks, ds, names, &w.m, open, err)) {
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

cf_bool cfi_members_whole(const cf_keyspace* ks, const cf_defset* ds,
                          const cfi_names* names, cf_bool open, cf_apply_report* report,
                          cf_error* err) {
    cfi_errors*     errors = names->errors;
    const cf_entry* before = NULL;
    size_t          room   = EMPTY_TABLES_MAX;
    member_at       m;
    size_t          i;

    m.seen = NULL;
    for (i = 0u; i < cf_ks_count(ks); ++i) {
        const cf_entry* e = cf_ks_at(ks, i);
        const cf_def*   d;

        if (e->selected == NULL) {
            continue;
        }
        element_start(&m, e, before);
        while (element_next(ds, &m) != CF_FALSE) {
            if ((!m.named && !shares(before, e->key, m.list + 1u) &&
                 !table_unmeasured(ks, &m, e, errors, err)) ||
                !named_whole(ks, ds, &m, report, errors, err) ||
                !element_whole(ks, ds, &m, cf_ks_lower_bound(ks, m.key, m.end), open,
                               e->selected->at, report, errors, err) ||
                !element_related(ks, ds, names, &m, open, err)) {
                return CF_FALSE;
            }
        }
        d = ((e->selected->flags & CF_CAND_DEFAULT) != 0u)
                ? cfi_member_find(ds, e->key, e->keylen)
                : NULL;
        if ((d != NULL) && (cf_defset_list(ds, e->key, e->keylen) == NULL)) {
            ++report->defaults_used;
        }
        if (!value_related(ks, ds, names, e, open, err)) {
            return CF_FALSE;
        }
        if (table_length(ds, e) &&
            !table_whole(ks, ds, names, e, open, &room, report, err)) {
            return CF_FALSE;
        }
        before = e;
    }
    return CF_TRUE;
}

#else /* !CF_WITH_MEMBERS */

cf_bool cfi_members_here(const char* key, cf_error* err) {
    return cf_error_set(err, CF_E_CAPABILITY, key, NULL,
                        "'%s': a contract for the tables of a list or a map needs "
                        "CF_WITH_MEMBERS, and this build has it off",
                        key);
}

/* No definition has a "*", so there is no list of tables to ask about. */

cf_bool cfi_member_key_valid(const char* key, size_t n) {
    (void)key;
    (void)n;
    return CF_FALSE;
}

cf_bool cfi_member_map(const cf_defset* ds, const char* key, size_t n) {
    (void)ds;
    (void)key;
    (void)n;
    return CF_FALSE;
}

size_t cfi_member_pattern(const cf_defset* ds, const char* key, size_t n, char* out,
                          size_t cap) {
    (void)ds;
    (void)key;
    (void)n;
    (void)out;
    (void)cap;
    return 0u;
}

const cf_def* cfi_member_find(const cf_defset* ds, const char* key, size_t n) {
    (void)ds;
    (void)key;
    (void)n;
    return NULL;
}

const char* cfi_member_refused(const cf_def* d) {
    (void)d;
    return NULL;
}

cf_bool cfi_member_clash(const cf_defset* ds, const cf_def* d) {
    (void)ds;
    (void)d;
    return CF_FALSE;
}

cf_bool cfi_member_prefix_valid(const char* prefix, size_t n) {
    (void)prefix;
    (void)n;
    return CF_FALSE;
}

cf_bool cfi_member_defined(cf_defset* ds, const char* key) {
    (void)ds;
    (void)key;
    return CF_FALSE;
}

cf_bool cfi_table_length(const cf_defset* ds, const cf_def* d) {
    (void)ds;
    (void)d;
    return CF_FALSE;
}

cf_bool cfi_members_length(const cf_defset* ds, const cf_entry* e) {
    (void)ds;
    (void)e;
    return CF_FALSE;
}

cf_bool cfi_members_defaults(cf_keyspace* ks, const cf_defset* ds, cf_error* err) {
    (void)ks;
    (void)ds;
    (void)err;
    return CF_TRUE;
}

void cfi_members_own(cf_keyspace* ks, const cf_defset* ds, const cfi_names* names) {
    (void)ks;
    (void)ds;
    (void)names;
}

cf_bool cfi_members_whole(const cf_keyspace* ks, const cf_defset* ds,
                          const cfi_names* names, cf_bool open, cf_apply_report* report,
                          cf_error* err) {
    (void)ks;
    (void)ds;
    (void)open;
    (void)report;
    (void)names;
    (void)err;
    return CF_TRUE;
}

#endif /* CF_WITH_MEMBERS */
