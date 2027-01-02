/*
 * configforge.h - the public interface.
 *
 * One include. Everything below is reachable from here, and nothing
 * above Tier 0 has to be learned to use Tier 0.
 *
 *     cf_error    err = CF_ERROR_INIT;
 *     cf_config*  cfg;
 *     cf_i64      port;
 *
 *     cfg = cf_app("myapp", argc, argv, &err);
 *     if (cfg == NULL) { fputs(err.message, stderr); return 1; }
 *     port = cf_get_int(cfg, "server.port", 8080);
 *     cf_config_free(cfg);
 */

#ifndef CONFIGFORGE_H
#define CONFIGFORGE_H

#include "configforge/cf_port.h"
#include "configforge/cf_version.h"
#include "configforge/cf_platform.h"
#include "configforge/cf_error.h"
#include "configforge/cf_value.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_entry.h"
/* The headers the core may not include by name (the layering gate) are
   exported for include-what-you-use: a file that includes this one has
   them. */
/* IWYU pragma: begin_exports */
#include "configforge/cf_source.h"
/* IWYU pragma: end_exports */
#include "configforge/cf_define.h"
/* IWYU pragma: begin_exports */
#include "configforge/cf_serialize.h"
#include "configforge/cf_flatten.h"
/* IWYU pragma: end_exports */
#include "configforge/cf_emit.h"
/* IWYU pragma: begin_exports */
#include "configforge/cf_image.h"
/* IWYU pragma: end_exports */
#include "configforge/cf_explain.h"
#include "configforge/cf_contract.h"
#include "configforge/cf_iterate.h"
#include "configforge/cf_fields.h"
#include "configforge/cf_report.h"
#include "configforge/cf_provenance.h"
#include "configforge/cf_live.h"
#include "configforge/cf_log.h"
#include "configforge/cf_lock.h"
#include "configforge/cf_docedit.h"
#include "configforge/cf_edit.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cf_builder cf_builder;
typedef struct cf_config  cf_config;

/* ------------------------------------------------------------------ *
 * Tier 0
 *
 * The conventional sources and the conventional precedence for a named
 * application:
 *
 *     command line  >  environment (NAME_)  >  built-in default
 *
 * cf_app reads no file. For files, start from cf_app_builder, which
 * holds the same two sources, and add cf_builder_file at
 * CF_RANK_USER_FILE or CF_RANK_SYS_FILE, or call cf_builder_app_files,
 * which reads the platform's places. Both take the command line as
 * UTF-8. Neither expands response files (@file): an argument that starts
 * with @ is an ordinary argument, so an untrusted one cannot inject
 * options or tell which files exist. Expansion is opt-in, on a builder:
 * cf_builder_response_files.
 * ------------------------------------------------------------------ */

/* Guarantee: strong. Nothing of the caller's changes; NULL, with `err` set, when no
 * configuration can be made. */
CF_NODISCARD CF_API cf_config* cf_app(const char* name, int argc, char* const* argv,
                                      cf_error* err);

/* ------------------------------------------------------------------ *
 * Tier 1 and 2
 *
 * The builder owns an arena; the configuration inherits it. A builder
 * is consumed by cf_builder_create whether that succeeds or fails, so
 * there is exactly one way to release it and no path that leaks.
 * Abandoning one without creating is cf_builder_abort.
 *
 * The per-call error is deferred rather than returned: a definition
 * block reads as a block, and the first failure is reported once by
 * cf_builder_create. Adding a check after every line would be the
 * ceremony this design exists to remove.
 * ------------------------------------------------------------------ */

/* Guarantee: strong. Nothing exists to change; NULL when the allocator fails. */
CF_NODISCARD CF_API cf_builder* cf_build(const cf_allocator* alloc);

/* Build inside a buffer the caller owns.
 *
 * This is the freestanding path, and it was missing: cf_arena_fixed
 * existed and nothing in the builder accepted an arena, so the claim
 * that a target with no heap can hand over a buffer had no way to be
 * true. Found by writing the test for it.
 *
 * The arena is borrowed, not owned: cf_config_free releases the
 * configuration's hold on it and never frees the caller's buffer.
 * Everything the configuration points at lives in that buffer, so it
 * has to outlive the configuration - which on the target this exists
 * for is a static array, and outlives everything.
 Guarantee: strong. Nothing exists to change; NULL when the arena cannot hold a builder,
 and the arena is then as it was. */
CF_NODISCARD CF_API cf_builder* cf_build_in(cf_arena* arena);

/* cf_app's builder, before create: the command line (CF_RANK_CLI) and
   the NAME_ environment (CF_RANK_ENV), for adding files and definitions
   to.
   Guarantee: strong. Nothing exists to change; NULL when no builder can be made. A
   source that cannot be added is held for cf_builder_create. */
CF_NODISCARD CF_API cf_builder* cf_app_builder(const char* name, int argc,
                                               char* const* argv);

/* Turns response files on for a builder made by cf_app_builder (1.5):
 * an argument `@path` past argv[0] (and before a `--`) is replaced by the
 * lines of that file, one argument per line (cf_cli_expand). Off by
 * default, because the command line may carry arguments the program does
 * not trust.
 *
 * Call it before cf_builder_create. A response file that cannot be read
 * fails the builder, and cf_builder_create reports it; the call itself
 * returns CF_FALSE then, and for a builder with no command line (one from
 * cf_build). Calling it twice is harmless.
 *
 * A program that relied on the old default - cf_app expanding @file -
 * starts from cf_app_builder, calls this, and then cf_builder_create.
 * cf_app itself never expands.
 Guarantee: basic. the builder stays valid; a response file that cannot be read is held
 for cf_builder_create. CF_FALSE with nothing held for a NULL builder or one with no
 command line. */
CF_API cf_bool cf_builder_response_files(cf_builder* b);

/* Adds a program's files from where its platform keeps them (2.1, D-124), as
 * ordinary optional file sources, each named by its path, so that a path
 * looked at and empty is in cf_inspect and the report. `name` is the
 * program's directory name: 1 to 64 of A-Z a-z 0-9 . _ - , not "." or "..";
 * `format` is a name a codec of this build knows, and the extension: the
 * file is config.<format>. The environment is the builder's (the one
 * cf_builder_env was given, else the process's).
 *
 *   POSIX    system: each of the first three absolute entries of
 *            $XDG_CONFIG_DIRS, else /etc; user: $XDG_CONFIG_HOME, else
 *            $HOME/.config
 *   Windows  %PROGRAMDATA% and %APPDATA%
 *   macOS    /Library/Application Support and ~/Library/Application Support
 *
 * under <base>/<name>/: config.<format>, and for a system base conf.d/. A
 * value that is not an absolute path is ignored. The k-th system file is
 * rank CF_RANK_SYS_FILE + 3k, its conf.d CF_RANK_SYS_DROPIN + 3k; the
 * user's file is CF_RANK_USER_FILE. A program that adds sources of its own
 * between 28 and 36 shares that band. cf_app is unchanged.
 * Guarantee: basic. A refused name or format fails the builder (CF_E_POLICY),
 * which cf_builder_create reports; CF_FALSE for a NULL or failed builder. */
CF_NODISCARD CF_API cf_bool cf_builder_app_files(cf_builder* b, const char* name,
                                                 const char* format);

/* A file looked for from the directory `from` up to the root of the project it is
 * in (2.9, D-298), then added as cf_builder_file does with a NULL format. `files`
 * and `roots` are lists that NULL ends:
 *
 *     static const char* const files[] = {"myapp.toml", ".config/myapp.toml", NULL};
 *     cf_builder_search_up(b, "project", CF_RANK_USER_FILE, NULL, files, NULL,
 *                          CF_OPTIONAL);
 *
 * The nearest directory with one of `files` gives the file, in it the first of the
 * list; the rest are not read. The root is the nearest directory with one of
 * `roots`, a file or a directory: NULL is ".git". Nothing above it is looked at,
 * and where there is no root, `from` alone is: a file in a parent that is nobody's
 * project, `/tmp/myapp.toml`, is not the program's. `from` is absolute and has no
 * `..`; NULL is the current directory.
 *
 * With none there, the source is the first of `files` in the root, which
 * CF_OPTIONAL lets be missing: the report names it. `name` NULL names the source by
 * its path. CF_TRUSTED_DIR refuses a file that somebody else could have put there:
 * the root, the file and each directory between them are held to D-83, where the
 * platform can say.
 * Guarantee: basic. A refusal fails the builder, which cf_builder_create reports;
 * CF_FALSE for a NULL or failed builder. */
CF_API cf_bool cf_builder_search_up(cf_builder* b, const char* name, int rank,
                                    const char* from, const char* const* files,
                                    const char* const* roots, unsigned flags);

/* A file's settings for one profile, in the file itself (D-301): in every file,
 * directory and document that is added after this call, the table `table` (NULL:
 * "profile") has one table for each profile. The active one's is read as if its keys
 * stood in the file, over those that do; the others are passed over.
 *
 *     port = 8080                      cf_builder_profiles(b, NULL, NULL);
 *     [profile.production]             cf_builder_app_files(b, "myapp", "toml");
 *     port = 80                        ./myapp --profile production
 *
 * `active` is the profile's name, "" for none; NULL finds it as cf_builder_app_files
 * does, in the command line and the environment that the builder has by now, and
 * cf_builder_app_files goes by it. cf_profile says which it was. A list of
 * the profile's replaces the file's. A file that the program writes to is read whole,
 * that table too, and so is one that a file includes. (2.9)
 * Guarantee: basic. the builder holds the first failure, a name that is none
 * (CF_E_POLICY) or a build without CF_WITH_INCLUDE (CF_E_CAPABILITY), and
 * cf_builder_create reports it. */
CF_API cf_bool cf_builder_profiles(cf_builder* b, const char* table,
                                   const char* active);

/* The configuration profile the program ran under (D-120): the text key
 * `profile`, given as `--profile NAME`, `--profile=NAME` or `<PREFIX>PROFILE`
 * when cf_builder_app_files was called, which then also reads
 * config.<profile>.<format> beside each base file, ranked just above it (the
 * user's at CF_RANK_USER_PROFILE, a system's at 29 + 3k). A name is 1 to 32
 * bytes of letters, digits, '_' and '-'; another text fails the builder
 * (CF_E_POLICY). The report's `profile` is this unless the caller's
 * cf_report_info names one. NULL for none or a NULL `c`; owned by `c`.
 * Guarantee: nothrow. A read; the pointer lives as long as `c`. */
CF_API const char* cf_profile(const cf_config* c);

/* Frees a builder that will not be created; a cf_build_in arena is the
   caller's and is left alone.
   Guarantee: nothrow. A NULL builder is accepted; the builder is consumed. */
CF_API void cf_builder_abort(cf_builder* b);

/* The pairs, the environment and the command line are borrowed: the
   builder keeps the pointer, not a copy, and reads it when
   cf_builder_create runs, so what it points at has to stay valid until
   that returns - an argument vector filled in an inner block is gone by
   then. What the configuration holds is its own copy, so none of the
   three has to outlive it. The name and the prefix are copied at once.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_memory(cf_builder* b, const char* name, int rank,
                                 const cf_pair* pairs, size_t count);
CF_API cf_bool cf_builder_env(cf_builder* b, const char* name, int rank,
                              const char* prefix, char* const* environment);
CF_API cf_bool cf_builder_cli(cf_builder* b, const char* name, int rank, int argc,
                              char* const* argv);

/* The format is the one named, else the extension's, else - when the name
   gives none - the one the content turns out to be (D-73; cf_codec_detect
   says how). A name's format that cannot read the file is an error that
   adds the format the content looks like, as a hint. A file whose format
   this build left out is an error that says which option to turn on;
   CF_OPTIONAL makes a *missing* file acceptable, and never makes an
   unreadable one acceptable.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_file(cf_builder* b, const char* name, int rank,
                               const char* path, const char* format, unsigned flags);

/* Add a required user file under its path, with automatic format selection
   when format is NULL. Use cf_builder_file to set a different rank or flags. */
CF_INLINE cf_bool cf_builder_read(cf_builder* b, const char* path, const char* format) {
    return cf_builder_file(b, path, CF_RANK_USER_FILE, path, format, 0u);
}

/* The extensions a file source can turn on (D-228), bits of
   cf_file_source_options.extensions. Each keeps the format standard: the
   syntax is a plain key of TOML, JSON or YAML, so every other tool still
   reads the file. CF_EXT_REF: ${key}, on by default, as it always was.
   CF_EXT_INCLUDE: "$include", the whole of another document. CF_EXT_IMPORT:
   "$import", a part of another, by a JSON Pointer. CF_EXT_EXPR: "${= 8000 + 80}"
   inside a string value, a simple expression (Y-41-m). */
#define CF_EXT_REF 1u
#define CF_EXT_INCLUDE 2u
#define CF_EXT_IMPORT 4u
#define CF_EXT_EXPR 8u

/* What reads a document an `$include` or `$import` names, so that a
   program can serve one from memory, an archive or a store. `ref` is the
   name as written, `from` the name of the document that holds it. The
   function reads the document into `ar`, sets `out` (its bytes and the
   name the places of its keys show) and `*name` to the real name, which
   is what a document it includes is resolved against. CF_FALSE with `err`
   set. A name that ends in '?' says the document may be absent (2.8, D-287): `ref`
   is without it, and the function answers absence by CF_TRUE with `*name` left
   NULL, which is an error where the document has to be there. A '*' is for the
   file loader; another gets it as written. NULL in the options: the file loader. */
typedef struct cf_include_loader {
    size_t size;
    cf_bool (*load)(void* ctx, const char* from, const char* ref, cf_arena* ar,
                    cf_blob* out, const char** name, cf_error* err);
    void* ctx;
} cf_include_loader;

/* The options of a file source (D-51: `size` first, a member read only where
   it reaches); cf_file_source_options_init sets every member to its default,
   and a program sets the ones it wants.
     size:       sizeof(cf_file_source_options), set by the init.
     format:     as cf_builder_file's: NULL is the name's extension, then the
                 content.
     flags:      as cf_builder_file's (CF_OPTIONAL, CF_STREAM, the encoding
                 bits); 0.
     extensions: CF_EXT_* bits; CF_EXT_REF by default: include and import off.
     max_depth:  how deep includes and imports nest; 16 by default, 0 is
                 unlimited, chosen explicitly.
     root:       the directory the file loader may reach; NULL by default: the
                 source file's own directory (none for a document in memory).
     loader:     what reads a referenced document; NULL by default: the file
                 loader.
     expr_max_ops: with CF_EXT_EXPR, the most operations and literals one
                 expression may hold; 256 by default, 0 is unlimited, chosen
                 explicitly.
     writable:   (2.3) CF_TRUE makes the file an overrides file (D-128, D-225):
                 cf_write reads it again, applies the change and writes the
                 whole document back in its format, once the program has
                 granted it (cf_builder_writable). Its comments and layout are
                 lost on the first write; `meta` is not kept. The format must
                 be one that is written, and the encoding UTF-8; anything else
                 is CF_E_CAPABILITY at cf_builder_create. CF_FALSE by
                 default.
     lock:       (2.3) what a write of the file takes before it reads the file
                 and gives back after it: cf_lock_sidecar(), or a locker of the
                 program's own, which outlives the configuration (cf_lock.h).
                 It is advisory: a writer that does not take it is not
                 stopped. NULL, the default, takes nothing.
     wait_ms:    (2.3) how long a write waits for that lock, in milliseconds,
                 before it is refused with CF_E_BUSY. 0, the default, is not
                 set: cf_builder_write_wait's, else the locker's own
                 suggestion, else no wait.
     write_attempts: (2.3) how many times in all a write applies its change to
                 a file that another writer keeps changing, before CF_E_BUSY;
                 0, the default, is 3.
     read_attempts: (2.3) how many reads in all are made of a file that changes
                 while it is read; 0, the default, is 3.
     part:       (2.9) the one table of the file that is read, as if it were the
                 file: "tool.myapp" for [tool.myapp] of a file that programs
                 share, each name as the file writes it. The names outside it
                 need not be keys. A file without it has no keys; one with a
                 value or an array there is refused. NULL, the default: all of
                 the file. A build without CF_WITH_INCLUDE has only that.
     under:      (2.9) the key that every key of the file is under: "cache"
                 makes `size` cache.size. NULL, the default: none. A reference
                 in the file names a whole key as in any other. Neither goes with
                 `writable` (D-293). */
typedef struct cf_file_source_options {
    size_t                   size;
    const char*              format;
    unsigned                 flags;
    unsigned                 extensions;
    size_t                   max_depth;
    const char*              root;
    const cf_include_loader* loader;
    size_t                   expr_max_ops;
    cf_bool                  writable;
    const cf_locker*         lock;
    unsigned long            wait_ms;
    unsigned                 write_attempts;
    unsigned                 read_attempts;
    const char*              part;
    const char*              under;
} cf_file_source_options;

/* The legacy function symbol initializes only the original 2.1 fields.
   The macro below passes the size known to the caller.
   Guarantee: nothrow. A NULL `o` is ignored. */
CF_API void cf_file_source_options_init(cf_file_source_options* o);

/* Set the defaults within the supplied extent, bounded by the library's
   known size. NULL and extents smaller than the 2.1 layout are ignored.
   Guarantee: nothrow. */
CF_API void cf_file_source_options_init_sized(cf_file_source_options* o, size_t size);
#define cf_file_source_options_init(o)                                                 \
    cf_file_source_options_init_sized((o), sizeof(cf_file_source_options))

/* clang-format off */
/* A file as a source, with options. `o` NULL is cf_builder_file(b, name, rank, path,
   NULL, 0); cf_builder_file is this call over the matching options. A path whose last
   two extensions are `.cfx.` and a format's (`app.cfx.toml`) also turns CF_EXT_INCLUDE,
   CF_EXT_IMPORT and CF_EXT_EXPR on, in either call. With include and import on, a table that holds
   `"$include": "base.toml"` (the whole document) or `"$import": "shared.yaml#/db"` (a
   part, by RFC 6901) reads that document at the member's place, from the file's own
   directory and below (`root`), `max_depth` deep, a cycle always refused; a changed
   included file is noticed by cf_changed and the watchers. An `extensions` that clears
   CF_EXT_REF is refused (CF_E_CAPABILITY), as is an options `size`
   that does not reach `flags` (a member is read only where `size` reaches it).
   Guarantee: basic. the failure is held by the builder; cf_builder_create reports it. */
CF_NODISCARD CF_API cf_bool cf_builder_file_with(
    cf_builder* b, const char* name, int rank, const char* path,
    const cf_file_source_options* o);
/* clang-format on */

/* clang-format off */
/* The file that a key's value chooses (D-302): `pattern` with the value in place of its
 * one `*`, read after every other source, at `rank` like any.
 *
 *     cf_builder_text(b, "db", "sqlite", 0u);
 *     cf_builder_file_by(b, NULL, CF_RANK_USER_FILE, "db", "conf/db-*.toml", NULL);
 *     ./myapp --db mysql               reads conf/db-mysql.toml
 *
 * The value is the one that `key` has from every source and its default, and is a name:
 * 1 to 32 letters, digits, `_` and `-`, so that it leads out of no directory. A key with
 * no value, or an empty one, chooses none. The files are read in the order in which they
 * were added, so one may set the key that chooses the next, but not its own key to
 * something else, nor may a derived configuration (CF_E_POLICY). `name` NULL is the
 * key's; `o` as in cf_builder_file_with, but not `writable`. (2.9)
 * Guarantee: basic. the builder holds the first failure and cf_builder_create reports
 * it. */
CF_API cf_bool cf_builder_file_by(cf_builder* b, const char* name, int rank,
                                                 const char* key, const char* pattern,
                                                 const cf_file_source_options* o);
/* clang-format on */

/* An overrides file: cf_builder_file_with with CF_OPTIONAL and `writable`
   set, the file's name choosing its format. Read like any file, the file
   may be missing until the first write; writing stays off until the
   program grants it (cf_builder_writable). A file the reader refuses is
   never replaced, and a write that cannot keep the document whole writes
   nothing (D-128).
   Guarantee: basic. the failure is held by the builder; cf_builder_create
   reports it. */
CF_NODISCARD CF_API cf_bool cf_builder_overrides(cf_builder* b, const char* name,
                                                 int rank, const char* path);

/* The extensions a text names, as the bits of cf_file_source_options.extensions:
   "include,import" is CF_EXT_REF plus those two (`ref` adds nothing, `all` is include
   and import; lowercase, separated by commas, spaces ignored). An unknown name is
   CF_E_DEFINITION, listing the four; `expr` adds CF_EXT_EXPR. The
   one place the names are read, for `configforge gen build --extensions` and every
   binding.
   Guarantee: strong. `*bits` is written only on success. */
CF_NODISCARD CF_API cf_bool cf_extensions_parse(const char* text, unsigned* bits,
                                                cf_error* err);

/* A document the program holds in memory - fetched from a server,
   embedded in the binary, read from a database - as a source (D-73).
   `format` is named, or NULL for the name's extension and then the
   content, as for a file. Its places in explain() are `name` and the
   line. The `n` bytes are copied: the builder does not borrow them past
   the call, so a buffer freed afterwards is never read, and the document
   is read again on every reload.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_document(cf_builder* b, const char* name, int rank,
                                   const char* bytes, size_t n, const char* format,
                                   unsigned flags);

/* A whole document in one environment variable (`APP_CONFIG='{"server":
   {"port": 8080}}'`), opt-in per variable, read as a document is: the
   format named, or NULL for the content to decide (D-73). The variable
   is looked up at every load, so a reload sees what it holds then. Its
   places in explain() are the variable's name and the line; `name` is the
   source's (NULL: the variable). A variable that is not set is an error,
   and nothing with CF_OPTIONAL. The sources of pairs - cf_builder_env -
   are another thing: there is no format in `APP_PORT=80`.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_env_document(cf_builder* b, const char* name, int rank,
                                       const char* variable, const char* format,
                                       unsigned flags);

struct cf_codec;

/* A file read by a codec the caller supplies, for a format this library
   does not have; see cf_source_file_codec. The codec must outlive the
   configuration.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_file_codec(cf_builder* b, const char* name, int rank,
                                     const char* path, const struct cf_codec* codec,
                                     unsigned flags);

/* A format of one's own for the whole builder (D-68): its extensions
   choose it for the files and directories added after this call, its
   name finds it when a format is named, and cf_emit writes it from the
   configuration built - each ahead of the built-in codecs, so a
   program's choice is the one that holds. Registered on the builder,
   not in a table for the whole process: that would be global mutable
   state, and two parts of one program registering one name would be a
   conflict nobody could see. Here a second codec of the same name is
   refused. Borrowed: the codec must outlive the configuration. Up to
   CF_BUILDER_CODECS; false, the reason held for create, past that or
   for a codec without a size, a name or a way to read or write. */
#define CF_BUILDER_CODECS 8
/* Guarantee: basic. the builder stays valid and holds its first failure;
 * cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_codec(cf_builder* b, const struct cf_codec* codec);

struct cf_unpacker; /* IWYU pragma: export */

/* A decompression method of one's own for the whole builder (cf_compress.h;
   D-200): its extensions and its first bytes find it in the files,
   documents and directories added after this call, ahead of gzip and zstd.
   A copy of cf_gzip_unpacker() with other `defaults` is also how a program
   sets its own bounds. Borrowed: the method must outlive the
   configuration. As many as there is memory for. Refused, the reason held
   for create: a method with no size, name or way to unpack, a second one
   of the same name, and any in a build without CF_WITH_COMPRESS. (2.3)
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_unpacker(cf_builder* b, const struct cf_unpacker* u);

/* The codec a configuration reads and writes `format` with: one its
   builder was given, else the built-in one, else NULL.
   Guarantee: nothrow. NULL when no codec of that name is known. */
CF_API const struct cf_codec* cf_config_codec(const cf_config* c, const char* format);

/* A .env file, read with the environment's key mapping: a .env file is
   an environment written down, so the escape and the natural spelling
   behave identically in both.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_dotenv(cf_builder* b, const char* name, int rank,
                                 const char* path, const char* prefix, unsigned flags);

/* A drop-in directory: every file in byte order, all at one rank, so
   10-base losing to 90-site is precedence rather than a merge rule and
   explain() names the file that won.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_dir(cf_builder* b, const char* name, int rank,
                              const char* path, const char* format, unsigned flags);

/* A directory of secrets, one file a key, as containers mount them and
   systemd passes credentials (cf_source_secrets says how names map).
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_secrets(cf_builder* b, const char* name, int rank,
                                  const char* path, const char* prefix, unsigned flags);

/* systemd's credentials (LoadCredential=, SetCredential=,
   ImportCredential=): the directory $CREDENTIALS_DIRECTORY names, looked
   up at every load, read as cf_builder_secrets reads one - a credential's
   id is its key, or is mapped as an environment variable's name with
   `prefix`; the one trailing newline is dropped; CF_SENSITIVE is the
   contract's to give. Every value's place in explain() and in a report is
   "systemd credential <id> (<file>)"; `name` is the source's (NULL:
   "credentials"). The variable unset or empty is an error that names it,
   and nothing with CF_OPTIONAL; set, it must name a directory that can be
   read whole, optional or not (D-78, D-80). Not Linux only: the variable
   is read wherever it is set. Under CF_WITH_DIR, as the secrets
   directory is.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_credentials(cf_builder* b, const char* name, int rank,
                                      const char* prefix, unsigned flags);

/* A key of the Windows Registry and its subkeys (cf_source_registry
   says how names and types map). Windows only; elsewhere it fails by
   name, CF_OPTIONAL or not.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_registry(cf_builder* b, const char* name, int rank,
                                   const char* root, unsigned flags);

/* macOS's user defaults (CFPreferences) for one domain, as `defaults
   read <domain>` shows them: the current user's, on any host. A
   dictionary is a section and an array a list, as in a JSON file:
   Server = { Port = 9443; } is server.port. Names are lowered and a
   name no key can carry is an error naming it; a string is text the
   contract types (`defaults write` writes strings unless told -int),
   a number is an int or a real, a boolean a bool, and a date or data
   is refused by name. Each value's place in explain() and a report is
   "defaults <domain> <path>", Server/Port. `name` is the source's
   (NULL: the domain). A domain with no values is an error, and nothing
   with CF_OPTIONAL. macOS only, under CF_WITH_PREFERENCES (off by
   default: it links CoreFoundation); elsewhere it fails by name,
   CF_OPTIONAL or not. Not watched: cf_changed does not see a change to
   it, as it does not for the Registry. The other scopes (this host
   only, any user, managed) are not read (D-87).
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_preferences(cf_builder* b, const char* name, int rank,
                                      const char* domain, unsigned flags);

/* A SQLite store (CF_WITH_SQLITE): typed values, each with what its
   writer said about it. cf_write writes one, when it is granted.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_store(cf_builder* b, const char* name, int rank,
                                const char* path, unsigned flags);

/* Allow cf_write to write the source of this name - the program's
   permission, as against the source's capability. Every source is read
   only until granted. A grant to a source that cannot be written, or to
   no source of that name, fails cf_builder_create, before anything is
   read. A derived configuration keeps the grants of the one it came
   from.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_writable(cf_builder* b, const char* source_name);

/* How long a write waits for another writer of the same file or store, in
   milliseconds, before it is refused with CF_E_BUSY: for a store, and for an
   overrides file with a `lock` whose own `wait_ms` is 0. 0, the default: not set.
   Guarantee: strong. CF_FALSE for a NULL builder, which is all that fails. */
CF_API cf_bool cf_builder_write_wait(cf_builder* b, unsigned long wait_ms);

/* Register a source the caller built itself. The source object is
   copied, so the caller's may be on the stack; any state it points at
   must outlive the configuration.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_source(cf_builder* b, const cf_source* s);

/* Guarantee: basic. the builder stays valid and holds its first failure;
 * cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_define(cf_builder* b, const cf_def* d);

/* The contract from a JSON Schema - the text, or a file - as
   cf_defset_schema reads one: the definitions cf_schema would write
   back. A keyword it does not read is refused by name and place, and
   cf_builder_create reports it. (1.2)
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_schema(cf_builder* b, const char* text, size_t n,
                                 const char* name);
CF_API cf_bool cf_builder_schema_file(cf_builder* b, const char* path);

/* A rule across keys, checked when the configuration is made, after every
   key's own (D-211): `key`, given, requires every one of the `n` `others`
   (CF_REL_REQUIRES); its number is at least others[0]'s (CF_REL_AT_LEAST,
   two integers or two reals); exactly one of `key` and `others` is given
   (CF_REL_ONE_OF), or at most one (CF_REL_AT_MOST_ONE, 2.8); or, when its value is
   `value`, read as the key's type, every one of `others` is given (CF_REL_IF_EQUALS);
   or its text matches the pattern `value` (CF_REL_MATCHES, 2.3, a key of text and one
   for a key, `others` NULL and `n` 0, a build with CF_WITH_PATTERN: the schema's
   `pattern`, D-218). `value` is NULL for the other kinds. A source gives a key; its
   default does not, but is a value that CF_REL_AT_LEAST, CF_REL_IF_EQUALS and
   CF_REL_MATCHES see. Keys of a list's tables or a map's, "peers.*.key" and
   "peers.*.cert", are related within each table (2.9, D-305): all of them are then in
   that table, and the innermost "*" or "<name>" says which. A configuration that breaks
   one is refused with CF_E_VALIDATE, the keys and their places, no value. The keys are
   defined first: an unknown one or kind, and a type the kind does not take, is
   CF_E_DEFINITION here, in `err` (may be NULL). A write (cf_set) is checked key by key,
   and a relation it breaks at the next load.

   Guarantee: basic. the builder stays valid and holds its first failure, this one too;
   cf_builder_create reports it. */
CF_NODISCARD CF_API cf_bool cf_builder_relation(cf_builder* b, cf_relation kind,
                                                const char*        key,
                                                const char* const* others, size_t n,
                                                const char* value, cf_error* err);

/* The most steps one match of a CF_REL_MATCHES pattern may take before the value
   is refused with CF_E_VALIDATE: 1,000,000 by default, 0 is unlimited. The steps
   a match needs grow with the text's length times the pattern's, never faster.
   Guarantee: strong. CF_FALSE for a NULL builder, which is all that fails. */
CF_NODISCARD CF_API cf_bool cf_builder_pattern_budget(cf_builder*   b,
                                                      unsigned long steps);

/* Exempt a prefix from unknown-key rejection, for a key space the
   program cannot know in advance: a plugin's settings are not in the
   contract because the plugin is not either.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_open(cf_builder* b, const char* prefix);

/* An environment variable that also gives `key`, by its whole name, without the
   prefix: cf_builder_env_name(b, "server.port", "PORT") (D-285). Every source of
   the environment has it, and every .env file. The name made from the key,
   APP_SERVER_PORT, stays and wins over it; of two names for one key the one that
   was given first wins. The key is defined before. Refused are a key that is not
   defined or is a member of a list's tables, a name that is empty or has a '=',
   and one that another key has. (2.8)
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_env_name(cf_builder* b, const char* key, const char* name);

/* What a table of keys is for, or a command: cf_builder_describe(b, "server", "Where
   it listens") (D-303). The usage puts the keys of the table under a line with its
   name and the text, and what a command does behind its name; a man page, a sample
   file and a schema have the text too. The innermost table that has a text is a key's.
   The keys are defined before. A list's tables are "servers.*". A second text of one
   table is the one that stays. Refused are a name that no key is under and that is no
   command, and an empty text. (2.9)
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_describe(cf_builder* b, const char* table, const char* text);

/* One more name for `key` on the command line, without its dashes:
   cf_builder_alias(b, "server.port", "p") takes -p 80, -p80 and -p=80, and a longer
   name --port 80 (D-295). Several flags of one letter are one word, -xvf. The key is
   defined before, and is no member of a list's tables; a name is one key's. It is
   cf_def.aliases for a definition that is made by a shorthand. (2.9)
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_alias(cf_builder* b, const char* key, const char* name);

/* The next argument without a dash gives `key`: after
       cf_builder_argument(b, "from");
       cf_builder_argument(b, "to");
   `copy a b` is --from=a --to=b (D-295). What is behind a "--" is an argument too,
   and "-" is one. A list takes all that are left, so it is the last. With one of these
   calls an argument more than the program takes is refused; without any, arguments
   are the program's own and are passed over. A key that has to be given is
   CF_REQUIRED. The key is defined before. (2.9)
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_argument(cf_builder* b, const char* key);

/* The limits a builder keeps, as options (D-220). `size` first, and
   cf_limit_options_init writes it with the defaults; a NULL `o` is the
   defaults too. Each member's default is the old fixed number. */
typedef struct cf_limit_options {
    size_t size;
    size_t max_open_prefixes; /* most cf_builder_open prefixes; default
                                 CF_MAX_OPEN_PREFIXES (8); 0 is unlimited */
} cf_limit_options;

/* Guarantee: nothrow. */
CF_API void cf_limit_options_init(cf_limit_options* o);

/* Sets the limits of `b`, before or between its calls to cf_builder_open.
   CF_FALSE for a NULL `b`, or an `o` whose `size` does not reach
   `max_open_prefixes`; and, with the failure held for cf_builder_create as
   the builder's others are (CF_E_DEFINITION, "more than N open
   prefixes"), when `b` already holds more prefixes than the new limit. A
   derived configuration (cf_derive) and a write keep the limit.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_limits(cf_builder* b, const cf_limit_options* o);

/* Tighten this builder's document limits without changing its build.
   max_depth counts the document as level 1; 0 uses CF_MAX_DEPTH.
   max_decode_bytes is a ceiling on the D-82 charge for keys and values
   in each flattened document, including its expanded includes. It does
   not measure total RAM; 0 uses the normal budget.
   A depth past CF_MAX_DEPTH raises it for these documents, up to
   CF_DEPTH_CEILING; the room then comes from the builder's allocator
   (D-331). Applies at create to document sources, including files.
   False for a NULL builder or a depth above CF_DEPTH_CEILING. Separate
   builders may choose different limits.
   Guarantee: strong. Neither limit changes on refusal. */
CF_NODISCARD CF_API cf_bool cf_builder_document_limits(cf_builder* b, size_t max_depth,
                                                       size_t max_decode_bytes);

/* The most levels of a document that is written from this configuration (cf_emit, a
   save), the document the first. 0, the default, is the number the readers have:
   cf_builder_document_limits' when it was set, so that what is written can be read
   again, and CF_MAX_DEPTH otherwise. False for a NULL builder or a depth above
   CF_DEPTH_CEILING. (2.15, D-330, D-331)
   Guarantee: strong. The limit does not change on refusal. */
CF_NODISCARD CF_API cf_bool cf_builder_document_write_depth(cf_builder* b,
                                                            size_t      max_depth);

/* Guarantee: basic. the builder stays valid and holds its first failure;
 * cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_bool(cf_builder* b, const char* key, cf_bool dflt,
                               unsigned flags);

/* Guarantee: basic. the builder stays valid and holds its first failure;
 * cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_int(cf_builder* b, const char* key, cf_i64 dflt, cf_i64 min,
                              cf_i64 max, unsigned flags);

/* Guarantee: basic. the builder stays valid and holds its first failure;
 * cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_text(cf_builder* b, const char* key, const char* dflt,
                               unsigned flags);
#if CF_WITH_REAL
/* Guarantee: basic. the builder stays valid and holds its first failure;
 * cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_real(cf_builder* b, const char* key, double dflt, double min,
                               double max, unsigned flags);
#endif

/* One spelling for every scalar type (D-74), and the one every binding
   passes through. The default and the bounds are text, read by the
   rules a file's value is; `type` names the type, or is CF_TYPE_NULL
   for "the default decides": "true" a bool, "8080" an int, "0.5" a
   real, anything else text. `min` and `max` bound an int or a real and
   are NULL for no range. A default or a bound that does not read as the
   type is refused, a range on a bool or text is refused, and so is a
   key with neither a type nor a default. (1.3)
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_key(cf_builder* b, const char* key, cf_type type,
                              const char* dflt, const char* min, const char* max,
                              unsigned flags);

/* C11 adds CF_DEFINE(b, key, dflt), the type the default's C type:
   CF_DEFINE(b, "server.port", 8080), CF_DEFINE(b, "tls.enabled",
   (_Bool)0), CF_DEFINE(b, "server.host", "0.0.0.0"). Not under C89. */
#if CF_HAVE_C11 && !defined(__cplusplus)
static inline cf_bool cf_define_b_(cf_builder* b, const char* k, _Bool d) {
    return cf_builder_bool(b, k, d ? CF_TRUE : CF_FALSE, 0);
}
static inline cf_bool cf_define_i_(cf_builder* b, const char* k, cf_i64 d) {
    return cf_builder_int(b, k, d, 0, 0, 0);
}
static inline cf_bool cf_define_t_(cf_builder* b, const char* k, const char* d) {
    return cf_builder_text(b, k, d, 0);
}
#if CF_WITH_REAL
static inline cf_bool cf_define_r_(cf_builder* b, const char* k, double d) {
    return cf_builder_real(b, k, d, 0.0, 0.0, 0);
}
#define CF_DEFINE_REAL_ , float : cf_define_r_, double : cf_define_r_
#else
#define CF_DEFINE_REAL_
#endif
#define CF_DEFINE(b, key, dflt)                                                        \
    _Generic((dflt),                                                                   \
        _Bool: cf_define_b_,                                                           \
        char: cf_define_i_,                                                            \
        signed char: cf_define_i_,                                                     \
        unsigned char: cf_define_i_,                                                   \
        short: cf_define_i_,                                                           \
        unsigned short: cf_define_i_,                                                  \
        int: cf_define_i_,                                                             \
        unsigned: cf_define_i_,                                                        \
        long: cf_define_i_,                                                            \
        unsigned long: cf_define_i_,                                                   \
        long long: cf_define_i_,                                                       \
        char*: cf_define_t_,                                                           \
        const char*: cf_define_t_ CF_DEFINE_REAL_)((b), (key), (dflt))

/* C11 also checks a definition whose key, default and bounds are
   constants, as the library would at create, and refuses it at compile
   time (D-75): CF_DEFINE_INT(b, "server.port", 8080, 1, 65535, 0),
   CF_DEFINE_TEXT(b, "server.mode", "dev", 1, 8, 0). The key and a text
   default are string literals and the rest constant expressions; for a
   value known only at run time, cf_builder_int or a cf_def. A real's
   range is not a C11 constant expression and is checked at create. */
static inline cf_bool cf_define_tl_(cf_builder* b, const char* k, const char* d,
                                    size_t n, size_t lo, size_t hi, unsigned flags) {
    cf_def def;
    cf_def_init(&def, CF_TYPE_TEXT, k);
    def.flags       = flags;
    def.min_len     = lo;
    def.max_len     = hi;
    def.has_default = CF_TRUE;
    cf_value_text(&def.default_value, d, n);
    return cf_builder_define(b, &def);
}

/* D-75 in C11: what the compiler can check of a definition whose
   key, default and bounds are constants, refused in the library's
   words. Each is a declaration, for a struct or a block;
   CF_C11_CHECKED_ makes a list of them an expression, so that a
   macro can check and still return what the call returns. The code
   doctor gen writes uses them too. Not for programs to call. */
/* NOLINTBEGIN(bugprone-macro-parentheses) */
#define CF_C11_KEY_(k)                                                                 \
    _Static_assert(sizeof("" k) > 1 && sizeof("" k) <= CF_KEY_MAX,                     \
                   "configforge: a key empty or longer than CF_KEY_MAX")
#define CF_C11_RANGE_(d, lo, hi)                                                       \
    _Static_assert((cf_i64)(lo) <= (cf_i64)(hi),                                       \
                   "configforge: a range whose low end is above its high end");        \
    _Static_assert((cf_i64)(lo) == (cf_i64)(hi) ||                                     \
                       ((cf_i64)(lo) <= (cf_i64)(d) && (cf_i64)(d) <= (cf_i64)(hi)),   \
                   "configforge: a default outside its own range")
#define CF_C11_LEN_(t, lo, hi)                                                         \
    _Static_assert((hi) == 0 || (lo) <= (hi),                                          \
                   "configforge: a length range whose low end is above its high end"); \
    _Static_assert(sizeof("" t) > (size_t)(lo),                                        \
                   "configforge: a text default shorter than its min_len");            \
    _Static_assert((hi) == 0 || sizeof("" t) <= (size_t)(hi) + 1u,                     \
                   "configforge: a text default longer than its max_len")
#define CF_C11_DEFAULTED_(flags)                                                       \
    _Static_assert(((flags) & CF_REQUIRED) == 0,                                       \
                   "configforge: required and defaulted at once")
#define CF_C11_CHECKED_(decls)                                                         \
    ((void)CF_C11_WARN_OFF_ sizeof(struct {                                            \
        decls;                                                                         \
        int cf_checked_;                                                               \
    }))
/* NOLINTEND(bugprone-macro-parentheses) */

#define CF_DEFINE_INT(b, key, dflt, min, max, flags)                                   \
    (CF_C11_CHECKED_(CF_C11_KEY_(key); CF_C11_RANGE_(dflt, min, max);                  \
                     CF_C11_DEFAULTED_(flags)),                                        \
     cf_builder_int((b), "" key, (cf_i64)(dflt), (cf_i64)(min), (cf_i64)(max),         \
                    (unsigned)(flags)))
#define CF_DEFINE_TEXT(b, key, dflt, min_len, max_len, flags)                          \
    (CF_C11_CHECKED_(CF_C11_KEY_(key); CF_C11_LEN_(dflt, min_len, max_len);            \
                     CF_C11_DEFAULTED_(flags)),                                        \
     cf_define_tl_((b), "" key, "" dflt, sizeof("" dflt) - 1u, (size_t)(min_len),      \
                   (size_t)(max_len), (unsigned)(flags)))
#endif

/* Guarantee: nothrow. */
CF_API void cf_builder_unknown(cf_builder* b, cf_unknown_policy policy);

/* What a refused value does to every definition the builder holds, those a
   schema loaded included: call it after they are defined. CF_INVALID_STRICT
   (the default of a definition) fails cf_builder_create at the first refused
   value; CF_INVALID_FALLBACK refuses the candidate, keeps it in the chain
   with its reason, and goes on, so a report can say what was refused (D-214).
   Definitions added afterwards keep their own choice. A NULL builder or a
   mode that is neither is ignored. */

/* Guarantee: nothrow. */
CF_API void cf_builder_on_invalid(cf_builder* b, cf_on_invalid mode);

/* Where what deserves a log line and is not an error goes (cf_log.h):
   unknown keys under CF_UNKNOWN_WARN, deprecated keys in use, values
   refused and fallen back from. Events below `min` are not made. A
   configuration derived from this one logs to the same place.
   Guarantee: nothrow. */
CF_API void cf_builder_log(cf_builder* b, cf_log_fn fn, void* user, cf_log_level min);

#define CF_MISSING_SILENT 0

/* How loud it is that `what` is not there (2.15, D-332): an optional source, by its
   name or its path, or a defined key that no source gives. CF_MISSING_SILENT says
   nothing; CF_LOG_DEBUG to CF_LOG_WARN tell cf_builder_log's function, as
   "missing-source" or "missing-value"; CF_LOG_ERROR fails cf_builder_create. NULL is
   every optional source, and every key that is left with no value: one whose default
   is used only when it is named. What is named wins over NULL, and the later of two
   calls for one name over the earlier. Nothing makes a key that is CF_REQUIRED, or a
   source without CF_OPTIONAL, less than an error. A name that is neither a source nor
   a key fails cf_builder_create; so does the member of a list or a table, which is
   asked of the whole. A source that names no path - the environment, a variable's
   document - is never told. Asked at each build: a reload tells again. A derived
   configuration tells nothing. False for a NULL builder, another level, no room.
   Guarantee: strong. */
CF_NODISCARD CF_API cf_bool cf_builder_missing(cf_builder* b, const char* what,
                                               int level);

/* The program's answer for a key that is CF_REQUIRED and that no source gives: write
   the value as text and its NUL into `buf`, and return CF_TRUE; CF_FALSE leaves it
   missing. The text is read, checked and shown like any other's, from a source named
   "asked" that only a default is below. */
typedef cf_bool (*cf_ask_fn)(void* user, const char* key, char* buf, size_t cap);

/* Ask `fn` for them, a prompt for one (2.15, D-332), once a key and a build: a reload
   that builds with it asks again. Not for a list, a member of one, or a key of
   another command. Calls back during cf_builder_create, on its thread. False for a
   NULL builder or `fn`, a second call, or no room for a source.
   Guarantee: strong. */
CF_NODISCARD CF_API cf_bool cf_builder_ask(cf_builder* b, cf_ask_fn fn, void* user);

/* Takes an error of cf_builder_create, or with severity CF_LOG_WARN what a
   log would be told (cf_builder_log). `e` is valid during the call only. */
typedef void (*cf_error_handler)(const cf_error* e, int severity, void* user);

/* What cf_builder_create does with its errors (D-51: `size` first, set by the
   init, which writes the defaults). */
typedef struct cf_error_options {
    size_t  size;
    cf_bool collect;          /* CF_FALSE (default): stop at the first error.
                                 CF_TRUE: go on after an error of one key or one
                                 source, to find the others */
    cf_error_handler handler; /* called for each error and each warning; NULL
                                 (default) for none */
    void* user;               /* given to it */
} cf_error_options;

/* Guarantee: nothrow. */
CF_API void cf_error_options_init(cf_error_options* o);

/* How this build treats its errors (D-209). The options are copied; NULL takes
   them back. With `collect` the build still fails when there was an error, and
   returns the first; a check is left out when what it reads was itself refused,
   or may be in a source that could not be read, so no error is only another's
   echo. No message has a sensitive key's value. The handler must not touch the
   builder. A derived configuration does not have it. CF_FALSE for a NULL `b`,
   options of another layout, or no memory, which cf_builder_create then says.
   Guarantee: basic. the builder stays valid and is destroyed only by create or abort.
 */
CF_NODISCARD CF_API cf_bool cf_builder_errors(cf_builder* b, const cf_error_options* o);

/* Record which keys the program reads, for finding configuration
   nothing uses. Off by default, and nothing changes for a read when it
   is off. On, a key counts as read the first time cf_get_*, cf_try_*,
   cf_has or cf_type_of asks for it through this snapshot; listing or
   reporting is not a read. Reads stay safe concurrently (D-14): the
   flag is atomic and written once. A configuration derived from this
   one tracks too, from nothing. cf_was_read and cf_read_count answer;
   cf_report adds "read" to every key, a boolean, so a blind report
   still carries no value.
   Guarantee: nothrow. */
CF_API void cf_builder_track_reads(cf_builder* b);

/* Record the reads the contract does not have (D-121): a typed read
   (cf_get_*, cf_try_*) of a key the contract does not define and that is
   under no open prefix, or whose value, or definition when it has no
   value, has another type than the read asked for. cf_has, cf_type_of
   and cf_explain ask what is there, and are not reads. Off by default;
   independent of cf_builder_track_reads. A configuration derived from
   this one tracks too, from nothing. Sixteen distinct (key, kind,
   wanted) are kept, claimed without a lock; the rest are lost. No value
   is recorded. cf_misreads and cf_misread_at answer, and cf_report adds
   a "misreads" array.
   Guarantee: nothrow. */
CF_API void cf_builder_track_misreads(cf_builder* b);

/* Digest every sensitive value under this key (D-85): SipHash-2-4,
   written "sip24:<id>:<16 hex digits>", in place of the unkeyed
   FNV-1a digest, wherever a value-blind report, a full one or the
   fingerprint stands a digest for a secret. Without a key a digest
   can be tested against guesses - a PIN in a moment; with one it
   cannot, and reports made under one key still compare. `id` is the
   key's own digest, so two keys are told apart without either being
   shown. `n` must be 16; the bytes are copied and wiped with the
   configuration, and a derived configuration keeps them.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_digest_key(cf_builder* b, const unsigned char* key, size_t n);

/* How a configuration's buffers may grow (D-61, D-175).
   CF_SIZING_MANUAL is the build's own limits (CF_KEY_MAX and its
   siblings), as before and the default. CF_SIZING_SEMI lets a buffer
   grow from the allocator up to `cap` bytes; CF_SIZING_DYNAMIC has no
   limit but memory, or `cap` when it is not 0. A build with fixed limits
   (CF_FIXED_LIMITS, the minimal profile) takes MANUAL only. */
typedef enum cf_sizing {
    CF_SIZING_MANUAL  = 0,
    CF_SIZING_SEMI    = 1,
    CF_SIZING_DYNAMIC = 2
} cf_sizing;

typedef struct cf_sizing_options {
    size_t    size; /* sizeof(cf_sizing_options): set by cf_sizing_options_init */
    cf_sizing mode; /* default CF_SIZING_MANUAL */
    size_t    cap;  /* the largest one grown buffer may be, in bytes; 0 (the default)
                       is none, and is refused for CF_SIZING_SEMI */
} cf_sizing_options;

/* Guarantee: nothrow. */
CF_API void cf_sizing_options_init(cf_sizing_options* o);

/* Sets the sizing mode of what this builder creates; the last call wins,
   and once cf_builder_create has run the mode is fixed. NULL options are
   the defaults, CF_SIZING_MANUAL. CF_FALSE, with the error held for
   cf_builder_create, for a NULL builder, options too small to hold a cap,
   an unknown mode, SEMI with a cap of 0 (CF_E_POLICY), or a mode other than
   MANUAL in a build with fixed limits (CF_E_CAPABILITY). A derived
   configuration keeps its original's mode.
   Guarantee: basic. the builder stays valid and holds its first failure; the mode and
   the cap are as they were when the options are refused. */
CF_NODISCARD CF_API cf_bool cf_builder_sizing(cf_builder*              b,
                                              const cf_sizing_options* o);

/* Fills `o` (its `size` is read first and kept) with the mode and cap this
   configuration was built with. CF_FALSE for a NULL argument or options
   too small to hold a cap.
   Guarantee: strong. A query; `o` is not written when it returns CF_FALSE. */
CF_NODISCARD CF_API cf_bool cf_config_sizing(const cf_config* c, cf_sizing_options* o);

/* How numbers are read (D-241). The defaults are the behaviour before
   the options existed: no text kept, a real below the smallest
   subnormal read as zero, infinity and NaN refused. */
#define CF_UNDERFLOW_ZERO 0   /* a real too small for a double reads as 0 */
#define CF_UNDERFLOW_REFUSE 1 /* it is refused, CF_REASON_NUMBER_RANGE */
#define CF_NONFINITE_REFUSE 0 /* inf and nan are refused */
#define CF_NONFINITE_ACCEPT                                                            \
    1                        /* TOML's inf and nan, YAML's .inf and .nan are           \
                                reals; no bound of a definition holds NaN */
#define CF_OVERFLOW_REFUSE 0 /* a number past 64 bits or a double is refused */
#define CF_OVERFLOW_TEXT                                                               \
    1 /* in JSON, TOML and YAML it is text, its literal,                               \
         which cf_get_number_text gives and cf_emit                                    \
         writes bare; a definition of an int or a real                                 \
         still refuses it */

typedef struct cf_number_options {
    size_t  size;      /* sizeof(cf_number_options): set by cf_number_options_init */
    cf_bool keep_text; /* keep each number's literal for cf_get_number_text;
                          default CF_FALSE */
    int underflow;     /* default CF_UNDERFLOW_ZERO */
    int nonfinite;     /* default CF_NONFINITE_REFUSE */
    int overflow;      /* default CF_OVERFLOW_REFUSE; read when `size` reaches it */
} cf_number_options;

/* Guarantee: nothrow. */
CF_API void cf_number_options_init(cf_number_options* o);

/* Sets how what this builder creates reads numbers; the last call wins.
   NULL options are the defaults. CF_FALSE, with the error held for
   cf_builder_create, for a NULL builder, options too small to hold
   `nonfinite` or a value no macro above names (CF_E_POLICY). A derived
   configuration keeps its original's options.
   Guarantee: basic. the builder stays valid and holds its first failure; the
   options are as they were when they are refused. */
CF_NODISCARD CF_API cf_bool cf_builder_numbers(cf_builder*              b,
                                               const cf_number_options* o);

/* Guarantee: strong. The configuration is made apart and published at the end. The
 * builder is consumed whether this succeeds or fails, and the failure is in `err`; no
 * half-made configuration exists. */
CF_NODISCARD CF_API cf_config* cf_builder_create(cf_builder* b, cf_error* err);

/* A configuration made before the program runs, to be looked at: in a build, in a
   review, for a report. Its sources need not be all that the run will have. */
typedef enum cf_prediction {
    /* The run brings sources that are not here: a required key with no value, and a
       policy that names none of the sources here, are not refused. */
    CF_PREDICT_LATER = 1,
    /* What the contract refuses does not fail the build: the next source's value
       stands, as CF_INVALID_FALLBACK has it, and the refusals and the required keys
       that are missing are there for the report. A source that cannot be read still
       fails. */
    CF_PREDICT_REFUSED = 2
} cf_prediction;

/* Makes what cf_builder_create gives a prediction, `what` one or both of the above;
   a program does not run on one. False for a NULL builder and for a bit that is none of
   them (CF_E_POLICY). (2.18)
   Guarantee: basic. The builder stays valid and holds its first failure. */
CF_NODISCARD CF_API cf_bool cf_builder_predict(cf_builder* b, unsigned what);

/* ------------------------------------------------------------------ *
 * Reading
 *
 * These do not fail. Everything that can go wrong was detected while
 * the configuration was being built and reported once, there.
 *
 * A read of the wrong type returns the fallback rather than coercing:
 * with a definition present that is a programming error, and coercing
 * would hide it. cf_try_* distinguishes absent from wrong-type for
 * callers who want to know, and cf_type_of answers directly.
 * ------------------------------------------------------------------ */

/* Guarantee: nothrow. The fallback for an absent key or another type.
   Thread: safe.
   Signal: safe.
   Alloc: none. */
CF_API cf_bool     cf_get_bool(const cf_config* c, const char* key, cf_bool fallback);
CF_API cf_i64      cf_get_int(const cf_config* c, const char* key, cf_i64 fallback);
CF_API const char* cf_get_text(const cf_config* c, const char* key,
                               const char* fallback);
#if CF_WITH_REAL
/* Guarantee: nothrow. The fallback for an absent key or another type.
   Thread: safe.
   Signal: safe.
   Alloc: none. */
CF_API double cf_get_real(const cf_config* c, const char* key, double fallback);
#endif

/* Pointer and length, for text that may contain anything. The stored
   value is NUL-terminated as well, so cf_get_text stays free.
   Guarantee: nothrow. The fallback for an absent key or another type.
   Thread: safe.
   Signal: safe.
   Alloc: none. */
CF_API const char* cf_get_text_n(const cf_config* c, const char* key, size_t* len,
                                 const char* fallback);

/* An int's or a real's literal as its document spelt it (sign, digits,
   point, exponent, TOML's underscores), NUL-terminated, its length in
   *len when `len` is not NULL; for a value with no literal (a binary
   format's, a default, a reference's result, a unit's) the shortest text
   that reads back exactly. NULL when the key is absent, its value is no
   number, or the builder did not set cf_number_options.keep_text (D-241).
   The text lives as long as the configuration.
   Guarantee: strong. A query; `len` is not written when it returns NULL.
   Thread: safe.
   Signal: safe.
   Alloc: none. */
CF_API const char* cf_get_number_text(const cf_config* c, const char* key, size_t* len);

/* CF_OK, CF_E_KEY when absent, CF_E_CONVERT on a type mismatch.
   Guarantee: strong. A read; the configuration is untouched and `out` is unspecified
   unless the result is CF_OK.
   Thread: safe.
   Signal: safe.
   Alloc: none. */
CF_NODISCARD CF_API cf_code cf_try_bool(const cf_config* c, const char* key,
                                        cf_bool* out);
CF_NODISCARD CF_API cf_code cf_try_int(const cf_config* c, const char* key,
                                       cf_i64* out);
CF_NODISCARD CF_API cf_code cf_try_text(const cf_config* c, const char* key,
                                        const char** out, size_t* len);
#if CF_WITH_REAL
/* Guarantee: strong. A read; the configuration is untouched and `out` is unspecified
 * unless the result is CF_OK.
 * Thread: safe.
 * Signal: safe.
 * Alloc: none. */
CF_NODISCARD CF_API cf_code cf_try_real(const cf_config* c, const char* key,
                                        double* out);
#endif

/* C11: one cf_get, typed by where the value goes (D-53).

       int  port;   if (cf_get(cfg, "server.port", &port) != CF_OK) ...
       bool tls;    cf_get(cfg, "tls.enabled", &tls);
       const char* host;  cf_get(cfg, "server.host", &host);

   int, long, long long, bool, double and const char*. CF_OK, CF_E_KEY
   when absent, CF_E_CONVERT for another type or for an integer the
   target cannot hold - never a truncated one. In C89 the cf_try_
   functions above say the same. */
#if CF_HAVE_C11 && !defined(__cplusplus)
/* An integer the target cannot hold does not survive the round trip:
   implementation-defined, never undefined, and no <limits.h> in a
   public header. */
CF_INLINE cf_code cf_get_int_(const cf_config* c, const char* k, int* out) {
    cf_i64  v;
    cf_code r = cf_try_int(c, k, &v);
    if (r == CF_OK && (cf_i64)(int)v != v) {
        return CF_E_CONVERT;
    }
    if (r == CF_OK) {
        *out = (int)v;
    }
    return r;
}
CF_INLINE cf_code cf_get_long_(const cf_config* c, const char* k, long* out) {
    cf_i64  v;
    cf_code r = cf_try_int(c, k, &v);
    if (r == CF_OK && (cf_i64)(long)v != v) {
        return CF_E_CONVERT;
    }
    if (r == CF_OK) {
        *out = (long)v;
    }
    return r;
}
CF_INLINE cf_code cf_get_llong_(const cf_config* c, const char* k, long long* out) {
    cf_i64  v;
    cf_code r = cf_try_int(c, k, &v);
    if (r == CF_OK) {
        *out = (long long)v;
    }
    return r;
}
CF_INLINE cf_code cf_get_bool_(const cf_config* c, const char* k, _Bool* out) {
    cf_bool v;
    cf_code r = cf_try_bool(c, k, &v);
    if (r == CF_OK) {
        *out = (v != 0);
    }
    return r;
}
CF_INLINE cf_code cf_get_text_(const cf_config* c, const char* k, const char** out) {
    size_t n;
    return cf_try_text(c, k, out, &n);
}
#if CF_WITH_REAL
#define CF_GET_REAL_ , double* : cf_try_real
#else
#define CF_GET_REAL_
#endif
#define cf_get(c, key, out)                                                            \
    _Generic((out),                                                                    \
        int*: cf_get_int_,                                                             \
        long*: cf_get_long_,                                                           \
        long long*: cf_get_llong_,                                                     \
        _Bool*: cf_get_bool_,                                                          \
        const char**: cf_get_text_ CF_GET_REAL_)((c), (key), (out))
#endif

/* CF_TYPE_NULL when the key is absent.
   Guarantee: nothrow. CF_TYPE_NULL for an absent key. */
CF_API cf_type cf_type_of(const cf_config* c, const char* key);

/* Guarantee: strong. A query; it changes nothing. */
CF_NODISCARD CF_API cf_bool cf_has(const cf_config* c, const char* key);

/* Read coverage (cf_builder_track_reads). CF_FALSE and 0 for a
   configuration that does not track. cf_read_count counts keys, not
   reads; neither of these is itself a read.
   Guarantee: strong. A query; it changes nothing. */
CF_NODISCARD CF_API cf_bool cf_tracks_reads(const cf_config* c);
CF_NODISCARD CF_API cf_bool cf_was_read(const cf_config* c, const char* key);

/* Guarantee: nothrow. */
CF_API size_t cf_read_count(const cf_config* c);

/* What a misread was (D-121): no definition for the key, or another type. */
typedef enum cf_misread_kind {
    CF_MISREAD_UNDEFINED = 1,
    CF_MISREAD_TYPE      = 2
} cf_misread_kind;

/* Misreads (cf_builder_track_misreads). cf_misreads is the number of
   distinct (key, kind, wanted) recorded, 0 for a configuration that does
   not track or NULL. cf_misread_at gives the i-th in the order first
   recorded: CF_FALSE past the end or when not tracking; any out pointer
   may be NULL; `*key` is owned by the configuration and valid until it
   is freed (cut at CF_KEY_MAX - 1 bytes). `found` is CF_TYPE_NULL for an
   undefined key. Neither is itself a read.
   Guarantee: strong. A query; it changes nothing. */
CF_NODISCARD CF_API cf_bool cf_tracks_misreads(const cf_config* c);
/* Guarantee: strong. A query; it changes nothing. */
CF_API size_t cf_misreads(const cf_config* c);
/* Guarantee: strong. A query; it changes nothing. */
CF_NODISCARD CF_API cf_bool cf_misread_at(const cf_config* c, size_t i,
                                          const char** key, cf_misread_kind* kind,
                                          cf_type* wanted, cf_type* found);

/* ------------------------------------------------------------------ *
 * Diagnostics
 *
 * No setup, no flag, no build option. The provenance chain is what
 * get() reads, so printing it costs nothing that was not already paid.
 *
 * A key defined CF_SENSITIVE, or named like a secret - password, token,
 * api_key - and not CF_NOT_SECRET, has its chain shown in full and its
 * values shown as "<sensitive>": which source won and where it was set is
 * the question, and it is not the secret.
 *
 * The name of a list or a table explains each key it holds, a blank line
 * between them (2.4). A key that nothing gives says so, and a name that
 * nothing defines either names the nearest that is defined (2.15).
 * ------------------------------------------------------------------ */

/* Guarantee: strong. The configuration is untouched; the size needed is returned and
 * `buf` is the caller's. */
CF_API size_t cf_explain(const cf_config* c, const char* key, char* buf, size_t cap);

/* cf_explain with every secret shown (2.15, D-329). Nothing in this library calls it:
 * where the text goes, and who reads it there, is the caller's to answer for.
 * Guarantee: strong. As cf_explain. */
CF_API size_t cf_explain_revealed(const cf_config* c, const char* key, char* buf,
                                  size_t cap);

/* Where the value `key` has was set, as every message of this library says it:
 * "app.toml:3:8", "MYAPP_PORT", or the source's name when it has no places of
 * its own. For a program's own refusal of a value it converts itself. NULL when
 * the key has no value; the text is the configuration's and lives as long.
 * Guarantee: nothrow. */
CF_API const char* cf_where(const cf_config* c, const char* key);

/* The same chain as JSON, for an administration endpoint or a tool:
   cf_report_key_write says what it holds. CF_REPORT_BLIND is what an
   endpoint wants - presence, origin, length and digest for a sensitive
   key, never its value.
   Guarantee: strong. As cf_explain. */
CF_API size_t cf_explain_json(const cf_config* c, const char* key, cf_report_mode mode,
                              char* buf, size_t cap);

/* Guarantee: strong. As cf_explain. */
CF_API size_t cf_inspect(const cf_config* c, char* buf, size_t cap);

/* What changed between two configurations: after a reload, the line a
   log should carry instead of two dumps side by side. One pass over two
   sorted key spaces.

   A value that is the same but now comes from somewhere else is a
   change of its own kind: the configuration means the same thing, its
   provenance does not, and the source it now comes from is the one an
   edit would have to touch. */
typedef enum cf_change {
    CF_CHANGE_ADDED,   /* a value now, none before                */
    CF_CHANGE_REMOVED, /* a value before, none now                */
    CF_CHANGE_VALUE,   /* a different value                       */
    CF_CHANGE_ORIGIN   /* the same value, from a different place  */
} cf_change;

/* Called once per changed key, in key order. `before` is NULL for an
   added key and `after` for a removed one; each is the winning
   candidate, with its value, source rank and location. Return CF_FALSE
   to stop. The values are not redacted: a caller who prints them
   decides, and cf_diff_text below does. */
typedef cf_bool (*cf_diff_fn)(void* ctx, const char* key, size_t klen, cf_change kind,
                              const cf_candidate* before, const cf_candidate* after);

/* The number of changed keys; `fn` may be NULL to only count them.
   Guarantee: nothrow. Neither configuration is touched; `fn` may stop it. */
CF_API size_t cf_diff(const cf_config* before, const cf_config* after, cf_diff_fn fn,
                      void* ctx);

/* One line per change, with where each new value came from, and the
   values of CF_SENSITIVE keys redacted as explain() redacts them:

     server.port: 8080 -> 9443 (file app.ini:2:8)
     log.level: added, "debug" (cli)
     cache.size: 64, now from file app.ini:7:14, was from default
     db.password: changed, <sensitive> (env)

   Measure-or-write, like every renderer here.
   Guarantee: strong. Neither configuration is touched; the size needed is returned and
   `buf` is the caller's. */
CF_API size_t cf_diff_text(const cf_config* before, const cf_config* after, char* buf,
                           size_t cap);

/* The same changes as JSON Lines, one object a line, for a log pipeline:

     {"key": "server.port", "change": "value", "before": 8080,
      "after": 9443, "from": {"source": "file", "at": "app.ini:2:8"}}

   "change" is added, removed, value or origin; "from" is where the
   new value is, "was_from" where the old one was when that differs. A
   CF_SENSITIVE key has "sensitive": true and no values. Measure-or-write.
   Guarantee: strong. Neither configuration is touched; the size needed is returned and
   `buf` is the caller's. */
CF_API size_t cf_diff_json(const cf_config* before, const cf_config* after, char* buf,
                           size_t cap);

/* Order-independent over the resolved configuration, identical on
   every platform and in both portability modes.
   Guarantee: nothrow. */
CF_API cf_u64 cf_digest(const cf_config* c);

/* What identifies this configuration where operators look - a log line,
   a trace, a report's "fingerprint": as cf_digest, except that a secret
   counts by the digest a value-blind report shows for it, never by its
   value, so the fingerprint can be published wherever a blind report
   could. Two configurations with the same values and secrets have the
   same one, on every platform. Not cryptographic: it tells changes
   apart, and proves nothing. FNV-1a whatever cf_builder_fingerprint
   chose; cf_fingerprint_text writes the chosen kind. (1.1)
   Guarantee: nothrow. */
CF_API cf_u64 cf_fingerprint(const cf_config* c);

/* `fp` as reports and logs write it, "fnv1a:" and sixteen hex digits,
   in `buf` as far as `cap` allows; the length it needs, 22. (1.1)
   Guarantee: nothrow. `buf` is the caller's; the length needed is returned. */
CF_API size_t cf_fingerprint_format(cf_u64 fp, char* buf, size_t cap);

/* The kind (cf_fp_kind, cf_define.h) of fingerprint that
   cf_fingerprint_text and the report's "fingerprint" give: both kinds
   cover the same entries (SHA-256 frames each field with its length,
   D-184), and a secret still enters by its digest text,
   keyed when a digest key was given (D-85). A derived configuration
   keeps the kind; cf_fingerprint stays FNV-1a. False, and the builder
   holds the failure, for any other kind.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it. */
CF_NODISCARD CF_API cf_bool cf_builder_fingerprint(cf_builder* b, cf_fp_kind kind);

/* The program's own digest function (cf_digest_fn, cf_define.h) for
   cf_fingerprint_text and the report's "fingerprint": `name`, a colon and
   two hex digits a byte, over the bytes SHA-256 would be given (D-184).
   The struct and its name are copied; `ctx` is the program's, and lives as
   long as the configuration and every one derived from it. The function
   runs once in cf_builder_create - so also at each reload and derivation -
   and nowhere else; the text is kept. A program that builds two
   configurations at once on two threads gives each its own `ctx`.
   False, and the builder holds the failure (CF_E_POLICY), for a name or a
   length out of range, a NULL function, an unknown `size`, or a builder
   told CF_FP_SHA256 as well, in either order: a fingerprint has one kind.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it. */
CF_NODISCARD CF_API cf_bool cf_builder_digest_fn(cf_builder* b, const cf_digest_fn* fn);

/* A function that reads "${name::text}" in a value: `fn` gets the text, and what it
   gives stands in the value (D-300). A file that anybody may read then has one
   secret in it, "password = ${vault::2b7e1516...}", and the key to it is the
   program's. The key of such a value must be CF_SENSITIVE unless `flags` has
   CF_DECODES_PLAIN. `name` is copied and is as one segment of a key; `user` is
   borrowed until the configuration, and each one derived from it, is freed.
   False, and the builder holds the failure (CF_E_POLICY), for a name that is no such
   segment or that is taken, no function, or another flag.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it. */
CF_API cf_bool cf_builder_decoder(cf_builder* b, const char* name, cf_decode_fn fn,
                                  void* user, unsigned flags);

/* The fingerprint of the kind the builder chose: "fnv1a:" and 16 hex
   digits (22) or "sha256:" and 64 (71), in `buf` as far as `cap`
   allows, always terminated when `cap` is not 0; the length it needs.
   With cf_builder_digest_fn its name and digits, 145 at most.
   NULL is the FNV-1a length, 22.
   Guarantee: nothrow. `buf` is the caller's; the length needed is returned. */
CF_API size_t cf_fingerprint_text(const cf_config* c, char* buf, size_t cap);

/* The provenance report: the whole key space with every candidate,
   serialised. Doctor compares two of them; the library can read one
   back with cf_builder_replay. Measure-or-write. `info` starts from
   CF_REPORT_INFO_INIT, or is NULL for a blind report that names
   nothing; one that did not start there is refused, as cf_report_write
   says, and nothing is written.

   A full report contains every value and is therefore a
   credential-bearing artifact. The blind form keeps presence, origin,
   length and a digest, which is everything an audit needs and nothing
   a leak would want.
   Guarantee: strong. The configuration is untouched; an `info` that did not start from
   CF_REPORT_INFO_INIT writes nothing; the size needed is returned and `buf` is the
   caller's. */
CF_API size_t cf_report(const cf_config* c, const cf_report_info* info, char* buf,
                        size_t cap);

/* What cf_serve_report answers with and how long it waits (D-123). Start from
   cf_serve_options_init or CF_SERVE_OPTIONS_INIT, or pass NULL for the
   defaults. */
typedef struct cf_serve_options {
    size_t                size;       /* sizeof(cf_serve_options) */
    const cf_report_info* info;       /* NULL: a report that names nothing */
    long                  timeout_ms; /* each wait; negative: no limit */
} cf_serve_options;

/* clang-format off */
#define CF_SERVE_OPTIONS_INIT {sizeof(cf_serve_options), NULL, 2000}
/* clang-format on */

/* The defaults above. A NULL pointer is accepted and left alone.
   Guarantee: nothrow. */
CF_API void cf_serve_options_init(cf_serve_options* o);

/* A running program answers one request for its report (D-123). `fd` is a
   connected stream socket (AF_UNIX or AF_INET) the program's own loop
   accepted; it is made non-blocking for the call, restored before return and
   never closed, and the library accepts, listens, binds and keeps nothing:
   no thread, no state. On Windows 10 and later the int holds the SOCKET (a
   program passes (int)s and has called WSAStartup), and the socket's mode is
   left as it is: each wait is bounded all the same, on a socket with the
   overlapped attribute (socket(), accept(), or WSASocket with
   WSA_FLAG_OVERLAPPED; not bounded on one without it); after a timeout
   there the program closes the socket, whose state Winsock calls
   indeterminate.
   One HTTP/1.0 request is
   read (the headers, at most 4096 bytes, each wait at most `timeout_ms`) and
   one answer written:
   `GET /report` is 200 with the value-blind report (always blind: an
   `opt->info` asking for CF_REPORT_FULL is refused with CF_E_POLICY), another
   target 404, another method 405, a malformed request 400, a build without
   CF_WITH_REPORT 501. Any of these is an answer and CF_TRUE. CF_FALSE with
   `err` (CF_E_SOURCE) when nothing could be answered: a timeout, the peer
   closing first, an I/O error, a descriptor that is not a socket. `opt` that
   did not start from CF_SERVE_OPTIONS_INIT: CF_FALSE, CF_E_CAPABILITY. A build
   without descriptor I/O (the none platform, wasi): CF_FALSE, CF_E_CAPABILITY.
   Guarantee: basic. The configuration is untouched; the descriptor stays open
   and the program's, and a failed call may have written part of an answer.
   Thread: safe.
   Signal: unsafe.
   Alloc: may. */
CF_NODISCARD CF_API cf_bool cf_serve_report(const cf_config* c, int fd,
                                            const cf_serve_options* opt, cf_error* err);

/* The configuration's contract as a JSON Schema, closed when it rejects
   unknown keys (CF_UNKNOWN_REJECT). See cf_schema_write.
   Guarantee: strong. The configuration is untouched; the size needed is returned and
   `buf` is the caller's. */
CF_API size_t cf_schema(const cf_config* c, const char* title, char* buf, size_t cap);

/* The --help text of a program, from its contract: for each definition
   its flags (its aliases, then --key), value, description, and one line
   of what the contract knows - required, default, range, length,
   repeatable, environment name, deprecated, sensitive. A sensitive
   key's default is not shown, and a CF_HIDDEN key not at all. A table
   with a text (cf_builder_describe) has its keys under a line of its own. `env_prefix`
   is the one given to cf_builder_env ("MYAPP_" for cf_app); NULL leaves the environment
   name out. `program` NULL is "program". Measure-or-write: the length
   of the whole text, without the NUL; NULL `buf` only measures, and a
   short one gets the prefix that fits. It does not intercept --help:
   a program declares a bool and calls this. (1.8)
   Guarantee: strong. The configuration is untouched; the size needed is returned and
   `buf` is the caller's. */
CF_API size_t cf_usage(const cf_config* c, const char* program, const char* env_prefix,
                       char* buf, size_t cap);

/* Load a full report as a source. Reproduces exactly the configuration
   a process was running, rather than a reconstruction from files that
   may have changed since. `flags` is a source's: CF_OPTIONAL, or 0.
   Guarantee: basic. the builder stays valid and holds its first failure;
   cf_builder_create reports it (nowhere to hold it for a NULL builder). */
CF_API cf_bool cf_builder_replay(cf_builder* b, const char* name, int rank,
                                 const char* path, unsigned flags);

/* How many keys the configuration knows. A key is known once anything
   supplied it, so one that has no value is counted too: every candidate
   for it was refused, or it is an element beyond the end of its array.
   cf_has says which keys have one.
   Guarantee: nothrow. */
CF_API size_t                 cf_count(const cf_config* c);
CF_API const cf_apply_report* cf_apply_stats(const cf_config* c);
CF_API const cf_keyspace*     cf_keys(const cf_config* c);
CF_API const cf_source_view*  cf_sources(const cf_config* c);
CF_API const cf_defset*       cf_defs(const cf_config* c);

/* ------------------------------------------------------------------ *
 * Ownership and threads
 *
 * The contract, decision D-14:
 *
 *   Reads are safe concurrently. Building and releasing are the
 *   caller's to synchronise.
 *
 * Concurrent reads are the entire point of an immutable snapshot;
 * locking the read path would contradict the performance model and buy
 * nothing, because there is nothing to protect. An unstated threading
 * contract is assumed to be full internal locking by users and nothing
 * at all by implementers, which is why this is written down rather than
 * left to be inferred.
 *
 * A snapshot is reference counted, so a reader can keep using one while
 * another is built. The count is atomic; everything it protects is
 * immutable.
 * ------------------------------------------------------------------ */

/* ------------------------------------------------------------------ *
 * Changing a value
 *
 * A snapshot is immutable, so setting one means deriving another. The
 * original stays valid and unchanged, which is the point: a reader
 * holding it keeps seeing a configuration that does not move underneath
 * it, and a thread reading while another sets needs no lock because
 * nothing is being written.
 *
 * The derived configuration is independent - it copies what it needs -
 * so neither has to outlive the other. That costs a pass over the key
 * space, which is microseconds for a configuration and buys the caller
 * one less lifetime to reason about.
 *
 * Provenance survives. The new value arrives from a source of its own,
 * above the command line because the user just did it deliberately, and
 * the value it displaced is still in the chain. explain() afterwards
 * says "set at run time, and before that it came from the file", which
 * is the question people actually ask after changing a setting.
 * ------------------------------------------------------------------ */

/* Guarantee: strong. The derived configuration is made apart; on failure `base` is as
 * it was and nothing is left behind. */
CF_NODISCARD CF_API cf_config* cf_derive(const cf_config* base, const char* source_name,
                                         const cf_pair* pairs, size_t count,
                                         cf_error* err);

/* The same, inside an arena the caller owns. A configuration built with
   cf_build_in has no allocator to borrow, so it must use this one.
   Guarantee: strong. As cf_derive; the caller's arena is used only for what the derived
   configuration holds. */
CF_NODISCARD CF_API cf_config* cf_derive_in(const cf_config* base, cf_arena* arena,
                                            const char*    source_name,
                                            const cf_pair* pairs, size_t count,
                                            cf_error* err);

/* ------------------------------------------------------------------ *
 * Keeping a change
 *
 * Deriving changes a snapshot; nothing outlives the process. To keep a
 * change, write it to a source - which asks three questions first, and
 * any "no" refuses every item before one is written:
 *
 *   capability     can that source be written at all? Only a store can
 *                  (Design.md, section 39).
 *   permission     did the program grant it (cf_builder_writable)?
 *   authorization  would the contract accept each value from that
 *                  source? The read side's own rules decide - type,
 *                  range, allowed spellings, unknown keys, and a key's
 *                  policy (D-33): a key that may only be set from the
 *                  environment is not written to a store, because
 *                  writing past an operator's lock would lift it. A
 *                  command (CF_TRANSIENT) is never written.
 *
 * `meta` - who, when, why - goes with each value, and is what explain()
 * shows as where it was set once the store is read again. The
 * configuration does not change: it is a snapshot. Rebuild, or derive,
 * to see the write.
 *
 * Declared APPEND lists use final indices here. Setting an existing
 * element owned by the target translates to its source-local index;
 * a target without a list count may set or remove final-index patches.
 * Changing a count, deleting a contributing element, or addressing
 * another contributor's element is CF_E_CAPABILITY before any write.
 * Such structural edits need a complete source-local list update, not
 * an ambiguous change to the aggregate count. REPLACE lists keep their
 * ordinary index keys. The source's write callback sees local keys.
 * ------------------------------------------------------------------ */

/* Guarantee: strong. The configuration (the read snapshot) never changes; every item is
 * checked before one is written, and a store writes them in one transaction that is
 * rolled back on failure. */
CF_NODISCARD CF_API cf_bool cf_write(const cf_config* c, const char* target,
                                     const cf_write_item* items, size_t count,
                                     const char* meta, cf_error* err);

/* ------------------------------------------------------------------ *
 * Change notification
 *
 * Pollable, never a callback: a library that owns a thread and calls
 * you back has made a threading decision that belongs to you.
 *
 *     if (cf_changed(cfg)) {
 *         cf_config* next = rebuild();
 *         cf_config_free(cfg);
 *         cfg = next;
 *     }
 *
 * The old snapshot stays valid while anything holds it, so reloading
 * changes no contract: cf_get_text's pointer is valid until *that*
 * configuration is released, watched or not.
 *
 * What is compared is modification time and size. That is cheap,
 * portable and pollable, and it misses a file rewritten inside one
 * clock tick at the same length. Treat a true as worth acting on, not
 * as a guarantee; the exact answer is to rebuild and compare digests,
 * which costs the re-read you were about to do anyway.
 * ------------------------------------------------------------------ */

/* Guarantee: strong. A query; it changes nothing. */
CF_NODISCARD CF_API cf_bool cf_changed(const cf_config* c);

/* Guarantee: nothrow. */
CF_API size_t cf_watch_count(const cf_config* c);

/* Guarantee: nothrow. NULL for an index past the end. */
CF_API const char* cf_watch_path(const cf_config* c, size_t i);

/* ------------------------------------------------------------------ *
 * A handle an event loop can wait on
 *
 * For a program that already has a loop and would rather wait than
 * poll. Still not a callback and still no thread: the library hands
 * over something to wait on, and the waiting is the caller's.
 *
 *     cf_watcher* w = cf_watcher_open(cfg, NULL, &err);
 *
 *     add cf_watcher_fd(w) (POSIX) or cf_watcher_handle(w) (Windows)
 *     to the loop, and when it is ready:
 *
 *     cf_watcher_drain(w);
 *     if (cf_changed(cfg)) {
 *         rebuild and swap, then close w and open one on the new
 *         configuration, whose files may not be the same ones
 *     }
 *
 * With no loop at all, cf_watcher_wait(w, timeout_ms) waits and drains
 * in one call, on whichever thread the caller gives it.
 *
 * A wake-up means "ask now", never "it changed". What is watched is
 * each file's directory - editors save by renaming a new file over the
 * old one - so a neighbour can wake it, and cf_changed is the answer.
 * Drain before asking: the other order can consume a wake-up for a
 * change that arrived after the question.
 *
 * The watcher copies what it needs, so the configuration it was opened
 * on may be released first. It is the caller's to use from one thread
 * at a time; the configuration's own threading contract is unchanged.
 *
 * Linux (inotify), macOS and the BSDs (kqueue), and Windows. Elsewhere
 * cf_watcher_open fails with CF_E_CAPABILITY and says so, and
 * cf_changed works as before.
 * ------------------------------------------------------------------ */

typedef struct cf_platform_wake cf_watcher;

/* `a` NULL means the default allocator. Fails when the configuration
   read no file, since there would be nothing to wake it.
   Guarantee: strong. Nothing exists to change; NULL, with `err` set, when no watcher
   can be made. */
CF_NODISCARD CF_API cf_watcher* cf_watcher_open(const cf_config*    c,
                                                const cf_allocator* a, cf_error* err);

/* -1 where it is not a descriptor.
   Guarantee: nothrow. */
CF_API int cf_watcher_fd(const cf_watcher* w);
/* NULL where it is not a HANDLE.
   Guarantee: nothrow. */
CF_API void* cf_watcher_handle(const cf_watcher* w);
/* Guarantee: strong. A failed drain leaves the watcher valid, to be asked again. */
CF_NODISCARD CF_API cf_bool cf_watcher_drain(cf_watcher* w);

/* 1 woken (and drained), 0 timed out, -1 failed. Negative: no limit.
   Guarantee: basic. A failure (-1) leaves the watcher valid, but wake-ups may have been
   consumed. */
CF_API int cf_watcher_wait(cf_watcher* w, long timeout_ms);

/* Guarantee: nothrow. A NULL watcher is accepted. */
CF_API void cf_watcher_close(cf_watcher* w);

/* Guarantee: nothrow. */
CF_API void cf_config_ref(cf_config* c);

/* Guarantee: nothrow. A NULL configuration is accepted. */
CF_API void cf_config_free(cf_config* c);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_H */
