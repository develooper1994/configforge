/*
 * codec.h - configforge-codec's commands.
 *
 * The program is the serialization library and a command line around
 * it: it reads documents and never a configuration, and includes
 * configforge/cf_serialize.h and nothing else of the library. Each
 * command takes what follows its name and returns the exit code.
 */

#ifndef CONFIGFORGE_CODEC_H
#define CONFIGFORGE_CODEC_H

#include "configforge/cf_dom.h"
#include "configforge/cf_serialize.h"

/* Every built-in codec, its extensions and its kind (formats.c). */
int codec_formats(int argc, char** argv);
/* What each format that has a writer can hold, and what each pair loses
   (pairs.c, D-109). */
int codec_pairs(int argc, char** argv);
/* The format of a file and how it was told (detect.c). */
int codec_detect(int argc, char** argv);
/* Whether each file is well formed in its format (detect.c). */
int codec_check(int argc, char** argv);
/* Every value and table of a file, with its place (dump.c). */
int codec_dump(int argc, char** argv);
/* A document as one line a key, with no place, for Git's textconv driver; a
   file the readers refuse is printed as it is, exit 0 (dump.c, N-16). */
int codec_textconv(int argc, char** argv);

/* A file recoded to UTF-8 once, or checked to be UTF-8 (recode.c, D-108). */
int codec_recode(int argc, char** argv);

/* A document its reader refuses, mended where the fault has one meaning (repair.c,
   Q-18-m). */
int codec_repair(int argc, char** argv);
/* Whether two trees are the same: names, kinds, values and order. */
cf_bool codec_same_nodes(const cf_dom_node* a, const cf_dom_node* b);
/* The fewest spaces that indent a line of YAML, 2 to 8, or 2. */
size_t codec_yaml_level(const cf_blob* in);

/* Its white space set right and nothing else changed, with `format --keep-comments`
   (tidy.c, Q-19-m). */
int codec_tidy(int argc, char** argv);

/* A document written in another format (convert.c): `convert` with
   same_format false, `format` with it true, the target then being the
   document's own format. */
int codec_convert(int argc, char** argv, cf_bool same_format);

/* One value of a document printed, changed or removed in its bytes (edit.c,
   F-3i). */
int codec_get(int argc, char** argv);
int codec_set(int argc, char** argv);
int codec_unset(int argc, char** argv);
/* Its comments cut out and nothing else (F-3j). */
int codec_uncomment(int argc, char** argv);

/* Documents merged into one by their values, and one taken apart (combine.c,
   split.c; C-41, C-42). */
int codec_combine(int argc, char** argv);
int codec_split(int argc, char** argv);
/* One changed by a list of operations, all of them or none (patch.c, C-44). */
int codec_patch(int argc, char** argv);
/* A copy with some of its values and no other, and one without what is not to be given
   away (patch.c; C-46, C-47). */
int codec_select(int argc, char** argv);
int codec_redact(int argc, char** argv);

/* A zstd dictionary made from files of one kind (train.c, Y-49). */
int codec_train(int argc, char** argv);

/* The built-in codec called `name`: 0 with *out set, else 2 with the
   reason on stderr (no such format, or one this build left out). */
int codec_named(const char* name, const cf_codec** out);

/* 0 when `c` writes and its state fits, else 2 with the reason on stderr
   (convert.c). */
int codec_writes(const cf_codec* c);

/* What the text of a scalar reads as: "text", "int", "real", "bool" or "null"
   (value_arg.c). */
const char* codec_reads_as(const char* s);
/* `s` as a value of the type called `type`; CF_FALSE when it is none. A text is
   `s` itself. */
cf_bool codec_value_as(const char* type, const char* s, cf_value* v);

/* A refusal's reason on stderr, one line after the message, when the error has
   one: "  reason: depth (warning, CWE-674)" (K-6b, D-107). */
void codec_report(const cf_error* err);

/* The schema a document is read by (schema.c, X-27): its options as they were given,
   zeroed to begin with, and the codec made of them, which lives as long as this and
   the arena do. */
typedef struct codec_schema {
    const char*     path;
    const char*     message;
    const char*     unknown;
    cf_bool         extensions;
    size_t          depth;       /* --max-depth: the levels a document may have, or 0 */
    size_t          write_depth; /* --max-write-depth: of one that is written */
    cf_codec_schema by;
    cf_codec        codec;
} codec_schema;

#define SCHEMA_USAGE                                                                   \
    "[--schema <file> --message <name> [--unknown refuse|skip] [--extensions]] "       \
    "[--max-depth <n>]"

/* Whether `arg` is --extensions, which has no argument after it (X-29). */
cf_bool codec_schema_flag(codec_schema* s, const char* arg);
/* What a command that reads several files makes of one that is not there (D-332). */
typedef enum codec_missing {
    CODEC_MISSING_ERROR = 0,
    CODEC_MISSING_WARN,
    CODEC_MISSING_IGNORE
} codec_missing;

/* --missing's word; CF_FALSE, and said, for another. */
cf_bool codec_missing_word(const char* s, codec_missing* out);

/* Whether `path` is left out: it is not there, and that is no error. One that is
   there and cannot be read is never left out. */
cf_bool codec_left_out(const char* path, codec_missing how);

/* A sink that keeps nothing: every event is welcome, and the room a reader asks for
   is lent from `ar`, so that none refuses a long string for want of it. */
void codec_empty_sink(cf_doc_sink* sink, cf_arena* ar);
/* Whether the document has no more levels than `depth`, itself the first; CF_TRUE for
   0, which is no limit but the build's (D-330). */
cf_bool codec_within(size_t depth, const cf_codec* c, const cf_blob* blob,
                     cf_error* err);
/* --max-depth's number, or --max-write-depth's, into `out`: 1, or -1 with the reason
   said. */
int codec_depth(const char* option, const char* next, size_t* out);
/* The option `arg` with the argument after it: 1 when it was one of the four, 0
   when it is not, -1 when it is malformed or there already. */
int codec_schema_option(codec_schema* s, const char* arg, const char* next);
/* Whether the options go together: --schema with --message and --as, or none; and
   --extensions with the one kind that has them. */
cf_bool codec_schema_whole(const codec_schema* s, const char* as);
/* Whether a schema describes documents of the format `name`. */
cf_bool codec_schema_kind(const char* name);
/* The codec that reads by `s`, whose schema is of the kind `as`: 0 with *out set,
   else 2 with the reason on stderr. */
int codec_schema_open(codec_schema* s, const char* as, cf_arena* ar,
                      const cf_codec** out);

/* `path` read whole ("-" is standard input, binary) into `ar`, and
   its codec: `as` by name when not NULL, else from its name and then
   its content (cf_codec_detect, D-73). 0 when read, with *out and
   *how set; else the exit code (1 or 2) with the reason on stderr.
   `packing` is what to do with compressed bytes; *method (which may be NULL
   with CODEC_AS_IS) is the method they were unpacked by, or NULL. `by`, with a
   --schema in it, is what the document is read by, and `as` then the kind of that
   schema; NULL for a command without those options. */
typedef enum codec_packing {
    CODEC_AS_IS,  /* they are not looked for: textconv */
    CODEC_UNPACK, /* unpacked, once */
    CODEC_REFUSE  /* --no-unpack */
} codec_packing;

int codec_read(const char* path, const char* as, codec_packing packing, cf_arena* ar,
               cf_blob* out, const cf_codec** codec, cf_detect* how,
               const char** method, codec_schema* by);

/* `blob`, read from `path`, unpacked into `ar` when it is compressed: its
   name is then "path (method)", *method the method and *inner the path
   without the method's extension. `refuse`: exit code 1 instead. Else 0
   with *method NULL, or the exit code with the reason on stderr
   (packed.c). */
int codec_unpack(const char* path, cf_bool refuse, cf_arena* ar, cf_blob* blob,
                 const char** inner, const char** method);

/* Whether codec_unpack finds the bytes compressed; says nothing (packed.c). */
cf_bool codec_is_packed(const char* path, const cf_blob* blob);

/* The method the output is packed with: `named` (--compress), else what the
   last extension of `out` names, said on stderr; NULL is none. 2 with the
   reason on stderr for a name no method of this program has (packed.c). */
int codec_pack_method(const char* named, const char* out, const char** method);
/* `*n` bytes at `*p` packed by `method` into `ar`; NULL leaves them. Else the
   exit code with the reason on stderr. */
int codec_pack(const char* method, cf_arena* ar, const char** p, size_t* n);

#endif /* CONFIGFORGE_CODEC_H */
