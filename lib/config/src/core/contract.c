/*
 * contract.c - a contract by itself (D-345): a definition set in an arena of its
 * own, behind a type whose members are nobody's business. C89.
 */

#include "configforge/cf_contract.h"

#include "configforge/cf_alloc.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"

#include <stddef.h>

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

size_t cf_contract_count(const cf_contract* ct) {
    return (ct != NULL) ? cf_defset_count(&ct->defs) : 0u;
}

const cf_def* cf_contract_at(const cf_contract* ct, size_t i) {
    return (ct != NULL) ? cf_defset_at(&ct->defs, i) : NULL;
}

const cf_def* cf_contract_find(const cf_contract* ct, const char* key, size_t n) {
    return ((ct != NULL) && (key != NULL)) ? cf_defset_find(&ct->defs, key, n) : NULL;
}
