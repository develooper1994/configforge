/*
 * relation.c - rules across keys (Y-30-m, D-211). C89.
 *
 * A fixed declarative set, without an expression language: a key requires
 * others, is at least another, is one of several of which exactly one or at
 * most one is given, requires others when it has one value, or has a text a pattern
 * matches (Y-39-m, D-218). A relation is held to
 * the contract when it is added and checked when every winner is chosen,
 * after the keys' own rules: what a program would read is what is related.
 *
 * "Given" is what CF_REQUIRED means by it: a source says it, a default does
 * not. A message names keys and places and quotes no value, so a sensitive
 * key needs no wording of its own.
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

/* ------------------------------------------------------------------ *
 * Adding one
 * ------------------------------------------------------------------ */

/* The definition of exactly that key: a list's projections are not keys a
   relation names. */
static const cf_def* relation_def(const cf_defset* ds, const char* key) {
    const cf_def* d = (key != NULL) ? cf_defset_find(ds, key, strlen(key)) : NULL;

    return ((d != NULL) && (strcmp(d->key, key) == 0)) ? d : NULL;
}

size_t cfi_member_element(const char* key) {
    size_t n = strlen(key);

    /* back to the end of the last "*" or "<name>", which end their segments */
    while ((n > 0u) && (key[n - 1u] != '*') && (key[n - 1u] != '>')) {
        --n;
    }
    return n;
}

/* What is wrong with the shape of a relation, or NULL. */
static const char* relation_shape(cf_relation kind, size_t n, const char* value) {
    const char* why = NULL;

    if ((kind != CF_REL_REQUIRES) && (kind != CF_REL_AT_LEAST) &&
        (kind != CF_REL_ONE_OF) && (kind != CF_REL_IF_EQUALS) &&
        (kind != CF_REL_MATCHES) && (kind != CF_REL_AT_MOST_ONE)) {
        why = "a relation of an unknown kind";
    } else if (kind == CF_REL_MATCHES) {
        if ((n != 0u) || (value == NULL)) {
            why = "a key matches a pattern, and has no other key";
        }
    } else if (n == 0u) {
        why = "a relation names at least one other key";
    } else if ((kind == CF_REL_AT_LEAST) && (n != 1u)) {
        why = "at least is a relation to one other key";
    } else if ((kind == CF_REL_IF_EQUALS) != (value != NULL)) {
        why = "a relation has a value when its kind is CF_REL_IF_EQUALS, and only then";
    } else {
        /* its keys are looked at next */
    }
    return why;
}

/* What is wrong with the keys' types, or NULL. */
static const char* relation_types(cf_relation kind, const cf_def* d,
                                  const cf_def* other) {
    const char* why = NULL;

    if (kind == CF_REL_AT_LEAST) {
        if ((d->list_mode != CF_LIST_NONE) || (other->list_mode != CF_LIST_NONE) ||
            (d->type != other->type) ||
            ((d->type != CF_TYPE_INT) && (d->type != CF_TYPE_REAL))) {
            why = "at least relates two integers or two reals";
        }
    } else if ((kind == CF_REL_IF_EQUALS) && (d->list_mode != CF_LIST_NONE)) {
        why = "a list is not compared with a value";
    } else {
        /* any key can be given or not */
    }
    return why;
}

/* A pattern of a key: the key's type, and one pattern for a key, as a schema
   has room for one. The pattern is compiled for `made`. */
static cf_bool relation_pattern(const cf_defset* ds, const cf_def* d, cf_rel* made,
                                cf_error* err) {
    if ((d->list_mode != CF_LIST_NONE) || (d->type != CF_TYPE_TEXT)) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "'%s': a pattern is for a key of one text", d->key);
    }
    if (cfi_defset_pattern(ds, d->key) != NULL) {
        return cf_error_set(err, CF_E_DEFINITION, d->key, NULL,
                            "'%s' has a pattern already", d->key);
    }
    made->value.type  = CF_TYPE_TEXT;
    made->value.u.t.p = made->text;
    made->value.u.t.n = strlen(made->text);
    made->regex       = cf_regex_compile(ds->arena, made->text, err);
    return (made->regex != NULL) ? CF_TRUE : CF_FALSE;
}

/* The names, copied: the array ends in NULL and *ok says whether the arena
   had the room. */
static const char* const* relation_names(cf_arena* ar, const char* const* names,
                                         size_t n) {
    /* `names` is an array of n such pointers, so the size cannot wrap. */
    const char** list = (const char**)cf_arena_alloc(ar, (n + 1u) * sizeof *list);
    size_t       kept = 0u;

    if (list != NULL) {
        while (kept < n) {
            list[kept] = cf_arena_dup(ar, names[kept], strlen(names[kept]));
            if (list[kept] == NULL) {
                break;
            }
            ++kept;
        }
        list[kept] = NULL;
    }
    return (kept == n) ? list : NULL;
}

/* The relation, in the arena and at the end of the set's list. */
static cf_bool relation_keep(cf_defset* ds, const cf_rel* made, cf_error* err) {
    cf_rel* r  = (cf_rel*)cf_arena_alloc(ds->arena, sizeof *r);
    cf_bool ok = CF_FALSE;

    if (r != NULL) {
        *r        = *made;
        r->next   = NULL;
        r->key    = cf_arena_dup(ds->arena, made->key, strlen(made->key));
        r->others = relation_names(ds->arena, made->others, made->count);
        ok        = ((r->key != NULL) && (r->others != NULL)) ? CF_TRUE : CF_FALSE;
    }
    if ((ok == CF_TRUE) && (made->text != NULL)) {
        const size_t n = strlen(made->text);

        r->text = cf_arena_dup(ds->arena, made->text, n);
        ok      = (r->text != NULL) ? CF_TRUE : CF_FALSE;
        if (r->value.type == CF_TYPE_TEXT) {
            r->value.u.t.p = r->text;
            r->value.u.t.n = n;
        }
    }
    if ((ok == CF_TRUE) && (made->kind == CF_REL_MATCHES)) {
        ok = cfi_defset_pattern_add(ds, r);
    }
    if (ok == CF_FALSE) {
        return cf_error_set(err, CF_E_MEMORY, made->key, NULL,
                            "no room to keep the relation");
    }
    ds->relate = cfi_defs_relations;
    if (r->in != 0u) {
        ds->members_related = CF_TRUE;
    }
    if (ds->last_relation == NULL) {
        ds->relations = r;
    } else {
        ds->last_relation->next = r;
    }
    ds->last_relation = r;
    return CF_TRUE;
}

cf_bool cfi_defset_relation(cf_defset* ds, cf_relation kind, const char* key,
                            const char* const* others, size_t n, const char* value,
                            cf_error* err) {
    const cf_def* d;
    const char*   why;
    cf_rel        made;
    size_t        in; /* the length of the table's part of the key, or 0 */
    size_t        i;

    if ((ds == NULL) || (key == NULL) || ((others == NULL) && (n != 0u))) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, NULL,
                            "a relation needs a key and others");
    }
    why = relation_shape(kind, n, value);
    if (why != NULL) {
        return cf_error_set(err, CF_E_DEFINITION, key, NULL, "'%s': %s", key, why);
    }
    d = relation_def(ds, key);
    if (d == NULL) {
        return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                            "a relation names '%s', which is no key of the contract",
                            key);
    }
    in = cfi_member_element(key);
    for (i = 0u; i < n; ++i) {
        const cf_def* other = relation_def(ds, others[i]);

        if (other == NULL) {
            return cf_error_set(
                err, CF_E_DEFINITION, key, NULL,
                "a relation of '%s' names '%s', which is no key of the contract", key,
                (others[i] != NULL) ? others[i] : "(null)");
        }
        if (strcmp(key, others[i]) == 0) {
            return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                                "'%s' is related to itself", key);
        }
        if ((cfi_member_element(others[i]) != in) ||
            (strncmp(others[i], key, in) != 0)) {
            return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                                "'%s' and '%s' are not in one table: a relation of a "
                                "list's or a map's table is within it",
                                key, others[i]);
        }
        why = relation_types(kind, d, other);
        if (why != NULL) {
            return cf_error_set(err, CF_E_DEFINITION, key, NULL, "'%s' and '%s': %s",
                                key, others[i], why);
        }
    }
    (void)memset(&made, 0, sizeof made);
    made.kind   = kind;
    made.key    = key;
    made.others = others;
    made.count  = n;
    made.text   = value;
    made.in     = in;
    if (kind == CF_REL_MATCHES) {
        if (!relation_pattern(ds, d, &made, err)) {
            return CF_FALSE;
        }
    } else if (value != NULL) {
        cf_text text;

        text.p = value;
        text.n = strlen(value);
        if (!cfi_read_defined_text(d, &text, &made.value, &why)) {
            return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                                "'%s' cannot have the value its relation asks about",
                                key);
        }
    } else {
        /* no other kind has a value */
    }
    return relation_keep(ds, &made, err);
}

/* ------------------------------------------------------------------ *
 * Checking them
 * ------------------------------------------------------------------ */

/* What a check reads: the values, the contract, the sources' names. */
typedef struct relation_view {
    const cf_keyspace* ks;
    const cf_defset*   ds;
    const cfi_names*   names;
    const char*        element; /* the table of a list or a map, or "": its key */
    size_t             n;       /* and that one's length */
    size_t             in;      /* that of the pattern in its place */
} relation_view;

/* The key that `key` of a relation is here: in this table, where it is of one. */
static const char* relation_key(const relation_view* w, const char* key, char* buf,
                                size_t cap) {
    if (w->in == 0u) {
        return key;
    }
    (void)cf_fmt(buf, cap, "%S%s", w->element, w->n, &key[w->in]);
    return buf;
}

/* The candidate that answers for a key, a list's being its count's; NULL
   when it has none. */
static const cf_candidate* relation_winner(const relation_view* w, const char* named) {
    char            here[CF_KEY_MAX];
    const char*     key = relation_key(w, named, here, sizeof here);
    const cf_def*   d   = cf_defset_find(w->ds, named, strlen(named));
    const cf_entry* e;

    if ((d != NULL) && (d->list_mode != CF_LIST_NONE)) {
        char         count[CF_KEY_MAX];
        const size_t n = cf_fmt(count, sizeof count, "%s.count", key);

        e = cf_ks_find(w->ks, count, n);
    } else {
        e = cf_ks_find(w->ks, key, strlen(key));
    }
    return (e != NULL) ? e->selected : NULL;
}

/* A source gave it; a default did not. */
static cf_bool relation_given(const cf_candidate* c) {
    return ((c != NULL) && ((c->flags & (unsigned)CF_CAND_DEFAULT) == 0u)) ? CF_TRUE
                                                                           : CF_FALSE;
}

static const char* relation_place(const relation_view* w, const cf_candidate* c) {
    const char* at = c->at;

    if ((at == NULL) && ((c->flags & (unsigned)CF_CAND_DEFAULT) != 0u)) {
        at = "its default";
    } else if (at == NULL) {
        at = cfi_candidate_name(w->names, c);
    } else {
        /* the place it was read at */
    }
    return (at != NULL) ? at : "a source";
}

/* `key` asks for every other key; `because` is what it does. */
static cf_bool relation_requires(const relation_view* w, const cf_rel* r,
                                 const cf_candidate* c, const char* because,
                                 cf_error* err) {
    char   here[CF_KEY_MAX];
    char   there[CF_KEY_MAX];
    size_t i;

    for (i = 0u; i < r->count; ++i) {
        if (!relation_given(relation_winner(w, r->others[i]))) {
            const char* key = relation_key(w, r->key, here, sizeof here);

            return cf_error_set(err, CF_E_VALIDATE, key, c->at,
                                "'%s' (%s) %s '%s', which no source sets", key,
                                relation_place(w, c), because,
                                relation_key(w, r->others[i], there, sizeof there));
        }
    }
    return CF_TRUE;
}

static cf_bool relation_at_least(const relation_view* w, const cf_rel* r,
                                 cf_error* err) {
    const cf_candidate* a  = relation_winner(w, r->key);
    const cf_candidate* b  = relation_winner(w, r->others[0]);
    cf_bool             ok = CF_TRUE;

    if ((a != NULL) && (b != NULL) && (a->value.type == b->value.type)) {
        if (a->value.type == CF_TYPE_INT) {
            ok = (a->value.u.i >= b->value.u.i) ? CF_TRUE : CF_FALSE;
        } else {
#if CF_WITH_REAL
            /* two reals, or it was refused when it was added; a NaN is not
               at least anything */
            ok = (a->value.u.r >= b->value.u.r) ? CF_TRUE : CF_FALSE;
#endif
        }
    }
    if (ok == CF_FALSE) {
        char        here[CF_KEY_MAX];
        char        there[CF_KEY_MAX];
        const char* key = relation_key(w, r->key, here, sizeof here);

        (void)cf_error_set(
            err, CF_E_VALIDATE, key, a->at, "'%s' (%s) must be at least '%s' (%s)", key,
            relation_place(w, a), relation_key(w, r->others[0], there, sizeof there),
            relation_place(w, b));
    }
    return ok;
}

/* The text of the winner, a default's too, against the pattern. */
static cf_bool relation_matches(const relation_view* w, const cf_rel* r,
                                const cf_candidate* c, cf_error* err) {
    char        here[CF_KEY_MAX];
    const char* key = relation_key(w, r->key, here, sizeof here);
    int         got = CF_REGEX_MATCH;

    if ((c != NULL) && (c->value.type == CF_TYPE_TEXT)) {
        /* What a match needs goes with it, unless the arena is all there is. */
        const cf_allocator* heap = cf_arena_allocator(cf_ks_arena(w->ks));
        cf_arena*           room = cf_ks_arena(w->ks);

        /* A program reads the text to its first NUL, and what is behind one could be
           all that matches. */
        if ((c->value.u.t.n != 0u) &&
            (memchr(c->value.u.t.p, '\0', c->value.u.t.n) != NULL)) {
            return cf_error_set(err, CF_E_VALIDATE, key, c->at,
                                "'%s' (%s) holds a NUL byte, which no pattern matches",
                                key, relation_place(w, c));
        }
        if (heap != NULL) {
            room = cf_arena_new(heap, 0u);
        }
        got = CF_REGEX_MEMORY;
        if (room != NULL) {
            got = cf_regex_match(r->regex, c->value.u.t.p, c->value.u.t.n,
                                 w->ds->pattern_steps, room);
        }
        if (heap != NULL) {
            cf_arena_free(room);
        }
    }
    if (got == CF_REGEX_NONE) {
        return cf_error_set(err, CF_E_VALIDATE, key, c->at,
                            "'%s' (%s) does not match the pattern '%s'", key,
                            relation_place(w, c), r->text);
    }
    if (got == CF_REGEX_STEPS) {
        return cf_error_set(err, CF_E_VALIDATE, key, c->at,
                            "'%s' (%s): the pattern needs more than %zu steps", key,
                            relation_place(w, c), (size_t)w->ds->pattern_steps);
    }
    if (got == CF_REGEX_MEMORY) {
        return cf_error_set(err, CF_E_MEMORY, key, NULL,
                            "no room to match '%s' with its pattern", key);
    }
    return CF_TRUE;
}

/* `text` after the `*n` bytes of a message part, cut where it is full. */
static void relation_append(char* part, size_t cap, size_t* n, const char* before,
                            const char* text, const char* after) {
    if (*n < (cap - 1u)) {
        const size_t made = cf_fmt(&part[*n], cap - *n, "%s%s%s", before, text, after);

        *n = (made < (cap - *n)) ? (*n + made) : (cap - 1u);
    }
}

/* The key at `i` of the set a CF_REL_ONE_OF or CF_REL_AT_MOST_ONE is over: the key,
   then the others. */
static const char* relation_member(const cf_rel* r, size_t i) {
    return (i == 0u) ? r->key : r->others[i - 1u];
}

static cf_bool relation_one_of(const relation_view* w, const cf_rel* r, cf_bool open,
                               cf_error* err) {
    const cf_bool       most  = (r->kind == CF_REL_AT_MOST_ONE) ? CF_TRUE : CF_FALSE;
    const char*         of    = most ? "at most one of" : "exactly one of";
    const char*         be    = most ? "may" : "must";
    const cf_candidate* first = NULL;
    char                here[CF_KEY_MAX];
    char                there[CF_KEY_MAX];
    const char*         own = relation_key(w, r->key, here, sizeof here);
    char                names[CF_MESSAGE_MAX];
    char                places[CF_MESSAGE_MAX];
    size_t              names_n  = 0u;
    size_t              places_n = 0u;
    size_t              given    = 0u;
    size_t              i;

    names[0]  = '\0';
    places[0] = '\0';
    for (i = 0u; i <= r->count; ++i) {
        const char*         key = relation_member(r, i);
        const cf_candidate* c   = relation_winner(w, key);

        relation_append(names, sizeof names, &names_n, (i == 0u) ? "'" : ", '",
                        relation_key(w, key, there, sizeof there), "'");
        if (relation_given(c) != CF_FALSE) {
            relation_append(places, sizeof places, &places_n, (given == 0u) ? "" : ", ",
                            relation_place(w, c), "");
            first = (first == NULL) ? c : first;
            ++given;
        }
    }
    if ((given == 1u) || ((first == NULL) && (open || most))) {
        return CF_TRUE;
    }
    if (first == NULL) {
        return cf_error_set(err, CF_E_VALIDATE, own, NULL,
                            "exactly one of %s must be set; none is", names);
    }
    if ((given == 2u) && (r->count == 1u)) {
        return cf_error_set(err, CF_E_VALIDATE, own, first->at,
                            "%s %s %s be set; both are (%s)", of, names, be, places);
    }
    return cf_error_set(err, CF_E_VALIDATE, own, first->at,
                        "%s %s %s be set; %zu are (%s)", of, names, be, given, places);
}

static cf_bool relation_failed(const relation_view* w, const cf_rel* r) {
    cf_bool failed = CF_FALSE;
    size_t  i;

    for (i = 0u; (i <= r->count) && (failed == CF_FALSE); ++i) {
        char        here[CF_KEY_MAX];
        const char* key = relation_key(w, relation_member(r, i), here, sizeof here);

        failed = cfi_entry_failed(cf_ks_find(w->ks, key, strlen(key)));
    }
    return failed;
}

cf_bool cfi_defs_relations(const cf_keyspace* ks, const cf_defset* ds,
                           const cfi_names* names, const cfi_element* of, cf_bool open,
                           cf_error* err) {
    const cf_rel* r;
    relation_view view;
    cf_bool       ok = CF_TRUE;
    char          scope[CF_KEY_MAX];

    cfi_command_scope(ds, ks, scope, sizeof scope);
    view.ks      = ks;
    view.ds      = ds;
    view.names   = names;
    view.element = (of != NULL) ? of->key : "";
    view.n       = (of != NULL) ? of->n : 0u;
    view.in      = (of != NULL) ? of->patlen : 0u;

    for (r = ds->relations; (r != NULL) && (ok == CF_TRUE); r = r->next) {
        const cf_candidate* c;

        if ((r->in != view.in) ||
            ((of != NULL) && (strncmp(r->key, of->pattern, r->in) != 0))) {
            continue; /* of another table */
        }
        c = relation_winner(&view, r->key);
        if (relation_failed(&view, r) != CF_FALSE) {
            continue; /* a key of it has an error of its own */
        }
        if ((r->kind != CF_REL_AT_LEAST) && (r->kind != CF_REL_MATCHES) &&
            (cfi_command_in(ds, scope, r->key) != CFI_COMMAND_IN)) {
            continue; /* what another command needs is not asked for (D-296) */
        }
        switch (r->kind) {
        case CF_REL_REQUIRES:
            if (relation_given(c) && !open) {
                ok = relation_requires(&view, r, c, "requires", err);
            }
            break;
        case CF_REL_AT_LEAST:
            ok = relation_at_least(&view, r, err);
            break;
        case CF_REL_ONE_OF:
        case CF_REL_AT_MOST_ONE:
            ok = relation_one_of(&view, r, open, err);
            break;
        case CF_REL_IF_EQUALS:
            if ((c != NULL) && !open && cf_value_equal(&c->value, &r->value)) {
                ok = relation_requires(&view, r, c, "has a value that requires", err);
            }
            break;
        case CF_REL_MATCHES:
            ok = relation_matches(&view, r, c, err);
            break;
        default:
            /* refused when it was added */
            break;
        }
        if (ok == CF_FALSE) {
            ok = cfi_errors_keep(names->errors, err);
        }
    }
    return ok;
}
