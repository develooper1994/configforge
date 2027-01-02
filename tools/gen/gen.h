/*
 * gen.h - configforge-gen's two commands, in contract.c.
 *
 * Each reads a JSON Schema contract; hover.c reads a report too.
 */

#ifndef CONFIGFORGE_GEN_H
#define CONFIGFORGE_GEN_H

#include <configforge/cf_contract.h>
#include <configforge/cf_define.h>
#include <configforge/cf_flatten.h>
#include <configforge/cf_keyspace.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>

/* A document read as a configuration file is - its format named by
   `as`, else from its name and then its content (D-73) - into `ks`,
   resolved; `path` "-" is standard input. 0 when read, else the exit
   code (2) with the reason on stderr. `used`, when not NULL, is the
   codec that read it. */
int gen_read_keys(const char* path, const char* as, cf_arena* ar, cf_keyspace* ks,
                  const cf_codec** used);

/* Whether the contract has any of `part`; and the definition of `name`'s command when
   that names one, or NULL (common.c). */
cf_bool       gen_has(const cf_contract* ct, cf_contract_part part);
const cf_def* gen_command_of(const cf_contract* ct, const char* name);

/* Files read against a JSON Schema contract, as a program built from
   it would read them (contract.c). argv is what follows `check`. */
int gen_check(int argc, char** argv);

/* A builder that holds the contract in `schema` and no source yet, unknown
   keys judged by `unknown`; `title`, when not NULL, is the contract's own,
   kept in `arena`. NULL with `err` set when the contract cannot be read
   (common.c). */
cf_builder* gen_builder(const char* schema, cf_arena* arena, const char** title,
                        cf_unknown_policy unknown, cf_error* err);

/* Whether a key's value is one a report or an explanation does not show:
   the contract says it, or, where the contract has no such key, its name
   does (build.c). */
cf_bool gen_is_secret(const cf_config* c, const cf_entry* e);

/* Files made one configuration by rank under a contract, and that written
   as an image, a report or a file (build.c, D-205). argv is what follows
   `build`. */
int gen_build(int argc, char** argv);

/* What a manifest says of a build (manifest.c, D-210). `state` has one byte
   for each definition, or is NULL when no run was named. */
enum {
    GEN_KEY_PLAIN = 0,
    GEN_KEY_OPEN,  /* no value, and the program's run may give one */
    GEN_KEY_SEALED /* a value, and nothing of the run may change it */
};

typedef struct gen_input {
    const char* path; /* as it was given, which the manifest says */
    const char* file; /* where it is */
    const char* rank;
} gen_input;

typedef struct gen_manifest {
    const char*          profile;
    const char*          schema; /* as it was given */
    const char*          file;   /* where it is */
    const gen_input*     input;
    size_t               ninput;
    const cf_defset*     defs;
    const unsigned char* state;
    const char*          target;
    const char*          out;
    const char*          beside; /* the second file's path, or NULL */
} gen_manifest;

/* What a build writes: one file, and for plain C the source beside its
   header; `beside` is NULL for the others. */
typedef struct gen_output {
    char*  text;
    size_t n;
    char*  beside;
    size_t nbeside;
} gen_output;

/* The manifest of a build whose output is `o`: `*n` bytes the caller frees, or
   NULL with the reason on stderr. */
char* gen_manifest_make(const gen_manifest* m, const gen_output* o, size_t* n);

/* The contract as code (contract.c), in the language `--lang` names, C
   by default. argv is the program's own: argv[0], then --schema, --lang,
   --name, --out. */
int gen_code(int argc, char** argv);

/* Shell completion writers (D-118). */
typedef struct gen_lang gen_lang;
cf_bool                 shell_program_name(const char* name);
int gen_bash_file(FILE* out, const cf_contract* ct, const char* schema,
                  const char* name, const gen_lang* self);
int gen_zsh_file(FILE* out, const cf_contract* ct, const char* schema, const char* name,
                 const gen_lang* self);
int gen_fish_file(FILE* out, const cf_contract* ct, const char* schema,
                  const char* name, const gen_lang* self);
int gen_powershell_file(FILE* out, const cf_contract* ct, const char* schema,
                        const char* name, const gen_lang* self);

/* A man page and sample configurations (D-119). */
int gen_man(FILE* out, const cf_contract* ct, const char* name, const char* env_prefix);
int gen_sample_toml(FILE* out, const cf_contract* ct, const char* schema,
                    const char* name, const gen_lang* self);
int gen_sample_yaml(FILE* out, const cf_contract* ct, const char* schema,
                    const char* name, const gen_lang* self);

/* The contract as the JSON every generator outside the tree is
   given: version 1 of "configforge-contract" (D-110). `schema` is the
   schema file's name without its directories, `name` the --name given
   or NULL, `text` the schema file's bytes. Written into `out`, measured
   or written as every sink is. 0, or 2 with `gen: '%s' has a value the
   contract JSON cannot hold` on stderr for a definition with a flag no
   name is known for (a bit above CF_UNIQUE), or a value of a type a
   definition cannot have. */
int gen_contract_json(const cf_contract* ct, const char* schema, const char* name,
                      const char* text, size_t n, cf_sink* out);

/* A JSON Schema contract drafted from a sample configuration file
   (contract.c, D-96). argv is what follows `schema`: --from, --as,
   --title, --out. */
int gen_schema(int argc, char** argv);

/* The contract's "title", read from its bytes; NULL in `*title` when it
   has none. CF_FALSE with `err` set when the bytes are not JSON. */
cf_bool gen_schema_title(const cf_blob* blob, cf_arena* arena, const char** title,
                         cf_error* err);

/* The contract's schema written again with each key's hover text: the
   contract's facts and, from a report, where its value came from
   (hover.c, D-219). argv is what follows `hover`: --schema, --report,
   --out. */
int gen_hover(int argc, char** argv);

/* A configuration as C (cgen.c, D-208): the header and the source of plain
   typed code, and the tables cf_baked.h reads. */
typedef enum gen_c_part { GEN_C_HEADER, GEN_C_SOURCE, GEN_C_BAKED } gen_c_part;

#define GEN_SYMBOL_MAX 63

typedef struct gen_c_options {
    const char* symbol; /* a C identifier, what the names begin with */
    const char* schema; /* as it was given, for the comment */
    const char* header; /* the header's path, for the source */
    cf_bool     int64;
    cf_bool     defaults;
} gen_c_options;

/* `*n` bytes the caller frees, or NULL with `err` set. */
char* gen_c_make(const cf_config* c, const gen_c_options* o, gen_c_part part, size_t* n,
                 cf_error* err);

/* Whether C or C++ keeps the word (contract.c), and whether `s` can name
   something of the program's in both. */
cf_bool gen_c_reserved_word(const char* s);
cf_bool gen_c_symbol(const char* s);
/* A finding on standard output, its place before it where the message does not
   begin with it (build.c): `file:line:column: message`. */
void gen_error_print(const cf_error* err);
/* Whether an #include can name the file (cgen.c). */
cf_bool gen_c_header(const char* path);

#endif /* CONFIGFORGE_GEN_H */
