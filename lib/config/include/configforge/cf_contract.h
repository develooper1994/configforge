/*
 * cf_contract.h - a contract by itself, with no configuration loaded.
 *
 * A program that reads its own settings gives its contract to a builder and
 * asks the configuration. A program about settings - an editor, a linter, a
 * comparison of two files - has a schema and a value in hand and wants to know
 * what the one says of the other. That is this header: the definitions of a
 * JSON Schema, found by key and asked of a value.
 *
 *     cf_error     err = CF_ERROR_INIT;
 *     cf_contract* ct  = cf_contract_new(NULL);
 *
 *     if ((ct != NULL) && cf_contract_schema_file(ct, "app.schema.json", &err)) {
 *         const cf_def* d = cf_contract_find(ct, "server.port", 11);
 *         ... cf_def_refusal(d, &value) == CF_REFUSAL_NONE ...
 *     }
 *     cf_contract_free(ct);
 */

#ifndef CONFIGFORGE_CF_CONTRACT_H
#define CONFIGFORGE_CF_CONTRACT_H

#include "configforge/cf_alloc.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cf_contract cf_contract;

/* An empty contract, its memory from `a`, or from malloc for NULL. NULL for no
   memory. Free it with cf_contract_free. (2.18)
   Guarantee: strong. */
CF_NODISCARD CF_API cf_contract* cf_contract_new(const cf_allocator* a);

/* Frees the contract and every definition that came from it. NULL is nothing.
   Guarantee: nothrow. */
CF_API void cf_contract_free(cf_contract* ct);

/* Adds the definitions of a JSON Schema, as cf_builder_schema reads one: `name` is
   what errors call the text. A key that the contract has already is refused.
   CF_E_CAPABILITY in a build without CF_WITH_SCHEMA. (2.18)

   Guarantee: basic. After a refusal the contract is only to be freed. */
CF_NODISCARD CF_API cf_bool cf_contract_schema(cf_contract* ct, const char* text,
                                               size_t n, const char* name,
                                               cf_error* err);

/* The same, from a file. (2.18)
   Guarantee: basic. After a refusal the contract is only to be freed. */
CF_NODISCARD CF_API cf_bool cf_contract_schema_file(cf_contract* ct, const char* path,
                                                    cf_error* err);

/* How many definitions the contract has, and the one at `i`, from 0, in the order
   they were read; NULL past the last. (2.18)
   Guarantee: nothrow. Reads the contract, which owns the definition. */
CF_API size_t        cf_contract_count(const cf_contract* ct);
CF_API const cf_def* cf_contract_at(const cf_contract* ct, size_t i);

/* The definition of the key[0..n), or NULL. An element of a declared list, as
   "hosts.0", has one too, whose key is the list's. It stays valid until the
   contract is freed or is given another schema; cf_def_refusal asks it of a value.
   (2.18)

   Guarantee: nothrow. Reads the contract, which owns the definition. */
CF_API const cf_def* cf_contract_find(const cf_contract* ct, const char* key, size_t n);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_CONTRACT_H */
