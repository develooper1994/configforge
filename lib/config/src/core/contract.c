/*
 * contract.c - a contract by itself (D-345): a definition set in an arena of its
 * own, behind a type whose members are nobody's business. C89.
 */

#include "configforge/cf_contract.h"

#include "configforge/cf_alloc.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_report.h"

#include <stddef.h>
#include <string.h>

struct cf_contract {
    cf_arena* arena; /* which holds this struct too */
    cf_defset defs;
};

cf_contract* cf_contract_new(const cf_allocator* a) {
    cf_arena*    arena = cf_arena_new(a, 0);
    cf_contract* ct    = NULL;

    if (arena != NULL) {
        ct = (cf_contract*)cf_arena_calloc(arena, sizeof *ct);
    }
    if ((ct == NULL) || !cf_defset_init(&ct->defs, arena, 0)) {
        cf_arena_free(arena);
        return NULL;
    }
    ct->arena = arena;
    return ct;
}

void cf_contract_free(cf_contract* ct) {
    if (ct != NULL) {
        cf_arena_free(ct->arena);
    }
}

cf_bool cf_contract_schema(cf_contract* ct, const char* text, size_t n,
                           const char* name, cf_error* err) {
    if (ct == NULL) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, name,
                            "cf_contract_schema: no contract to read into");
    }
    return cf_defset_schema(&ct->defs, text, n, name, err);
}

cf_bool cf_contract_schema_file(cf_contract* ct, const char* path, cf_error* err) {
    if (ct == NULL) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, path,
                            "cf_contract_schema_file: no contract to read into");
    }
    return cf_defset_schema_file(&ct->defs, path, err);
}

cf_bool cf_contract_define(cf_contract* ct, const cf_def* d, cf_error* err) {
    if (ct == NULL) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, NULL,
                            "cf_contract_define: no contract to add to");
    }
    return cf_define(&ct->defs, d, err);
}

cf_bool cf_contract_describe(cf_contract* ct, size_t i, const char* text) {
    const char* kept = NULL;

    if ((ct != NULL) && (text != NULL) && (i < cf_defset_count(&ct->defs))) {
        kept = cf_arena_dup(ct->arena, text, strlen(text));
    }
    if (kept != NULL) {
        ct->defs.defs[i].description = kept;
    }
    return (kept != NULL) ? CF_TRUE : CF_FALSE;
}

size_t cf_contract_write(const cf_contract* ct, const char* title, cf_bool closed,
                         const char* const* markdown, char* buf, size_t cap,
                         cf_error* err) {
    if (ct == NULL) {
        if ((buf != NULL) && (cap > 0u)) {
            buf[0] = '\0';
        }
        (void)cf_error_set(err, CF_E_DEFINITION, NULL, title,
                           "cf_contract_write: no contract to write");
        return 0u;
    }
    return cf_schema_write_hover(&ct->defs, title, closed, markdown, buf, cap, err);
}

size_t cf_contract_count(const cf_contract* ct) {
    return (ct != NULL) ? cf_defset_count(&ct->defs) : 0u;
}

const cf_def* cf_contract_at(const cf_contract* ct, size_t i) {
    return (ct != NULL) ? cf_defset_at(&ct->defs, i) : NULL;
}

const cf_def* cf_contract_find(const cf_contract* ct, const char* key, size_t n) {
    return ((ct != NULL) && (key != NULL)) ? cf_defset_find(&ct->defs, key, n) : NULL;
}

void cf_contract_seal(cf_contract* ct) {
    if (ct != NULL) {
        cf_defset_seal(&ct->defs);
    }
}

static const char* const* contract_open(const cf_defset*        ds,
                                        const cf_contract_fact* f) {
    const char* const* p = (const char* const*)f->at;

    p = (p == NULL) ? ds->open_prefixes : &p[1];
    return ((p != NULL) && (p < &ds->open_prefixes[ds->open_count])) ? p : NULL;
}

cf_bool cf_contract_next(const cf_contract* ct, cf_contract_part part,
                         cf_contract_fact* f) {
    static const cf_contract_fact none = CF_CONTRACT_FACT_INIT;
    const cf_defset*              ds;
    cf_contract_fact              said = none;

    if ((ct == NULL) || (f == NULL)) {
        return CF_FALSE;
    }
    ds = &ct->defs;
    if (part == CF_CONTRACT_OPEN) {
        const char* const* p = contract_open(ds, f);

        said.at  = p;
        said.key = (p != NULL) ? *p : NULL;
    } else if (part == CF_CONTRACT_ENV) {
        const cf_env_name* e = (const cf_env_name*)f->at;

        e = (e == NULL) ? ds->env_names : e->next;
        if (e != NULL) {
            said.at   = e;
            said.key  = e->key;
            said.text = e->name;
            said.turn = e->turn;
        }
    } else if (part == CF_CONTRACT_ARGUMENT) {
        const cf_argument* a = (const cf_argument*)f->at;

        a = (a == NULL) ? ds->arguments : a->next;
        if (a != NULL) {
            said.at   = a;
            said.key  = a->key;
            said.turn = a->turn;
            said.rest = a->rest;
        }
    } else if (part == CF_CONTRACT_TABLE) {
        const cf_table_text* t = (const cf_table_text*)f->at;

        t = (t == NULL) ? ds->texts : t->next;
        if (t != NULL) {
            said.at   = t;
            said.key  = t->name;
            said.text = t->text;
        }
    } else if (part == CF_CONTRACT_COMMAND) {
        const cf_command* c = (const cf_command*)f->at;

        c = (c == NULL) ? ds->commands : c->next;
        if (c != NULL) {
            said.at  = c;
            said.key = c->key;
        }
    } else if (part == CF_CONTRACT_RELATION) {
        const cf_rel* r = (const cf_rel*)f->at;

        r = (r == NULL) ? ds->relations : r->next;
        if (r != NULL) {
            said.at       = r;
            said.key      = r->key;
            said.text     = r->text;
            said.others   = r->others;
            said.relation = r->kind;
            said.value    = (r->text != NULL) ? &r->value : NULL;
        }
    } else {
        /* no part of a contract */
    }
    if (said.at == NULL) {
        return CF_FALSE;
    }
    *f = said;
    return CF_TRUE;
}

const char* cf_contract_told(const cf_contract* ct, const char* name, size_t n) {
    const cf_table_text* t =
        ((ct != NULL) && (name != NULL)) ? cfi_table_text(&ct->defs, name, n) : NULL;

    return (t != NULL) ? t->text : NULL;
}

const char* cf_contract_table_of(const cf_contract* ct, const char* key) {
    const cf_table_text* t =
        ((ct != NULL) && (key != NULL)) ? cfi_table_of(&ct->defs, key) : NULL;

    return (t != NULL) ? t->name : NULL;
}

const cf_def* cf_contract_command(const cf_contract* ct, const char* scope) {
    return ((ct != NULL) && (scope != NULL))
               ? cfi_command_at(&ct->defs, scope, strlen(scope))
               : NULL;
}

const char* cf_contract_typed(const cf_contract* ct, const char* scope,
                              const char* key) {
    if ((ct == NULL) || (scope == NULL) || (key == NULL) ||
        (cfi_command_in(&ct->defs, scope, key) != CFI_COMMAND_IN)) {
        return NULL;
    }
    return cfi_command_short(&ct->defs, scope, key);
}

cf_bool cf_contract_is_length(const cf_contract* ct, const char* key) {
    const cf_def* d = ((ct != NULL) && (key != NULL))
                          ? cf_defset_find(&ct->defs, key, strlen(key))
                          : NULL;

    return ((d != NULL) && (strcmp(d->key, key) == 0)) ? cfi_table_length(&ct->defs, d)
                                                       : CF_FALSE;
}
