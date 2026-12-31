/*
 * cf_source.h - sources.
 *
 * A source produces candidates. It does not resolve anything and it
 * does not know what other sources exist; precedence is a rank it is
 * given, and the key space does the rest. That is what lets a source
 * be tested in isolation, and it is why the resolver has no per-source
 * special cases in it.
 */

#ifndef CONFIGFORGE_CF_SOURCE_H
#define CONFIGFORGE_CF_SOURCE_H

#include "configforge/cf_encoding.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_serialize.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Conventional ranks. Lower wins. Callers may use any integers; these
   are the ones cf_app installs. */
enum {
    /* Above the command line, for a value set at run time: the user
       just did it, deliberately, now. */
    CF_RANK_OVERRIDE  = -10,
    CF_RANK_CLI       = 0,
    CF_RANK_ENV       = 10,
    CF_RANK_USER_FILE = 20,
    CF_RANK_SYS_FILE  = 30,
    CF_RANK_DEFAULT   = 40,

    /* The ranks cf_builder_app_files gives what it adds beside the two
       above, so that no two of its sources share one (explain() and the
       report name a source by its rank): a profile file (D-120) is just
       above the file it belongs to, a system drop-in directory just
       below its file. */
    CF_RANK_USER_PROFILE = 19,
    CF_RANK_SYS_DROPIN   = 28,
    CF_RANK_SYS_PROFILE  = 29
};

typedef struct cf_source cf_source;

/* What a write does to one key: set it to `value`, or delete it from
   the source so that the next source down supplies it. Any other value
   of `op` is refused, so an item left uninitialised fails loudly rather
   than deleting. cf_edit (cf_edit.h) builds these; most programs never
   do. */
enum { CF_WRITE_SET = 0, CF_WRITE_DELETE = 1 };

/* One change to write. An element of an array, so its layout is fixed
   for 1.x (D-51). */
typedef struct cf_write_item {
    const char* key;
    cf_value    value; /* for CF_WRITE_SET */
    unsigned    op;    /* CF_WRITE_SET or CF_WRITE_DELETE */
} cf_write_item;

/* Implemented by a source; `size` is sizeof(cf_source_vtable) where the
   table was compiled, so a later 1.x adds a member and calls it only for
   a table that has it (D-51). */
typedef struct cf_source_vtable {
    size_t      size;
    const char* kind;
    cf_bool (*load)(const cf_source* s, cf_keyspace* ks);
    void (*destroy)(cf_source* s);

    /* The file this source reads, and NULL for a source that reads
       none - written out at every construction site rather than left to
       C89's implicit zero, because -Wmissing-field-initializers is on
       and that is the point of having it: a new member is a decision at
       each site, not a default that nobody looked at. */
    const char* (*path)(const cf_source* s);

    /* Whether this source can be written at all - its capability - and
       how: every item or none, `meta` saying who, when and why. NULL
       for a source that cannot, which is every source but a store: a
       hand-written document has comments and a layout a writer would
       lose, and the environment and the command line belong to
       whoever started the process. Capability is not permission;
       cf_builder_writable is the program's grant, and cf_write asks
       both, and the contract, before this is called. */
    cf_bool (*write)(const cf_source* s, const cf_write_item* items, size_t count,
                     const char* meta, cf_error* err);

    /* (2.1) Files this source read besides its path, as of its last load -
       the ones an include or import named: the number, and in `*list` where
       they are, valid until the configuration is freed. Read only for a
       table that reaches it (D-51); NULL for a source with none, which is
       every source but a file's. cf_changed and the watchers watch them. */
    size_t (*extra_paths)(const cf_source* s, const char* const** list);
} cf_source_vtable;

/* The size 1.0's table ended at: what a program's own source may be
   smaller than, and still be added (D-51). */
#define CF_SOURCE_VTABLE_SIZE_1_0 offsetof(cf_source_vtable, extra_paths)

typedef struct cf_pair {
    const char* key;
    const char* value;
} cf_pair;

/* State for the simple sources lives inside the source object. The
   alternative, a static pool inside each source file, would be global
   mutable state: not reentrant, not thread-safe, and a direct breach
   of the architectural principle that forbids it. Sources that need
   heap state later use the `ext` pointer instead. */
struct cf_source {
    const cf_source_vtable* vt;
    const char*             name; /* instance name, shown in explain() */
    int                     rank;
    void*                   ext; /* owned mutable state, or NULL    */
    const void*             ref; /* borrowed read-only reference    */
    union {
        struct {
            const cf_pair* pairs;
            size_t         count;
        } mem;
        struct {
            const char*  prefix;
            char* const* env;
        } env;
        struct {
            int          argc;
            char* const* argv;
        } cli;
    } u;
};

/* Guarantee: basic. The key space stays valid and may hold some of the source's keys;
   the caller drops it. The reason is the source's own (cf_source_file_error and its
   kin) or the key space's refusal. A NULL or unfilled source, or a NULL key space,
   fails and adds nothing. */
CF_NODISCARD CF_API cf_bool cf_source_load(const cf_source* s, cf_keyspace* ks);

/* Guarantee: nothrow. A NULL or unfilled source is accepted; no source owns memory,
   its state is the caller's. */
CF_API void cf_source_destroy(cf_source* s);

/* ------------------------------------------------------------------ *
 * A view over the sources
 *
 * Defined here rather than with the diagnostics that consume it: it is
 * a view over sources, and having it in cf_explain.h meant the core
 * could not name a source without including the top layer. The apply
 * pass needs exactly that to resolve a per-parameter policy, which is
 * what made the misplacement visible.
 * ------------------------------------------------------------------ */

typedef struct cf_source_view {
    const cf_source* const* items;
    size_t                  count;
} cf_source_view;

/* ------------------------------------------------------------------ *
 * Memory source
 *
 * Explicit pairs. Also serves as the defaults source: a default is a
 * value from the lowest-precedence source, not a separate mechanism.
 * ------------------------------------------------------------------ */

/* Guarantee: strong. A NULL `s` or `pairs` fails with `s` as it was; the pairs are
   borrowed. */
CF_NODISCARD CF_API cf_bool cf_source_memory(cf_source* s, const char* name, int rank,
                                             const cf_pair* pairs, size_t count);

/* ------------------------------------------------------------------ *
 * Environment source
 *
 * The environment is passed in rather than taken from a global,
 * because C89 has no portable environ and because a source that can be
 * handed a fake environment can be tested properly.
 *
 * Key derivation, with no definitions present:
 *
 *     MYAPP_SERVER__PORT   ->  server.port
 *     MYAPP_TLS_MIN_VERSION ->  tls_min_version
 *
 * A double underscore is the separator; a single underscore is a
 * literal underscore in the key. The obvious alternative, mapping a
 * single underscore to a dot, cannot be reversed: MYAPP_A_B_C could be
 * a.b.c, a.b_c, a_b.c or a_b_c, and picking one silently is exactly
 * the kind of guess this library exists to avoid. .NET reached the
 * same conclusion and uses the same escape.
 *
 * Variables that do not carry the prefix, or that derive an invalid
 * key, are skipped rather than guessed at.
 * ------------------------------------------------------------------ */

/* Guarantee: strong. A NULL `s` fails with `s` as it was; the prefix and the
   environment are borrowed. */
CF_NODISCARD CF_API cf_bool cf_source_env(cf_source* s, const char* name, int rank,
                                          const char* prefix, char* const* environment);

/* The platform environment, or NULL where none is reachable.
   Guarantee: nothrow. NULL where no environment is reachable. */
CF_API char* const* cf_environ(void); /* cf_platform_environ, kept for callers */

/* Exposed for testing: derive a canonical key from a variable name.
   Returns the length written, or 0 when the name does not belong to
   this prefix or does not derive a valid key.
   Guarantee: nothrow. 0 for a name that does not belong to the prefix, derives no
   valid key or does not fit `cap`; `out` is the caller's. */
CF_API size_t cf_env_key(const char* prefix, const char* var, size_t varlen, char* out,
                         size_t cap);

/* ------------------------------------------------------------------ *
 * Command line source
 *
 * Accepted forms:
 *
 *     --server.port=8080       value
 *     --tls.enabled            bool true
 *     --                       stop parsing
 *
 * The separate form "--key value" is deliberately absent at Tier 0: it
 * cannot be parsed correctly without knowing which options take
 * values, and a parser that guesses eats positional arguments. It
 * becomes available at Tier 1, where definitions say.
 *
 * Keys are written with dots, not dashes. A command line can carry a
 * dot, so there is no reason to introduce an ambiguous escape the way
 * the environment needs one.
 *
 * Arguments that are not options are ignored: they are the program's
 * positional arguments, not configuration. A contract may name some as
 * keys (cf_builder_argument, 2.9), and then one too many is refused.
 * ------------------------------------------------------------------ */

/* Guarantee: strong. A NULL `s` fails with `s` as it was; argv is borrowed. */
CF_NODISCARD CF_API cf_bool cf_source_cli(cf_source* s, const char* name, int rank,
                                          int argc, char* const* argv);

/* ------------------------------------------------------------------ *
 * File source
 *
 * Reads bytes, picks the codec - the format named, else the extension's,
 * else the content's (D-73) - and hands the events to the flattener. It
 * parses nothing itself.
 *
 * A format that is not compiled in fails loudly and names the option
 * to turn on. Silently skipping the file would be the one thing a
 * library about provenance must never do.
 * ------------------------------------------------------------------ */

/* Source flags take bits 16 and up; definition flags (cf_define.h)
   take 0 to 15. Both reach functions as a plain `unsigned flags`, and
   when they shared bit 0, CF_REQUIRED handed to cf_builder_file meant
   "optional" without a word (D-51). A bit a function does not know is
   refused by name, so a flag from a later 1.x is never silently
   ignored by an earlier library. */
enum {
    /* A source that may be absent - a file, a directory, a .env, a
       Registry key, a store, a replayed report - is not an error when it
       is. It is also not silence: it shows up in explain() as a source
       that supplied nothing. */
    CF_OPTIONAL = 0x00010000u,

    /* The first spelling, from when every such source was a file: the
       same flag, kept so that nothing written against it changes. */
    CF_FILE_OPTIONAL = CF_OPTIONAL,

    /* A drop-in directory held to D-83: nobody but its owner and root
       may be able to change what it hands over. A secrets or
       credentials directory is held to it without asking. */
    CF_TRUSTED_DIR = 0x00020000u,

    /* A secrets or credentials directory that others may write to,
       read all the same: the program says who may write to it is
       known and accepted (D-83). */
    CF_ANY_WRITER = 0x00040000u,

    /* A file read a window at a time and not whole (D-174): for a large one,
       whose bytes then never lie in memory together. Nothing is refused for
       it: where the file must be seen whole - a format with no stream, one
       the content decides, compressed bytes, another encoding than UTF-8,
       includes, an overrides file, a target that cannot say a file's size
       (CF_PLATFORM=none) - it is read whole as without it. A file
       written to meanwhile is refused, not read again. The length is not
       known before the end, so what the document may make (64 times its size
       and 1 MiB) is held to the bytes read so far. */
    CF_STREAM = 0x00080000u,

    /* A file, a document or a drop-in directory whose member names are made
       into keys (D-271), for a file of another program: `Label` is label and
       `creation date` creation_date. By one rule: a letter A to Z is a small
       one, and what a key cannot have is `_`, one for as many as there are
       together. Two names of a table that are one key then are refused, with
       the place of each. Not for an overrides file, whose names are written
       back as they are. */
    CF_FOLD_NAMES = 0x00100000u,

    /* Every flag a directory source knows. */
    CF_DIR_SOURCE_FLAGS = CF_OPTIONAL | CF_TRUSTED_DIR | CF_ANY_WRITER,

    /* Every flag a source that is not a directory knows. */
    CF_SOURCE_FLAGS = CF_OPTIONAL,

    /* An environment document or a .env file: those, and the encoding of
       its bytes, one CF_ENCODING_* value (cf_encoding.h, D-108). The other
       sources read no file of their own, and refuse an encoding as they
       refuse any flag they do not know. */
    CF_TEXT_SOURCE_FLAGS = CF_OPTIONAL | CF_ENCODING_MASK
};

/* Compressed bytes (D-200): one value beside the others in a source's
   flags. By default the last extension of a file's name says (app.toml.gz:
   gzip, and the format is toml's), else its first bytes; the program's own
   methods (cf_builder_unpacker) come before gzip, zstd, xz and lz4. Everything here
   needs CF_WITH_COMPRESS, and nothing is unpacked without it. */
#define CF_COMPRESSED_SHIFT 28
#define CF_COMPRESSED_MASK (3u << CF_COMPRESSED_SHIFT)
#define CF_COMPRESSED_AUTO 0u          /* the name, then the bytes */
#define CF_COMPRESSED_NONE 0x10000000u /* compressed bytes are refused */
#define CF_COMPRESSED_GZIP 0x20000000u /* the bytes are gzip, or refused */
#define CF_COMPRESSED_ZSTD 0x30000000u /* the bytes are zstd, or refused */

/* Every flag a file or a document knows. */
#define CF_FILE_SOURCE_FLAGS                                                           \
    ((unsigned)CF_TEXT_SOURCE_FLAGS | (unsigned)CF_STREAM | (unsigned)CF_FOLD_NAMES |  \
     CF_COMPRESSED_MASK)

/* A drop-in directory: its own flags, the encoding of every file in it that
   has one to name, and the compression of every file. A secrets or
   credentials directory keeps CF_DIR_SOURCE_FLAGS: its bytes are opaque
   (D-108). */
#define CF_DROPIN_SOURCE_FLAGS                                                         \
    ((unsigned)CF_DIR_SOURCE_FLAGS | (unsigned)CF_FOLD_NAMES | CF_ENCODING_MASK |      \
     CF_COMPRESSED_MASK)

/* Internal, as cfi_defset_nearest_secret is: the bytes of a file, a
   document or a .env file as UTF-8 (D-108). `in` is what was read and
   `out` what is to be parsed: `in` itself when nothing is recoded, else
   a copy from `arena`, which the caller frees with the bytes. The rules,
   in this order: a codec that declares its own encoding or has none
   (CF_CODEC_SELF_ENCODED, CF_CODEC_BINARY) is left alone, and an encoding
   in `flags` is then refused; an encoding in `flags` recodes; a UTF-32
   byte-order mark is refused; a UTF-16 mark recodes, the mark dropped;
   anything else is UTF-8 and left as it is. `*used` is the CF_ENCODING_*
   value read: CF_ENCODING_UTF8 when nothing was recoded. False with `err`
   set (CF_E_SOURCE, naming in->name) for a byte with no character. */
cf_bool cfi_source_recode(unsigned flags, const cf_codec* codec, const cf_blob* in,
                          cf_blob* out, unsigned* used, cf_arena* arena, cf_error* err);

/* Internal: cfi_source_recode, then the format when `*codec` is NULL, the
   content deciding (cf_source_by_content; `*by_content` says it did),
   over the recoded bytes: XML, which declares its own encoding, is read
   from `raw` as it is when a mark made `text` a recoding. What a file and
   a directory's file both do between reading their bytes and parsing. */
cf_bool cfi_source_text(unsigned flags, const cf_codec* const* own, size_t nown,
                        const cf_codec** codec, const cf_blob* raw, cf_blob* text,
                        unsigned* used, cf_bool* by_content, cf_arena* arena,
                        cf_error* err);

struct cf_stamp;
struct cf_include_loader;
struct cf_flatten;
struct cf_unpacker; /* IWYU pragma: export */

/* Internal (Y-42, D-228): what a file or directory source keeps of
   cf_file_source_options, what one read of a document needs of its
   source, and what the read leaves for watching. `extensions` with
   neither CF_EXT_INCLUDE nor CF_EXT_IMPORT set reads no member as
   anything but a member. */
typedef struct cfi_include_opts {
    unsigned                         extensions; /* CF_EXT_* */
    size_t                           max_depth;
    size_t                           expr_max_ops; /* with CF_EXT_EXPR; 0: unlimited */
    const char*                      root;
    const struct cf_include_loader*  loader;
    unsigned                         flags; /* the source's: the encoding bits */
    const cf_codec* const*           own;   /* the program's codecs */
    size_t                           nown;
    cf_bool                          in_memory; /* a document with no directory */
    const char* const*               files;     /* out: the files the last read took */
    size_t                           nfiles;
    const struct cf_unpacker* const* unpackers; /* the program's own (D-200) */
    size_t                           nunpackers;
    cf_arena*                        folding; /* CF_FOLD_NAMES: where the names are kept
                                                 while they are read; NULL: off */
    const char* part;  /* the table of the document that is read; NULL: all of it */
    const char* under; /* the key that every key is under; NULL: none (D-293) */
    const char*
        profiles;       /* the table that has the profiles', passed over; NULL: none */
    const char* active; /* the active one's, read over the rest; NULL: none (D-301) */
    cf_bool     again;  /* this is that second reading of the document */
} cfi_include_opts;

typedef struct cfi_include cfi_include;

/* Internal: the state of one read with extensions on, from `ar`, hooked
   into `f` (which it sets); NULL when `ar` is full. `path` names the
   document being read. cfi_include_done after the read: on success the
   files it took go to `io`, on failure the include's own refusal, when it
   made one, to `err`. */
cfi_include* cfi_include_open(cf_arena* ar, struct cf_flatten* f, const char* path,
                              cfi_include_opts* io);
void         cfi_include_done(cfi_include* inc, cf_bool ok, cf_error* err);

/* Internal: what could not be opened is excused: CF_OPTIONAL is among `flags` and
   nothing is at `path`. `err` is cleared then. It is no error, and no silence either:
   explain() shows a source that supplied nothing. What is there and cannot be
   read is never excused. */
cf_bool cfi_source_excused(unsigned flags, const char* path, cf_error* err);

/* A built-in path source skipped an optional input. The public load call
   maps this outcome to CF_TRUE. The builder keeps the outcome for D-332. */
#define CFI_SOURCE_ABSENT 2
cf_bool cfi_source_load_outcome(const cf_source* s, cf_keyspace* ks);

/* Internal: cf_source_read_blob with the extensions of `io` (NULL: none). The
   key space's arena holds what the include's own state needs and the list
   of files it leaves in `io`. */
cf_bool cfi_source_read(const cf_source* s, cf_keyspace* ks, const cf_codec* codec,
                        const cf_blob* blob, const char* path, cfi_include_opts* io,
                        cf_error* err);

/* Internal: whether the last two extensions of `path` are `.cfx.` and a
   format's: app.cfx.toml. */
cf_bool cfi_path_is_cfx(const char* path);

/* Internal: the same of a path that may end in a compression's extension
   (app.cfx.toml.gz): one of the `n` methods of `list` or a built-in one,
   unless `flags` say CF_COMPRESSED_NONE. `ar` is for a copy. */
cf_bool cfi_path_is_cfx_in(const char* path, unsigned flags,
                           const struct cf_unpacker* const* list, size_t n,
                           cf_arena* ar);

/* Internal: the part of its file that a source reads, and the key that all of it is
   under (D-293); NULL for none, both borrowed. */
void cfi_source_file_part(const cf_source* s, const char* part, const char* under);

/* Internal: the directory above the one whose entry and everything from there down to
   the file nobody else may write, looked at when the file is read; borrowed. */
void cfi_source_file_trusted(const cf_source* s, const char* above);

/* Internal: the path of a file source from here on, borrowed; NULL: it reads nothing,
   as one that is optional and not there (D-302). */
void cfi_source_file_path(const cf_source* s, const char* path);

/* Internal: the table of profiles that a file, a document or each file of a directory
   has, and the active one's in it, as a part (D-301); NULL for none, both borrowed. */
void cfi_source_file_profiles(const cf_source* s, const char* profiles,
                              const char* active);
void cfi_source_dir_profiles(const cf_source* s, const char* profiles,
                             const char* active);

/* Internal: the stamp of the file as its last load read it; CF_FALSE where there is
   none, as for a file that was not there, and for every other source. */
CF_NODISCARD cf_bool cfi_source_file_stamp(const cf_source* s, struct cf_stamp* out);

/* Internal: turns include and import on for a file or document source made
   with cf_source_file or cf_source_document: the CF_EXT_* bits, the depth
   (0: unlimited), the root, the loader; all borrowed. */
void cfi_source_file_include(const cf_source* s, unsigned extensions, size_t max_depth,
                             const char* root, const struct cf_include_loader* loader,
                             size_t expr_max_ops);

/* Internal (Y-41-m): the evaluator of "${= ...}" a source with CF_EXT_EXPR hands
   to the key space (a cf_expr_fn; the core knows no bridge). */
cf_bool cfi_expr_eval(cf_arena* ar, const char* expr, size_t n, size_t max_ops,
                      const char** out, size_t* outn, char* why, size_t whycap,
                      size_t* col);

#if CF_INTERNAL_API
/* The places cf_builder_app_files reads (D-124): a function of a platform and
   an environment only, so that the paths of all three are tested on every
   host. `dir` is a drop-in directory, else a file. */
typedef enum cf_app_platform {
    CF_APP_POSIX   = 0,
    CF_APP_WINDOWS = 1,
    CF_APP_MACOS   = 2
} cf_app_platform;
typedef struct cf_app_place {
    const char* path;
    int         rank;
    cf_bool     dir;
} cf_app_place;
#define CF_APP_PLACES_MAX 16

/* Writes at most `cap` (>= CF_APP_PLACES_MAX) places into `out`, in the order
   they are added, their strings in `ar`; returns how many, or (size_t)-1 for
   no room, a smaller `cap` or a path past CF_PATH_MAX. `profile` (NULL for
   none) adds the profile files. Reads nothing but `environment`.
   Guarantee: basic. A refusal leaves `out` unspecified. */
CF_API size_t cfi_app_places(cf_arena* ar, cf_app_platform platform,
                             char* const* environment, const char* name,
                             const char* format, const char* profile, cf_app_place* out,
                             size_t cap);

struct cf_builder;
/* cf_builder_app_files on a named platform and environment.
   Guarantee: basic. As cf_builder_app_files. */
CF_NODISCARD CF_API cf_bool cfi_builder_app_files(struct cf_builder* b,
                                                  const char* name, const char* format,
                                                  cf_app_platform platform,
                                                  char* const*    environment);

/* The first bytes of the absolute `path` that are the directory above its first
   `n`: 0 when none is above, or the path is not absolute. Text alone.
   Guarantee: nothrow. A read. */
CF_API size_t cfi_path_up(cf_app_platform platform, const char* path, size_t n);

/* cf_builder_search_up's search: the path of the file, or of the first of `files`
   in the project's root when none is there, in `buf`, of CF_PATH_MAX bytes. With
   CF_TRUSTED_DIR `above` is what cfi_source_file_trusted is told, else NULL.
   Guarantee: basic. A refusal says why in `err` and leaves `buf` unspecified. */
CF_NODISCARD CF_API cf_bool cfi_search_up(cf_arena* ar, const char* from,
                                          const char* const* files,
                                          const char* const* roots, unsigned flags,
                                          char* buf, const char** above, cf_error* err);

/* Internal: `val` as a profile's name in `out`, cut where it does not fit: 1, 0 for an
   empty one, -1 for one that is none. */
int cfi_profile_name(const char* val, char* out, size_t cap);

/* The profile a program was started with (D-120): `--profile=NAME` or
   `--profile NAME` in argv[1..] up to a `--` (the last wins, an empty NAME is
   "no profile" and ends the search), else `<prefix>PROFILE` of `environment`.
   A name is 1 to 32 bytes of letters, digits, `_` and `-`. Returns 1 with the
   name in `out`, 0 for none, -1 for a text that is no name (cut to fit in
   `out`). `cap` is the room of `out`; 0 finds nothing.
   Guarantee: basic. Reads only its arguments; `out` is written only when `cap`
   is above 0. */
CF_API int cfi_app_profile(int argc, char* const* argv, char* const* environment,
                           const char* prefix, char* out, size_t cap);

/* cf_blob_file, but the file is stamped before and after the read and read
   again when the stamp moved (mtime, size or presence), up to `attempts`
   reads in all (0 reads as 3, the default); CF_E_SOURCE "'%s' changed while
   it was read" when all of them saw it move. `between(user)`, when not NULL,
   is called after each stamp and before the read: for the test, which
   changes the file there. A file that cannot be opened fails as
   cf_blob_file's does, with no retry (an absent file is not a file being
   written). */
CF_NODISCARD CF_API cf_bool cf_file_read_stable(cf_blob* b, cf_arena* ar,
                                                const char* path, unsigned attempts,
                                                void (*between)(void* user), void* user,
                                                cf_error* err);
#endif

/* Guarantee: nothrow. A constant. */
CF_API size_t cf_source_file_state_size(void);

/* Guarantee: strong. A NULL `s`, `path` or `state`, a `state` smaller than the state
   size, or an encoding the build does not know fails with `s` and `state` as they
   were. */
CF_NODISCARD CF_API cf_bool cf_source_file(cf_source* s, const char* name, int rank,
                                           const char* path, const char* format,
                                           unsigned flags, void* state,
                                           size_t state_size);

#if CF_INTERNAL_API
/* The file source `s` (cf_source_file) made an overrides file (F-2a,
   D-128): read as before, and written by cf_write, which reads the file
   again, applies the items and writes the whole document back in its own
   format. False for a source that is not a plain file source. */
CF_NODISCARD CF_API cf_bool cf_source_file_overrides(cf_source* s);

/* cf_write's write of an overrides file, with `between(user)` called after
   each attempt's document is complete and before the replace (the test's,
   which changes the file there); inherit key/text limits from `policy` when given.
   As many attempts as its options say while the
   file changes under it. NULL `between`: what cf_write does. */
CF_NODISCARD CF_API cf_bool cfi_overrides_write(const cf_source*     s,
                                                const cf_keyspace*   policy,
                                                const cf_write_item* items,
                                                size_t count, const char*          meta,
                                                void (*between)(void* user), void* user,
                                                cf_error* err);

/* Whether `s` is an overrides file, and the format it was given (NULL: its
   name's) - not a derived configuration's stand-in for one. */
CF_NODISCARD CF_API cf_bool cfi_source_overrides_format(const cf_source* s,
                                                        const char**     format);

/* How a source is written (Y-4, D-188): what the program asked for, `wait_ms`
   resolved by cf_builder_create. */
typedef struct cfi_write_how {
    const struct cf_locker* lock;     /* borrowed; NULL: none */
    unsigned long           wait_ms;  /* for the lock, or the store's own */
    unsigned                attempts; /* 0: 3 */
} cfi_write_how;

/* The one of an overrides file, or of a store, or of a derived
   configuration's stand-in for either; NULL for any other source. */
CF_NODISCARD CF_API cfi_write_how* cfi_file_write_how(const cf_source* s);
CF_NODISCARD CF_API cfi_write_how* cfi_store_write_how(const cf_source* s);

/* How many times in all the file source `s` is read while it changes. */
CF_API void cfi_source_file_attempts(const cf_source* s, unsigned attempts);

/* Private state for a derived source that is written: an overrides file's or
   a store's. Its ref still names the file; the list definitions belong to the
   derived configuration. */
typedef struct cfi_overrides_ghost {
    const char*             format;
    const struct cf_defset* defs;
    cfi_write_how           how;
} cfi_overrides_ghost;

/* What cf_write tells an overrides file alone: a text that is written as it is, with no
   "${" of it made a literal, and the length of an array, defined or not. */
enum { CFI_WRITE_RAW = 2, CFI_WRITE_LENGTH = 3 };

/* Whether `s`, or a stand-in for it, writes as an overrides file does. */
CF_NODISCARD CF_API cf_bool cfi_source_is_overrides_write(const cf_source* s);
#endif /* CF_INTERNAL_API */

struct cf_codec;

/* The same, with the codec handed over rather than looked up: a format
   this library does not have, written against cf_doc_sink - over
   libyaml's events, a push parser's callbacks, anything that streams. The codec
   is borrowed and must outlive the configuration.

   Explicit rather than registered. A registry code could add to at run
   time would be global mutable state, which this library has none of,
   and two parts of one program registering different codecs under one
   name would be a conflict nobody could see.
   Guarantee: strong. As cf_source_file; a codec that cannot read fails the same way. */
CF_NODISCARD CF_API cf_bool cf_source_file_codec(cf_source* s, const char* name,
                                                 int rank, const char* path,
                                                 const struct cf_codec* codec,
                                                 unsigned flags, void* state,
                                                 size_t state_size);

/* The reason a file source failed, or NULL when it did not. Sources
   return a plain boolean because most cannot fail in interesting ways;
   a file can fail in a dozen, and the caller needs the detail.
   Guarantee: nothrow. NULL for a NULL source, for a source of another kind and for
   one whose last load did not fail. */
CF_API const cf_error* cf_source_file_error(const cf_source* s);

/* A program's own codecs for a file or a document, looked at before the
   built-in ones, for the extension and for the content (D-73). The list
   is borrowed and must outlive the source.
   Guarantee: nothrow. A NULL source, or one of another kind, is ignored. */
CF_API void cf_source_file_codecs(cf_source* s, const struct cf_codec* const* codecs,
                                  size_t n);

/* A document the program holds in memory, as a source: the same reading
   as a file's, from `bytes` (n of them) instead of a path. `name` is what
   locations and explain() show; `format` is named, or NULL for the name's
   extension and then the content (D-73). The bytes are borrowed here and
   must outlive the source; cf_builder_document copies them.
   Guarantee: strong. As cf_source_file; a NULL `name`, or NULL `bytes` with `n` above
   0, fails the same way. */
CF_NODISCARD CF_API cf_bool cf_source_document(cf_source* s, const char* name, int rank,
                                               const char* bytes, size_t n,
                                               const char* format, unsigned flags,
                                               void* state, size_t state_size);

/* A whole document in one environment variable, as a source (D-73),
   opt-in per variable: its value is read as a document, `format` named,
   or NULL for the content to decide, as for cf_source_document. Looked up
   in the platform's environment at every load, so a reload sees what the
   variable holds then. `name` is the source's (NULL: the variable); what
   explain() and locations show is the variable. The variable is borrowed
   and must outlive the source; cf_builder_env_document copies it. A
   variable that is not set is an error, or nothing with CF_OPTIONAL.
   Guarantee: strong. As cf_source_document; a NULL or empty variable name, or one
   holding '=', fails the same way. */
CF_NODISCARD CF_API cf_bool cf_source_env_document(cf_source* s, const char* name,
                                                   int rank, const char* variable,
                                                   const char* format, unsigned flags,
                                                   void* state, size_t state_size);

/* The format a file or document source read with at its last load, by
   the codec's name, and how it was chosen (CF_DETECT_NAMED, _EXTENSION or
   _CONTENT; `how` may be NULL). NULL before a load, for a source that is
   neither, and when no format was chosen. A load that failed in the
   chosen format still names it.
   Guarantee: nothrow. NULL for a NULL source or one of another kind, with `*how` then
   CF_DETECT_NONE. */
CF_API const char* cf_source_file_format(const cf_source* s, cf_detect_how* how);

/* The encoding the last load of a file, document or environment-document
   source read, by its canonical name: "utf-8", "utf-16le" or "utf-16be"
   (a byte-order mark said so), or the one named in the flags, such as
   "windows-1254". NULL before a load and for any other kind of source.
   (1.8, D-108)
   Guarantee: nothrow. NULL for a NULL source or one of another kind. */
CF_API const char* cf_source_file_encoding(const cf_source* s);

/* The method that unpacked what the last load of a file or document source
   read, by its name ("gzip"); NULL when the bytes were not compressed,
   before a load and for any other kind of source. (2.3, D-200)
   Guarantee: nothrow. NULL for a NULL source or one of another kind. */
CF_API const char* cf_source_file_compression(const cf_source* s);

/* The program's own methods for a file, document, directory or image file
   source, looked at before the built-in ones (cf_builder_unpacker). The list
   is borrowed and must outlive the source; without CF_WITH_COMPRESS it is
   not looked at. (2.3, D-200)
   Guarantee: nothrow. A NULL source, or one of another kind, is ignored. */
CF_API void cf_source_file_unpackers(cf_source*                       s,
                                     const struct cf_unpacker* const* list, size_t n);
CF_API void cf_source_dir_unpackers(cf_source* s, const struct cf_unpacker* const* list,
                                    size_t n);
CF_API void cf_source_image_unpackers(cf_source*                       s,
                                      const struct cf_unpacker* const* list, size_t n);

/* A .env file: the same key mapping as the environment, because a .env
   file is an environment written down. Unlike the environment it
   belongs to this program, so a name that derives no key is an error
   rather than another program's variable. */

/* Guarantee: nothrow. A constant. */
CF_API size_t cf_source_dotenv_state_size(void);

/* Guarantee: strong. A NULL `s`, `path` or `state`, a `state` smaller than the state
   size, or an encoding the build does not know fails with `s` and `state` as they
   were. */
CF_NODISCARD CF_API cf_bool cf_source_dotenv(cf_source* s, const char* name, int rank,
                                             const char* path, const char* prefix,
                                             unsigned flags, void* state,
                                             size_t state_size);

/* Guarantee: nothrow. NULL for a NULL source, for a source of another kind and for
   one whose last load did not fail. */
CF_API const cf_error* cf_source_dotenv_error(const cf_source* s);

/* ------------------------------------------------------------------ *
 * A drop-in directory
 *
 * conf.d is how systemd, sudo, apt and a dozen others let a package add
 * configuration without editing a file it does not own. Files are read
 * in byte order, and every one shares the source's rank, so 10-base
 * losing to 90-site is precedence rather than a merge rule and
 * explain() names the file that won.
 *
 * Dotfiles are skipped: an editor's .swp and a package manager's
 * .dpkg-new both land in such a directory and neither is
 * configuration.
 * ------------------------------------------------------------------ */

/* An existing key space, replayed. Every candidate at the rank it
   originally had, not only the winners: a library whose premise is
   explaining itself must not lose provenance at the moment a value
   changes, which is exactly when somebody asks.
   Guarantee: strong. A NULL `s` or `ks` fails with `s` as it was; `ks` is borrowed
   and must outlive the source. */
CF_NODISCARD CF_API cf_bool cf_source_snapshot(cf_source* s, const char* name,
                                               const cf_keyspace* ks);

/* The file a source reads, or NULL.
   Guarantee: nothrow. NULL for a NULL source and for one with no path. */
CF_API const char* cf_source_path(const cf_source* s);

/* Guarantee: nothrow. A constant. */
CF_API size_t cf_source_dir_state_size(void);

/* Guarantee: strong. A NULL `s`, `path` or `state`, a `state` smaller than the state
   size, or an encoding the build does not know fails with `s` and `state` as they
   were. */
CF_NODISCARD CF_API cf_bool cf_source_dir(cf_source* s, const char* name, int rank,
                                          const char* path, const char* format,
                                          unsigned flags, void* state,
                                          size_t state_size);

/* Guarantee: nothrow. NULL for a NULL source, for a source of another kind and for
   one whose last load did not fail. */
CF_API const cf_error* cf_source_dir_error(const cf_source* s);

/* A program's own codecs for the directory's files, looked at before the
   built-in ones (cf_builder_codec, D-68). The list is borrowed and must
   outlive the source.
   Guarantee: nothrow. A NULL source, or one of another kind, is ignored. */
CF_API void cf_source_dir_codecs(cf_source* s, const struct cf_codec* const* codecs,
                                 size_t n);

/* ------------------------------------------------------------------ *
 * A directory of secrets (CF_WITH_DIR)
 *
 * One file a key, as Docker and Kubernetes mount secrets and systemd
 * hands over credentials: the file named db.password is db.password;
 * one named as an environment variable would be - MYAPP_DB__PASSWORD,
 * with `prefix` "MYAPP_" - is mapped as the environment's is; a name
 * that is neither is an error. The value is the file's content without
 * its one trailing newline, as text for the contract to type and, for
 * a secret, to mark CF_SENSITIVE. Dotfiles are skipped, which is also
 * what Kubernetes' own ..data entries are.
 * ------------------------------------------------------------------ */

/* Guarantee: nothrow. A constant. */
CF_API size_t cf_source_secrets_state_size(void);

/* Guarantee: strong. A NULL `s`, `path` or `state`, or a `state` smaller than the
   state size, fails with `s` and `state` as they were. */
CF_NODISCARD CF_API cf_bool cf_source_secrets(cf_source* s, const char* name, int rank,
                                              const char* path, const char* prefix,
                                              unsigned flags, void* state,
                                              size_t state_size);

/* Guarantee: nothrow. NULL for a NULL source, for a source of another kind and for
   one whose last load did not fail. */
CF_API const cf_error* cf_source_secrets_error(const cf_source* s);

/* systemd's credentials: the same reading, of the directory
   $CREDENTIALS_DIRECTORY names at each load, each value placed as
   "systemd credential <id> (<file>)" (cf_builder_credentials, D-80). The
   state is a secrets source's, and cf_source_secrets_error reports it.
   Internal: the builder function is the interface. */
cf_bool cfi_source_credentials(cf_source* s, const char* name, int rank,
                               const char* prefix, unsigned flags, void* state,
                               size_t state_size);

/* ------------------------------------------------------------------ *
 * A key of the Windows Registry
 *
 * Every value under `root` - HKCU\Software\MyApp - and under its
 * subkeys, which are sections: Server\Port is server.port. Names are
 * lowered. REG_DWORD and REG_QWORD are integers, REG_SZ is text the
 * contract types, REG_EXPAND_SZ is not expanded, REG_MULTI_SZ is a list
 * (key.0, key.1, key.count); any other type, and a set unnamed value,
 * is an error naming it. explain() shows each value's full path.
 * CF_OPTIONAL makes a missing key acceptable. Windows only: on any
 * other platform the source fails, optional or not, and says why.
 * ------------------------------------------------------------------ */

/* Guarantee: nothrow. A constant. */
CF_API size_t cf_source_registry_state_size(void);

/* Guarantee: strong. A NULL `s`, `root` or `state`, or a `state` smaller than the
   state size, fails with `s` and `state` as they were. */
CF_NODISCARD CF_API cf_bool cf_source_registry(cf_source* s, const char* name, int rank,
                                               const char* root, unsigned flags,
                                               void* state, size_t state_size);

/* Guarantee: nothrow. NULL for a NULL source, for a source of another kind and for
   one whose last load did not fail. */
CF_API const cf_error* cf_source_registry_error(const cf_source* s);

/* macOS's user defaults (cf_builder_preferences). Internal: the builder
   function is the interface. */
size_t          cfi_source_preferences_state_size(void);
cf_bool         cfi_source_preferences(cf_source* s, const char* name, int rank,
                                       const char* domain, unsigned flags, void* state,
                                       size_t state_size);
const cf_error* cfi_source_preferences_error(const cf_source* s);

/* ------------------------------------------------------------------ *
 * A SQLite store (CF_WITH_SQLITE)
 *
 * The flat key space in one table - configforge(key, type, value,
 * meta) - read in key order, each value typed by its row, and located
 * as "<path>: <meta>", so whatever the writer said about a change is
 * what explain() says about it after a restart. The store is opened
 * read only and never created by reading; CF_OPTIONAL makes a
 * missing one acceptable. Without CF_WITH_SQLITE the source fails, and
 * says which option it needs.
 * ------------------------------------------------------------------ */

/* Guarantee: nothrow. A constant. */
CF_API size_t cf_source_store_state_size(void);

/* Guarantee: strong. A NULL `s`, `path` or `state`, or a `state` smaller than the
   state size, fails with `s` and `state` as they were. */
CF_NODISCARD CF_API cf_bool cf_source_store(cf_source* s, const char* name, int rank,
                                            const char* path, unsigned flags,
                                            void* state, size_t state_size);

/* Guarantee: nothrow. NULL for a NULL source, for a source of another kind and for
   one whose last load did not fail. */
CF_API const cf_error* cf_source_store_error(const cf_source* s);

/* Write `items` to the store at `path`, creating it and its table if
   need be, in one transaction: every item or none, and a key that is
   not valid refuses the lot before anything is written. `meta` - who,
   when, why - is stored with each and is what explain() shows as where
   the value was set; NULL stores none. Hand-written documents are never
   written: a store is where a running program's changes go (Design.md,
   section 39).

   This writes what it is given and asks nothing; it is the tool for
   provisioning a store. A running program writes through cf_write,
   which asks whether it may.
   Guarantee: basic. The store holds none of `items` (one transaction, rolled back),
   but a store that did not exist may be left behind, empty; `err` is set. */
CF_NODISCARD CF_API cf_bool cf_store_set(const char* path, const cf_write_item* items,
                                         size_t count, const char* meta, cf_error* err);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_SOURCE_H */
