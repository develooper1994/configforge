/*
 * command.c - commands of a program, each with a table of keys (Y-75, D-296). C89.
 *
 * A key with CF_COMMAND is the name of the chosen command, one of its allowed
 * values, and the table with that name has the command's keys: "command" is
 * "serve", and "serve.port" is the port of it. The key is at the root, or in the
 * table of a command, which then has commands of its own.
 *
 * The scope is the table that the command line has reached, with the dot behind it:
 * "", "serve.", "remote.add.". A key is in it unless it is in the table of a command
 * that the scope does not go through.
 */

#include "configforge/cf_alloc.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_port.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

/* The length of the table that the key is in, with its dot; 0 at the root. */
static size_t command_table(const char* key) {
    const char*  dot = strrchr(key, '.');
    const size_t n   = (dot != NULL) ? (size_t)(dot - key) : 0u;

    return (dot != NULL) ? (n + 1u) : 0u;
}

cf_bool cfi_defset_command(cf_defset* ds, const char* key, cf_error* err) {
    const size_t n    = command_table(key);
    cf_command*  last = ds->commands;
    cf_command*  made;
    const char*  copy;

    if (cfi_command_at(ds, key, n) != NULL) {
        return cf_error_set(err, CF_E_DEFINITION, key, NULL,
                            "'%s': one table has two keys with CF_COMMAND", key);
    }
    made = (cf_command*)cf_arena_calloc(ds->arena, sizeof *made);
    copy = cf_arena_dup(ds->arena, key, strlen(key));
    if ((made == NULL) || (copy == NULL)) {
        return cf_error_set(err, CF_E_MEMORY, key, NULL, "no room for a command");
    }
    made->key   = copy;
    made->table = n;
    while ((last != NULL) && (last->next != NULL)) {
        last = last->next;
    }
    if (last != NULL) {
        last->next = made;
    } else {
        ds->commands = made;
    }
    return CF_TRUE;
}

const cf_def* cfi_command_at(const cf_defset* ds, const char* scope, size_t n) {
    const cf_command* c = ds->commands;

    while ((c != NULL) && ((c->table != n) || (memcmp(c->key, scope, n) != 0))) {
        c = c->next;
    }
    return (c != NULL) ? cf_defset_find(ds, c->key, strlen(c->key)) : NULL;
}

cf_bool cfi_command_is(const cf_def* d, const char* name, size_t n) {
    size_t i = 0u;

    while ((d->allowed[i] != NULL) &&
           ((strlen(d->allowed[i]) != n) || (memcmp(d->allowed[i], name, n) != 0))) {
        ++i;
    }
    return (d->allowed[i] != NULL) ? CF_TRUE : CF_FALSE;
}

/* The length of the command's table that `key` is in, right under key[0, at), with its
   dot; 0 when it is in none. */
static size_t command_step(const cf_defset* ds, const char* key, size_t at) {
    const cf_def* d = cfi_command_at(ds, key, at);
    const size_t  n = strcspn(&key[at], ".");

    return ((d != NULL) && (key[at + n] == '.') && cfi_command_is(d, &key[at], n))
               ? (n + 1u)
               : 0u;
}

cfi_command_place cfi_command_in(const cf_defset* ds, const char* scope,
                                 const char* key) {
    cfi_command_place place = CFI_COMMAND_IN;
    size_t            at    = 0u;
    size_t            n     = 1u;

    if (ds->commands == NULL) {
        return CFI_COMMAND_IN;
    }
    while ((place == CFI_COMMAND_IN) && (n != 0u)) {
        n = command_step(ds, key, at);
        if (n == 0u) {
            /* in no other command's table */
        } else if (scope[at] == '\0') {
            place = CFI_COMMAND_BELOW;
        } else if (strncmp(&scope[at], &key[at], n) != 0) {
            place = CFI_COMMAND_APART;
        } else {
            at += n;
        }
    }
    return place;
}

cf_bool cfi_command_never(const cf_defset* ds, const char* a, const char* b) {
    size_t at = 0u;
    size_t n  = (ds->commands != NULL) ? command_step(ds, a, 0u) : 0u;

    while ((n != 0u) && (strncmp(&a[at], &b[at], n) == 0)) {
        at += n;
        n = command_step(ds, a, at);
    }
    return ((n != 0u) && (command_step(ds, b, at) != 0u)) ? CF_TRUE : CF_FALSE;
}

const char* cfi_command_short(const cf_defset* ds, const char* scope, const char* key) {
    size_t at = 0u;
    size_t n  = (ds->commands != NULL) ? command_step(ds, key, 0u) : 0u;

    while ((n != 0u) && (strncmp(&scope[at], &key[at], n) == 0)) {
        at += n;
        n = command_step(ds, key, at);
    }
    return &key[at];
}

void cfi_command_scope(const cf_defset* ds, const cf_keyspace* ks, char* scope,
                       size_t cap) {
    const cf_def* d = cfi_command_at(ds, "", 0u);
    size_t        n = 0u;

    scope[0] = '\0';
    while (d != NULL) {
        const cf_entry* e = cf_ks_find(ks, d->key, strlen(d->key));
        const cf_value* v =
            ((e != NULL) && (e->selected != NULL)) ? &e->selected->value : NULL;

        d = NULL;
        if ((v != NULL) && (v->type == CF_TYPE_TEXT) && ((n + v->u.t.n + 2u) <= cap)) {
            (void)memcpy(&scope[n], v->u.t.p, v->u.t.n);
            n += v->u.t.n;
            scope[n] = '.';
            ++n;
            scope[n] = '\0';
            d        = cfi_command_at(ds, scope, n);
        }
    }
}

/* ---- what a table is for (D-303) ---- */

/* name[0, n) and the name of `t` in byte order. */
static int table_order(const cf_table_text* t, const char* name, size_t n) {
    return cf_cmp_bytes(t->name, strlen(t->name), name, n);
}

const cf_table_text* cfi_table_text(const cf_defset* ds, const char* name, size_t n) {
    const cf_table_text* t = ds->texts;

    while ((t != NULL) && (table_order(t, name, n) < 0)) {
        t = t->next;
    }
    return ((t != NULL) && (table_order(t, name, n) == 0)) ? t : NULL;
}

const cf_table_text* cfi_table_of(const cf_defset* ds, const char* key) {
    size_t               n     = strlen(key);
    const cf_table_text* found = NULL;

    while ((found == NULL) && (n > 0u) && (ds->texts != NULL)) {
        --n;
        if (key[n] == '.') {
            found = cfi_table_text(ds, key, n);
        }
    }
    return found;
}

cf_bool cfi_command_named(const cf_defset* ds, const char* scope, const char* name) {
    const size_t  at = command_table(name);
    const cf_def* d  = cfi_command_at(ds, name, at);

    return ((d != NULL) && (strlen(scope) == at) && (memcmp(scope, name, at) == 0) &&
            cfi_command_is(d, &name[at], strlen(&name[at])))
               ? CF_TRUE
               : CF_FALSE;
}

cf_bool cfi_commands_told(const cf_defset* ds, const char* scope) {
    const cf_table_text* t = ds->texts;

    while ((t != NULL) && !cfi_command_named(ds, scope, t->name)) {
        t = t->next;
    }
    return (t != NULL) ? CF_TRUE : CF_FALSE;
}

cf_bool cfi_defset_table(cf_defset* ds, const char* name, const char* text,
                         cf_error* err) {
    const size_t   n     = strlen(name);
    cf_table_text* prior = NULL;
    cf_table_text* t     = ds->texts;
    const char*    said  = cf_arena_dup(ds->arena, text, strlen(text));
    cf_table_text* made  = NULL;

    while ((t != NULL) && (table_order(t, name, n) < 0)) {
        prior = t;
        t     = t->next;
    }
    if ((t != NULL) && (table_order(t, name, n) == 0) && (said != NULL)) {
        t->text = said; /* the last one that is given */
        return CF_TRUE;
    }
    if (said != NULL) {
        made = (cf_table_text*)cf_arena_calloc(ds->arena, sizeof *made);
    }
    if (made != NULL) {
        made->name = cf_arena_dup(ds->arena, name, n);
    }
    if ((made == NULL) || (made->name == NULL)) {
        return cf_error_set(err, CF_E_MEMORY, name, NULL,
                            "no room for the text of a table");
    }
    made->text = said;
    made->next = t;
    if (prior != NULL) {
        prior->next = made;
    } else {
        ds->texts = made;
    }
    return CF_TRUE;
}

cf_bool cfi_defset_describe(cf_defset* ds, const char* name, const char* text,
                            cf_error* err) {
    const size_t  n    = (name != NULL) ? strlen(name) : 0u;
    cf_bool       is   = CF_FALSE;
    cf_bool       list = CF_FALSE;
    const cf_def* d;
    size_t        i;

    if ((n == 0u) || (text == NULL) || (text[0] == '\0')) {
        return cf_error_set(err, CF_E_DEFINITION, name, NULL,
                            "the text of a table has a name and is not empty");
    }
    for (i = 0u; !is && !list && (i < ds->count); ++i) {
        const char* key = ds->defs[i].key;

        if ((strncmp(key, name, n) == 0) && (key[n] == '.')) {
            list = (key[n + 1u] == '*') ? CF_TRUE : CF_FALSE;
            is   = list ? CF_FALSE : CF_TRUE;
        }
    }
    if (list != CF_FALSE) {
        return cf_error_set(err, CF_E_DEFINITION, name, NULL,
                            "'%s' is a list of tables: the text is that of '%s.*'",
                            name, name);
    }
    d = cfi_command_at(ds, name, command_table(name));
    if ((d != NULL) &&
        cfi_command_is(d, &name[command_table(name)], n - command_table(name))) {
        is = CF_TRUE; /* a command may have no key */
    }
    return is ? cfi_defset_table(ds, name, text, err)
              : cf_error_set(err, CF_E_DEFINITION, name, NULL,
                             "'%s' is no table of a key and no command, so there is "
                             "nothing that the text is for",
                             name);
}

/* Whether two arguments cannot be together: one key or one turn, or one behind a
   list. */
static cf_bool arguments_clash(const cf_argument* a, const cf_argument* b) {
    return ((a->turn == b->turn) || (strcmp(a->key, b->key) == 0) ||
            ((a->turn < b->turn) ? a->rest : b->rest))
               ? CF_TRUE
               : CF_FALSE;
}

/* The key defined after `at` that also has one of its aliases, and can be meant where
   it can; NULL when there is none. */
static const cf_def* alias_shared(const cf_defset* ds, size_t at, const char** name) {
    const cf_def* d = &ds->defs[at];
    size_t        i;
    size_t        j;
    size_t        k;

    for (j = 0u; (d->aliases != NULL) && (d->aliases[j] != NULL); ++j) {
        for (i = at + 1u; i < ds->count; ++i) {
            const char* const* names = ds->defs[i].aliases;

            for (k = 0u; (names != NULL) && (names[k] != NULL); ++k) {
                if ((strcmp(names[k], d->aliases[j]) == 0) &&
                    !cfi_command_never(ds, d->key, ds->defs[i].key)) {
                    *name = names[k];
                    return &ds->defs[i];
                }
            }
        }
    }
    return NULL;
}

cf_bool cfi_commands_check(const cf_defset* ds, cf_error* err) {
    const cf_command*  c;
    const cf_argument* a;
    const cf_argument* b;
    size_t             i;

    for (c = ds->commands; c != NULL; c = c->next) {
        size_t at = 0u;
        size_t n  = command_step(ds, c->key, 0u);

        while (n != 0u) {
            at += n;
            n = command_step(ds, c->key, at);
        }
        if (at != c->table) {
            return cf_error_set(err, CF_E_DEFINITION, c->key, NULL,
                                "'%s': a key with CF_COMMAND is at the root or in the "
                                "table of a command",
                                c->key);
        }
    }
    if (ds->shared == CF_FALSE) {
        return CF_TRUE;
    }
    for (a = ds->arguments; a != NULL; a = a->next) {
        for (b = a->next; b != NULL; b = b->next) {
            if (arguments_clash(a, b) && !cfi_command_never(ds, a->key, b->key)) {
                return cf_error_set(err, CF_E_DEFINITION, b->key, NULL,
                                    "'%s' and '%s' are one argument, or one of them is "
                                    "behind a list, and no two commands have them",
                                    a->key, b->key);
            }
        }
    }
    for (i = 0u; i < ds->count; ++i) {
        const char*   name  = NULL;
        const cf_def* other = alias_shared(ds, i, &name);

        if (other != NULL) {
            return cf_error_set(err, CF_E_DEFINITION, other->key, NULL,
                                "the option '%s' gives '%s', and cannot give '%s' too",
                                name, ds->defs[i].key, other->key);
        }
    }
    return CF_TRUE;
}
