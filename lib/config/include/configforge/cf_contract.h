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

/* What cf_defs gives of a loaded configuration is one too, sealed, and every function
   here that takes a const one reads it. Its members are the library's. */
typedef struct cf_defset cf_contract;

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

/* Adds a definition, as cf_builder_define does for a program's own; its texts stay the
   caller's for as long as the contract. cf_def_init makes one. (2.18)
   Guarantee: strong. A refused definition is not added. */
CF_NODISCARD CF_API cf_bool cf_contract_define(cf_contract* ct, const cf_def* d,
                                               cf_error* err);

/* Gives the definition at `i` another description, copied into the contract, which
   what cf_contract_write writes then has. False, with the old one kept, for an `i` past
   the last and for no memory. (2.18)
   Guarantee: strong. */
CF_NODISCARD CF_API cf_bool cf_contract_describe(cf_contract* ct, size_t i,
                                                 const char* text);

/* The contract as a JSON Schema, which cf_contract_schema reads back as the same
   definitions; cf_schema_write says what it holds and what it never does. `closed` is
   whether a key that the contract does not know is an error. `markdown`, or NULL, has
   for each definition a "markdownDescription" that an editor shows, or NULL for none.
   Measure-or-write: the length, whatever `cap` is; 0 with `err` set when it cannot be
   written. (2.18)
   Guarantee: strong. A refusal leaves an empty `buf`. */
CF_API size_t cf_contract_write(const cf_contract* ct, const char* title,
                                cf_bool closed, const char* const* markdown, char* buf,
                                size_t cap, cf_error* err);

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

/* Puts the definitions in the order of their keys, gives a deprecated key the
   CF_SENSITIVE of the one that replaced it, and takes no more: what a loaded
   configuration's contract is. NULL is nothing. (2.18)
   Guarantee: nothrow. */
CF_API void cf_contract_seal(cf_contract* ct);

/* What a contract says besides its definitions, and what each has in a
   cf_contract_fact. */
typedef enum cf_contract_part {
    CF_CONTRACT_OPEN = 1, /* `key`, a prefix under which any key is taken  */
    CF_CONTRACT_ENV,      /* `text`, a variable that gives `key`; `turn`   */
    CF_CONTRACT_ARGUMENT, /* `key`, given without a dash; `turn`, `rest`   */
    CF_CONTRACT_TABLE,    /* `text`, what the table or command `key` is for */
    CF_CONTRACT_COMMAND,  /* `key`, whose value names a command            */
    CF_CONTRACT_RELATION  /* `relation` of `key` and `others`; `text`, the
                             value or the pattern, and `value`             */
} cf_contract_part;

/* One of them. Its texts are the contract's and stay as long as it does. */
typedef struct cf_contract_fact {
    const void*        at; /* the library's: where the walk stands          */
    const char*        key;
    const char*        text;     /* or NULL                                 */
    const char* const* others;   /* or NULL; ends with NULL                 */
    const cf_value*    value;    /* `text` read as the key's type; or NULL  */
    cf_relation        relation; /* of CF_CONTRACT_RELATION                 */
    size_t             turn;     /* which of a key's or of the arguments, from 1 */
    cf_bool            rest;     /* an argument that takes all that are left */
} cf_contract_fact;

#define CF_CONTRACT_FACT_INIT {NULL, NULL, NULL, NULL, NULL, CF_REL_REQUIRES, 0u, 0}

/* The next fact of `part`, in the order of the contract, from a fact that starts as
   CF_CONTRACT_FACT_INIT; false after the last. (2.18)
   Guarantee: strong. After the last the fact is as it was. */
CF_NODISCARD CF_API cf_bool cf_contract_next(const cf_contract* ct,
                                             cf_contract_part   part,
                                             cf_contract_fact*  f);

/* What the table or the command name[0..n) is for, or NULL; and the nearest table
   over `key` that has such a text, or NULL. (2.18)
   Guarantee: nothrow. */
CF_API const char* cf_contract_told(const cf_contract* ct, const char* name, size_t n);
CF_API const char* cf_contract_table_of(const cf_contract* ct, const char* key);

/* A program with commands: after the words of `scope`, "" or "remote.add.", the
   definition whose `allowed` are the commands that may follow, or NULL; and how `key`
   is typed there, "force" for remote.add.force, or NULL for a key that has no meaning
   there. Without commands every key is typed whole. (2.18)
   Guarantee: nothrow. */
CF_API const cf_def* cf_contract_command(const cf_contract* ct, const char* scope);
CF_API const char*   cf_contract_typed(const cf_contract* ct, const char* scope,
                                       const char* key);

/* Whether `key` is the length of a list of tables, "peers.count" or
   "peers.0.ports.count", which a file says by its tables and not by name. (2.18)
   Guarantee: strong. */
CF_NODISCARD CF_API cf_bool cf_contract_is_length(const cf_contract* ct,
                                                  const char*        key);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_CONTRACT_H */
