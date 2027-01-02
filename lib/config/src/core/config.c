/*
 * config.c - the builder and the configuration facade. C89.
 *
 * Everything here is assembly. The work is done by the key space, the
 * sources and the definition set; this file exists so that a caller
 * never has to know that.
 */

#include "configforge/cf_iterate.h"
#include "configforge/cf_encoding.h"
#include "configforge/configforge.h"
#include "configforge/cf_platform.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_edit.h"
#include "configforge/cf_entry.h"
#include "configforge/cf_error.h"
#include "configforge/cf_explain.h"
#include "configforge/cf_keyspace.h"
#include "configforge/cf_live.h"
#include "configforge/cf_lock.h"
#include "configforge/cf_log.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_platform_file.h"
#include "configforge/cf_port.h"
#include "configforge/cf_report.h"
#include "configforge/cf_value.h"

#if CF_WITH_COMPRESS
#include "configforge/cf_compress.h"
#endif

#include <stddef.h>
#include <string.h>

/* What D-51 rests on, checked by the compiler rather than by a reader:
   every sized struct begins with its size, so a library and a program
   of different 1.x releases agree where to find it; and the integer
   types are the widths the interface says. */
CF_STATIC_ASSERT(offsetof(cf_error, size) == 0, error_size_first);
CF_STATIC_ASSERT(offsetof(cf_def, size) == 0, def_size_first);
CF_STATIC_ASSERT(offsetof(cf_source_vtable, size) == 0, vtable_size_first);
CF_STATIC_ASSERT(offsetof(cf_codec, size) == 0, codec_size_first);
CF_STATIC_ASSERT(offsetof(cf_doc_sink, size) == 0, sink_size_first);
CF_STATIC_ASSERT(offsetof(cf_live_status, size) == 0, status_size_first);
CF_STATIC_ASSERT(offsetof(cf_live_options, size) == 0, options_size_first);
CF_STATIC_ASSERT(offsetof(cf_log_event, size) == 0, log_size_first);
CF_STATIC_ASSERT(offsetof(cf_report_info, size) == 0, report_info_size_first);
CF_STATIC_ASSERT(sizeof(cf_i64) == 8 && sizeof(cf_u64) == 8, i64_is_64_bits);
CF_STATIC_ASSERT(sizeof(cf_i32) == 4 && sizeof(cf_u32) == 4, i32_is_32_bits);

#define CF_BUILDER_SOURCES 16
#define CODEC_SIZE_1_0                                                                 \
    offsetof(cf_codec, decode_self) /* where 1.0's cf_codec ended (D-51) */

/* A file that the value of a key chooses (D-302). */
typedef struct config_choice {
    struct config_choice* next;
    size_t                source; /* which of the sources reads it */
    const char*           key;
    const char*           pattern; /* its path, with a `*` for the value */
    const char*           value; /* what chose the file that was read; NULL: none did */
} config_choice;

/* One call of cf_builder_missing. */
typedef struct missing_rule {
    const char*                what; /* a source's name or path, or a key; NULL: all */
    int                        level;
    const struct missing_rule* next;
} missing_rule;

/* The longest answer cf_builder_ask's function may give, with its NUL. */
#define CF_ASK_MAX 1024u

struct cf_builder {
    cf_arena*         arena;
    cf_source         sources[CF_BUILDER_SOURCES];
    size_t            nsources;
    size_t            document_depth;
    size_t            document_write_depth;
    size_t            document_budget;
    cf_defset         defs;
    cf_unknown_policy unknown;
    cf_bool           track_reads;
    cf_bool           track_misreads;
    cf_bool           predicted;
    cf_bool           keep_numbers; /* cf_number_options.keep_text (D-241) */
    unsigned          numbers;      /* its other members, as CF_NUMBERS_* */

    /* The first failure, held until create reports it. A definition
       block should read as a block rather than as an error check after
       every line. */
    cf_error pending;
    cf_bool  failed;
    char     prefix[CF_SOURCE_MAX];

    /* Whether the arena is ours to free. A caller who built inside
       their own buffer keeps it; freeing it would be freeing memory
       this library never allocated. */
    cf_bool owns_arena;

    /* The configuration being derived from, while cf_derive builds:
       its candidates are loaded before any source, and its files'
       stamps carried over. NULL for an ordinary build. */
    const struct cf_config* inherit;

    /* How many candidates to expect, when a reload knows (the generation
       before held this many); 0 for no guess. Only a guess (D-76). */
    size_t expect;

    /* The sources the program allows to be written, by name, checked
       against what each can do when the configuration is created. */
    const char* writable[CF_BUILDER_SOURCES];
    size_t      nwritable;

    /* cf_builder_write_wait's: for the sources that set none. */
    unsigned long write_wait_ms;

    /* Where what is worth a log line goes (cf_log.h); NULL for nowhere. */
    cf_log_fn    log;
    void*        log_user;
    cf_log_level log_min;

    /* What cf_builder_errors asked for (D-209); NULL for a build that stops
       at its first error and only returns it. */
    cfi_errors* errors;

    /* config_log_events once either was asked for, else NULL: a program that
       asks for neither does not link it (L-33). */
    void (*tell)(const cf_config* c, const cfi_errors* errors);

    /* cf_builder_missing's levels, the last said first, and what reads them; and
       cf_builder_ask's function, and what calls it. NULL for a program that asks
       for neither, which does not link them. */
    const missing_rule* missing;
    cf_bool (*missed)(const cf_config* c, const cf_builder* b, cf_bool failing,
                      cf_error* e);
    cf_ask_fn ask;
    void*     ask_user;
    cf_bool (*asking)(cf_config* c, const cf_builder* b);

    /* The program's own codecs (cf_builder_codec, D-68), borrowed. */
    const cf_codec* codecs[CF_BUILDER_CODECS];
    size_t          ncodecs;

    /* Its own decompression methods (cf_builder_unpacker, D-200), borrowed;
       the list is the arena's, and a source keeps the list it was made
       with: one more method makes a new one. */
    const struct cf_unpacker* const* unpackers;
    size_t                           nunpackers;

    /* The command line cf_app_builder was given (after the UTF-8 step)
       and the source that reads it, kept so cf_builder_response_files
       can hand that source the expanded vector. NULL for a builder
       with no command line. */
    int          cli_argc;
    char* const* cli_argv;
    cf_source*   cli_src;
    cf_bool      cli_expanded;

    /* The environment the last cf_builder_env was given: what
       cf_builder_app_files reads (D-124). Borrowed; NULL for none. */
    char* const* env;

    /* The profile cf_builder_app_files found (D-120): whether it ran, so
       that create defines the key, and the name, NULL for none. */
    cf_bool     profile_key;
    const char* profile;
    cf_bool     profile_given; /* by the program, to cf_builder_profiles */
    const char* profiles;      /* the table that has theirs in a file, or NULL */

    /* The files that a key's value chooses (D-302), the first added first. */
    config_choice* choices;
};

struct cf_config {
    cf_arena*        arena;
    cf_keyspace      keys;
    cf_defset        defs;
    cf_source        sources[CF_BUILDER_SOURCES];
    const cf_source* view[CF_BUILDER_SOURCES];
    cf_source_view   sv;
    cf_apply_report  report;
    /* A null-terminated order of split targets; kept through derive so
       the first failure is the first declared conversion. */
    const char** split_order;

    /* Shared ownership, so a reader can hold a snapshot while another
       is built. Atomic because the threading contract (D-14) says reads
       are safe concurrently, and a release is a read of the count
       followed by at most one free. */
    cf_refcount refs;
    cf_bool     owns_arena;

    /* One flag per key, by its index, set the first time a read asks
       for it; NULL unless the builder asked for cf_builder_track_reads.
       The one thing a read writes, so each flag is atomic and written
       only while clear: a key read on every request costs a load. */
    cf_refcount* reads;

    /* The reads the contract does not have (D-121), NULL unless the
       builder asked for cf_builder_track_misreads. A fixed table,
       claimed and published without a lock. */
    cf_misread_log* misreads;

    /* Kept so that deriving inherits it: a derived configuration that
       accepted unknown keys the original refused would be a different
       contract wearing the same name. */
    cf_unknown_policy unknown;

    /* The profile the program ran under (D-120), NULL for none. */
    const char* profile;

    /* The files that a key's value chose (D-302): a derived configuration may not have
       another value and the first one's file. */
    config_choice* choices;

    /* The files this configuration was read from, stamped as they were
       when it was built. Kept so a caller can ask whether any of them
       has moved on without holding the paths itself. */
    const char** watch_paths;
    cf_stamp*    watch_stamps;
    size_t       watch_count;
    /* The source load outcomes, kept only for builds with a missing policy. */
    unsigned char* source_absent;

    /* Which sources cf_write may write, by slot: granted by the program
       and able to be written, both checked when this was created. */
    cf_bool writable[CF_BUILDER_SOURCES];

    /* The builder's log, kept so that a derived configuration logs where
       its original did. */
    cf_log_fn    log;
    void*        log_user;
    cf_log_level log_min;

    /* The builder's codecs, for cf_emit and cf_config_codec, and for a
       derived configuration to read with the same ones. */
    const cf_codec* codecs[CF_BUILDER_CODECS];
    size_t          ncodecs;
};

/* ------------------------------------------------------------------ *
 * Builder
 * ------------------------------------------------------------------ */

/* A source of the configuration a derived one came from: its name,
   rank, kind and file, and nothing to load, because its candidates
   arrive with the rest of the original's. Without these, a derived
   configuration knew only "inherited" and the new source, so explain()
   said "?" for every rank in between, the default appeared twice, and
   a policy naming the environment could not find it. */
static cf_bool config_ghost_load(const cf_source* s, cf_keyspace* ks) {
    (void)s;
    (void)ks;
    return CF_TRUE;
}

static const char* config_ghost_path(const cf_source* s) {
    return (const char*)s->ref;
}

/* The files a source's last load read besides its own path (an include's),
   for a source whose table reaches the member (D-51); none for a stand-in. */
static size_t source_extra(const cf_source* s, const char* const** list);

static cf_bool config_is_ghost(const cf_source* s) {
    return ((s->vt != NULL) && (s->vt->load == config_ghost_load)) ? CF_TRUE : CF_FALSE;
}

static size_t source_extra(const cf_source* s, const char* const** list) {
    *list = NULL;
    if ((s->vt == NULL) || (s->vt->size < sizeof(cf_source_vtable)) ||
        (s->vt->extra_paths == NULL) || config_is_ghost(s)) {
        return 0;
    }
    return s->vt->extra_paths(s, list);
}

/* ------------------------------------------------------------------ *
 * Paths relative to the file that gives them (CF_FILE_RELATIVE, D-294)
 * ------------------------------------------------------------------ */

static cf_bool place_sep(char c) {
#if CF_PLATFORM_WIN32
    return ((c == '/') || (c == '\\')) ? CF_TRUE : CF_FALSE;
#else
    return (c == '/') ? CF_TRUE : CF_FALSE;
#endif
}

/* Whether the place `at` is in the file `path`: a place is the file's name and what
   follows it, cut at CF_KEY_MAX. */
static cf_bool place_in(const char* at, const char* path) {
    const size_t n = strlen(path);
    const size_t m = strlen(at);

    if (m < n) {
        return ((m >= ((size_t)CF_KEY_MAX - 1u)) && (memcmp(at, path, m) == 0))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    return ((memcmp(at, path, n) == 0) &&
            ((at[n] == '\0') || (at[n] == ':') || (at[n] == ' ')))
               ? CF_TRUE
               : CF_FALSE;
}

/* The length of the directory, its separator included, of the file that `c` came
   from, which is the source's own or one that it includes, and `*file` its name;
   0 for a source without a file and a file of the directory the program is in. */
static size_t place_dir(const cf_config* cfg, const cf_candidate* c,
                        const char** file) {
    const char* const* extra = NULL;
    const cf_source*   s;
    const char*        found = NULL;
    const char*        path;
    size_t             n;
    size_t             i;

    if ((c->at == NULL) || (c->origin <= 0) || ((size_t)c->origin > cfg->sv.count)) {
        return 0u;
    }
    s    = cfg->sv.items[(size_t)c->origin - 1u];
    path = ((s->vt != NULL) && (s->vt->path != NULL)) ? s->vt->path(s) : NULL;
    n    = source_extra(s, &extra);
    for (i = 0u; (i < n) && (found == NULL); ++i) {
        if (place_in(c->at, extra[i]) != CF_FALSE) {
            found = extra[i];
        }
    }
    if ((found == NULL) && (path != NULL)) {
        n = strlen(path);
        /* A drop-in's place has the directory, a '/' and the drop-in's name. */
        if ((strcmp(s->vt->kind, "dir") == 0) && (n > 0u) &&
            (strncmp(c->at, path, n) == 0) && (c->at[n] == '/')) {
            *file = c->at;
            return n + 1u;
        }
        found = place_in(c->at, path) ? path : NULL;
    }
    if (found == NULL) {
        return 0u;
    }
    *file = found;
    n     = strlen(found);
    while ((n > 0u) && !place_sep(found[n - 1u])) {
        --n;
    }
    return n;
}

/* `c` with its file's directory in front, when it is a relative path of a file. */
static cf_bool place_one(cf_config* cfg, cf_candidate* c) {
    const cf_text* t    = &c->value.u.t;
    const char*    file = NULL;
    size_t         dir;
    char*          p;
    const cf_bool  raw = (((c->flags & (CF_CAND_TEMPLATE | CFI_CAND_PLACED)) != 0u) ||
                          (c->value.type != CF_TYPE_TEXT))
                             ? CF_TRUE
                             : CF_FALSE;

    if (raw || (t->n == 0u) || place_sep(t->p[0])) {
        return CF_TRUE;
    }
#if CF_PLATFORM_WIN32
    if ((t->n > 1u) && (t->p[1] == ':')) {
        return CF_TRUE; /* a drive */
    }
#endif
    dir = place_dir(cfg, c, &file);
    if (dir == 0u) {
        return CF_TRUE;
    }
    p = (char*)cf_arena_alloc(cfg->arena, dir + t->n + 1u);
    if (p == NULL) {
        return CF_FALSE;
    }
    (void)memcpy(p, file, dir);
    (void)memcpy(&p[dir], t->p, t->n);
    p[dir + t->n] = '\0';
    if (c->written == NULL) {
        c->written = t->p;
    }
    cf_value_text(&c->value, p, dir + t->n);
    c->flags |= CFI_CAND_PLACED;
    return CF_TRUE;
}

/* Every value of every key that has the flag, the ones that lost too: a derived
   configuration may choose one, and has no files. */
static cf_bool config_places(cf_config* cfg, cf_error* err) {
    unsigned any = 0u;
    size_t   i;

    for (i = 0u; i < cfg->defs.count; ++i) {
        any |= cfg->defs.defs[i].flags;
    }
    if ((any & (unsigned)CF_FILE_RELATIVE) == 0u) {
        return CF_TRUE;
    }
    for (i = 0u; i < cf_ks_count(&cfg->keys); ++i) {
        cf_entry*     e = cf_ks_at_mut(&cfg->keys, i);
        const cf_def* d = cf_defset_find(&cfg->defs, e->key, e->keylen);
        cf_candidate* c;

        if ((d == NULL) || ((d->flags & (unsigned)CF_FILE_RELATIVE) == 0u)) {
            continue;
        }
        for (c = e->chain; c != NULL; c = c->next) {
            if (!place_one(cfg, c)) {
                return cf_error_set(err, CF_E_MEMORY, e->key, NULL,
                                    "no room for the path of '%s'", e->key);
            }
        }
    }
    return CF_TRUE;
}

/* A list of borrowed codecs, element by element. */
static void codecs_copy(const cf_codec** to, const cf_codec* const* from, size_t n) {
    size_t i;
    for (i = 0; i < n; ++i) {
        to[i] = from[i];
    }
}

/* The first failure is kept, as a copy that the builder holds until
   create reports it; `e` is cleared either way, since a text of its own
   would have no one to release it. */
static void builder_fail(cf_builder* b, cf_error* e) {
    if (!b->failed) { /* the first failure is the useful one */
        b->failed = CF_TRUE;
        cf_error_copy(&b->pending, e);
    }
    cf_error_clear(e);
}

/* The number of definitions that come now, for the room of them at once. */
void cfi_builder_expect(cf_builder* b, size_t more) {
    if (!b->failed) {
        cfi_defset_expect(&b->defs, more);
    }
}

/* For fields.c, whose definitions are refused before one is made. */
void cfi_builder_refuse(cf_builder* b, cf_error* e) {
    builder_fail(b, e);
}

/* A stateful source takes zeroed state in the builder's arena. Store
   its first allocation error directly: the builder owns the diagnostic.
   No temporary error needs to be copied or cleared. */
static void* builder_source_state(cf_builder* b, size_t bytes, const char* source,
                                  const char* message) {
    void* state = cf_arena_calloc(b->arena, bytes);

    if ((state == NULL) && (b->failed == CF_FALSE)) {
        b->failed = CF_TRUE;
        (void)cf_error_set(&b->pending, CF_E_MEMORY, NULL, source, "%s", message);
    }
    return state;
}

static cf_builder* builder_on(cf_arena* ar, cf_bool owns) {
    cf_builder* b;

    if (ar == NULL) {
        return NULL;
    }
    b = (cf_builder*)cf_arena_calloc(ar, sizeof(cf_builder));
    if (b == NULL) {
        if (owns != CF_FALSE) {
            cf_arena_free(ar);
        }
        return NULL;
    }
    b->owns_arena = owns;
    b->arena      = ar;
    b->unknown    = CF_UNKNOWN_IGNORE;
    cf_error_clear(&b->pending);
    b->pending.size = sizeof(cf_error);

    if (!cf_defset_init(&b->defs, ar, cf_arena_is_fixed(ar) ? 16u : 2u)) {
        if (owns != CF_FALSE) {
            cf_arena_free(ar);
        }
        return NULL;
    }
    return b;
}

cf_builder* cf_build(const cf_allocator* alloc) {
    return builder_on(cf_arena_new(alloc, 0), CF_TRUE);
}

cf_builder* cf_build_in(cf_arena* arena) {
    /* Borrowed. The caller's buffer holds everything the configuration
       points at, so it has to outlive the configuration - on the target
       this exists for it is a static array and outlives everything. */
    return builder_on(arena, CF_FALSE);
}

void cf_builder_abort(cf_builder* b) {
    if ((b != NULL) && b->owns_arena) {
        cf_arena_free(b->arena);
    }
}

/* MYAPP_ from "myapp". ASCII folding only: cf_to_upper is the
   library's own, because toupper is locale-dependent and in a Turkish
   locale would turn the prefix of an application called "minio" into
   something no environment variable matches. */
static void derive_prefix(const char* name, char* out, size_t cap) {
    size_t i;
    size_t n = 0;

    if ((name == NULL) || (cap < 2u)) {
        if (cap > 0u) {
            out[0] = '\0';
        }
        return;
    }
    for (i = 0; (name[i] != '\0') && ((n + 2u) < cap); ++i) {
        int c = (unsigned char)name[i];
        /* One cast over the whole choice: '_' is an int in C, so a
           cast on one arm alone left the other arm narrowing. */
        out[n++] = (char)(cf_is_alnum(c) ? cf_to_upper(c) : '_');
    }
    out[n++] = '_';
    out[n]   = '\0';
}

/* The Go binding's argv and environment are already UTF-8. Native
   applications keep the platform command-line conversion. */
static cf_builder* app_builder_inputs(const char* name, int argc, char* const* argv,
                                      char* const* environment, cf_bool platform_args) {
    cf_builder* b = cf_build(NULL);
    int         n = argc;

    if (b == NULL) {
        return NULL;
    }
    derive_prefix(name, b->prefix, sizeof b->prefix);

#if CF_WITH_CLI
    /* UTF-8 first: a response file's name (cf_builder_response_files)
       may itself contain a character the code page dropped. Identity on
       platforms that need nothing, so the conventional path pays
       nothing for it. An argument that starts with @ is an ordinary
       argument here: expanding it is opt-in (D-79), because an
       untrusted positional would otherwise inject options and tell
       which files exist. */
    if (platform_args != CF_FALSE) {
        argv = cf_cli_args(argc, argv, b->arena, &n);
    }
    if (cf_builder_cli(b, "cli", CF_RANK_CLI, n, argv) != CF_FALSE) {
        b->cli_argc = n;
        b->cli_argv = argv;
        b->cli_src  = &b->sources[b->nsources - 1u];
    }
#else
    (void)argv; /* a build without the command line begins without it */
    (void)n;
    (void)platform_args;
#endif
#if CF_WITH_ENV
    (void)cf_builder_env(b, "env", CF_RANK_ENV, b->prefix, environment);
#else
    (void)environment; /* a build without the source begins without it */
#endif
    return b;
}

cf_builder* cf_app_builder(const char* name, int argc, char* const* argv) {
    return app_builder_inputs(name, argc, argv, cf_environ(), CF_TRUE);
}

const char* cf_profile(const cf_config* c) {
    return (c != NULL) ? c->profile : NULL;
}

/* The key `profile` for a program that called cf_builder_app_files, unless its
   contract defines it: --profile is never an unknown key. */
/* Out of line: its cf_def would otherwise join cf_builder_create's frame,
   which s390x's ABI puts over the 2048-byte budget (gate.stack). */
CF_NOINLINE static void builder_define_profile(cf_builder* b) {
    cf_def d;

    if (!b->profile_key || (cf_defset_find(&b->defs, "profile", 7) != NULL)) {
        return;
    }
    cf_def_init(&d, CF_TYPE_TEXT, "profile");
    d.description = "the configuration profile";
    (void)cf_builder_define(b, &d);
}

cf_bool cf_builder_response_files(cf_builder* b) {
    cf_error e        = CF_ERROR_INIT;
    int      n        = 0;
    char**   expanded = NULL;

#if !CF_WITH_CLI
    if ((b != NULL) && !b->failed) {
        (void)cf_error_set(&e, CF_E_CAPABILITY, NULL, NULL,
                           "cf_builder_response_files: this build was compiled "
                           "without CF_WITH_CLI");
        builder_fail(b, &e);
    }
#endif
    if ((b == NULL) || (b->cli_src == NULL)) {
        return CF_FALSE;
    }
    if (b->cli_expanded || (b->cli_argv == NULL)) {
        return b->failed ? CF_FALSE : CF_TRUE;
    }
    b->cli_expanded = CF_TRUE;
    if (!cf_cli_expand(b->cli_argc, b->cli_argv, b->arena, &n, &expanded, &e)) {
        /* A response file that cannot be read is a command line the
           user meant and did not get, so it is held and reported by
           create() rather than quietly ignored. */
        builder_fail(b, &e);
        return CF_FALSE;
    }
    b->cli_src->u.cli.argc = n;
    b->cli_src->u.cli.argv = expanded;
    return CF_TRUE;
}

#if CF_WITH_SEARCH

/* A program's directory name: 1 to 64 of A-Z a-z 0-9 . _ - and not "." or
   "..". */
static cf_bool app_name_ok(const char* name) {
    size_t n = (name != NULL) ? strlen(name) : 0;
    size_t i;

    if ((n == 0u) || (n > 64u) || (strcmp(name, ".") == 0) ||
        (strcmp(name, "..") == 0)) {
        return CF_FALSE;
    }
    for (i = 0; i < n; ++i) {
        const char c = name[i];
        if (!(((c >= 'A') && (c <= 'Z')) || ((c >= 'a') && (c <= 'z')) ||
              ((c >= '0') && (c <= '9')) || (c == '.') || (c == '_') || (c == '-'))) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* A refusal of cf_builder_app_files, held for create like any other. */
static void app_files_refuse(cf_builder* b, const char* what, const char* fmt,
                             const char* arg) {
    cf_error e = CF_ERROR_INIT;
    char     cut[41];
    size_t   n = (arg != NULL) ? strlen(arg) : 0;

    if (n > 40u) {
        n = 40;
    }
    if (n > 0u) {
        (void)memcpy(cut, arg, n);
    }
    cut[n] = '\0';
    (void)cf_error_set(&e, CF_E_POLICY, NULL, what, fmt, cut);
    builder_fail(b, &e);
}

cf_bool cfi_builder_app_files(cf_builder* b, const char* name, const char* format,
                              cf_app_platform platform, char* const* environment) {
    cf_app_place places[CF_APP_PLACES_MAX];
    char         pname[64];
    char         prefix[CF_SOURCE_MAX];
    const char*  profile = NULL;
    size_t       n;
    size_t       i;
    int          found;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (!app_name_ok(name)) {
        app_files_refuse(b, name,
                         "cf_builder_app_files: '%s' is not a program name: "
                         "letters, digits, '.', '_' and '-', up to 64",
                         (name != NULL) ? name : "");
        return CF_FALSE;
    }
    if ((format == NULL) ||
        ((cf_codec_among(b->codecs, b->ncodecs, format, NULL) == NULL) &&
         (cf_codec_by_name(format) == NULL))) {
        app_files_refuse(b, name, "cf_builder_app_files: this build has no format '%s'",
                         (format != NULL) ? format : "");
        return CF_FALSE;
    }
    if (b->prefix[0] != '\0') {
        (void)memcpy(prefix, b->prefix, sizeof prefix);
    } else {
        derive_prefix(name, prefix, sizeof prefix);
    }
    found = (b->profile_given != CF_FALSE)
                ? 0
                : cfi_app_profile(b->cli_argc, b->cli_argv, environment, prefix, pname,
                                  sizeof pname);
    if (found < 0) {
        app_files_refuse(b, name,
                         "cf_builder_app_files: '%s' is not a profile name: letters, "
                         "digits, '_' and '-', up to 32",
                         pname);
        return CF_FALSE;
    }
    if (b->profile_given != CF_FALSE) {
        profile = b->profile;
    }
    if (found > 0) {
        profile = cf_arena_dup(b->arena, pname, strlen(pname));
        if (profile == NULL) {
            app_files_refuse(b, name, "cf_builder_app_files: no memory for the '%s'",
                             "profile");
            return CF_FALSE;
        }
    }
    n = cfi_app_places(b->arena, platform, environment, name, format, profile, places,
                       CF_APP_PLACES_MAX);
    if (n == (size_t)-1) {
        app_files_refuse(b, name,
                         "cf_builder_app_files: the places of '%s' do not fit (a path "
                         "past the path limit, or no memory)",
                         name);
        return CF_FALSE;
    }
    for (i = 0; (i < n) && !b->failed; ++i) {
        if (places[i].dir != CF_FALSE) {
            (void)cf_builder_dir(b, places[i].path, places[i].rank, places[i].path,
                                 NULL, CF_OPTIONAL);
        } else {
            (void)cf_builder_file(b, places[i].path, places[i].rank, places[i].path,
                                  format, CF_OPTIONAL);
        }
    }
    b->profile_key = CF_TRUE;
    b->profile     = profile;
    return !b->failed;
}

#else /* !CF_WITH_SEARCH */

cf_bool cfi_builder_app_files(cf_builder* b, const char* name, const char* format,
                              cf_app_platform platform, char* const* environment) {
    cf_error e = CF_ERROR_INIT;

    (void)format;
    (void)platform;
    (void)environment;
    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    (void)cf_error_set(&e, CF_E_CAPABILITY, NULL, name,
                       "cf_builder_app_files: this build was compiled without "
                       "CF_WITH_SEARCH");
    builder_fail(b, &e);
    return CF_FALSE;
}

#endif /* CF_WITH_SEARCH */

/* Whether `part` is one name or more, none empty, no more than a document nests. */
static cf_bool builder_part_ok(const char* part) {
    size_t  names = 1u;
    size_t  n     = 0u; /* of the name so far */
    size_t  i;
    cf_bool ok = CF_TRUE;

    for (i = 0u; (part[i] != '\0') && ok; ++i) {
        if (part[i] != '.') {
            ++n;
        } else {
            ok = (n != 0u) ? CF_TRUE : CF_FALSE;
            n  = 0u;
            ++names;
        }
    }
    return (ok && (n != 0u) && (names <= (size_t)CF_FLATTEN_MAX_DEPTH)) ? CF_TRUE
                                                                        : CF_FALSE;
}

/* The profile's table in the table of them, in the part of the file that is read;
   NULL, the builder failed, when it does not fit. */
static const char* builder_profile_part(cf_builder* b, const char* part) {
    const char* pieces[3];
    size_t      n     = 0u;
    size_t      i     = 0u;
    cf_error    e     = CF_ERROR_INIT;
    char*       whole = NULL;

    pieces[0] = part;
    pieces[1] = b->profiles;
    pieces[2] = b->profile;
    for (i = 0u; i < 3u; ++i) {
        n += (pieces[i] != NULL) ? (strlen(pieces[i]) + 1u) : 0u;
    }
    whole = (char*)cf_arena_alloc(b->arena, n);
    if (whole == NULL) {
        (void)cf_error_set(&e, CF_E_MEMORY, NULL, NULL, "no room for a profile");
        builder_fail(b, &e);
        return NULL;
    }
    n = 0u;
    for (i = 0u; i < 3u; ++i) {
        const size_t len = (pieces[i] != NULL) ? strlen(pieces[i]) : 0u;

        if (len != 0u) {
            (void)memcpy(&whole[n], pieces[i], len);
            n += len;
            whole[n] = (i < 2u) ? '.' : '\0';
            ++n;
        }
    }
    if (!builder_part_ok(whole)) {
        (void)cf_error_set(&e, CF_E_DEFINITION, NULL, whole,
                           "'%s' is deeper than a document nests", whole);
        builder_fail(b, &e);
        return NULL;
    }
    return whole;
}

/* The document just added, `part` of it or all, has the profiles' tables where the
   program has said that there are any (D-301). */
static cf_bool builder_profiled(cf_builder* b, const char* part) {
    const char* active = NULL;

    if (b->profiles == NULL) {
        return CF_TRUE;
    }
    if (b->profile != NULL) {
        active = builder_profile_part(b, part);
        if (active == NULL) {
            return CF_FALSE;
        }
    }
    cfi_source_file_profiles(&b->sources[b->nsources - 1u], b->profiles, active);
    return CF_TRUE;
}

cf_bool cf_builder_profiles(cf_builder* b, const char* table, const char* active) {
    const char* what = (table != NULL) ? table : "profile";
    const char* own  = NULL;
    size_t      n    = strlen(what);
    char        name[64];
    int         found = 0;
    cf_error    e     = CF_ERROR_INIT;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
#if CF_WITH_INCLUDE
    if (active != NULL) {
        found = cfi_profile_name(active, name, sizeof name);
    } else {
        /* Without a prefix the variable would be PROFILE, which is anybody's. */
        static char* const nothing[] = {NULL};
        char* const*       env       = (b->env != NULL) ? b->env : cf_environ();

        found = cfi_app_profile(b->cli_argc, b->cli_argv,
                                (b->prefix[0] != '\0') ? env : nothing, b->prefix, name,
                                sizeof name);
    }
    if (!cf_key_valid(what, n) || (memchr(what, '.', n) != NULL)) {
        (void)cf_error_set(&e, CF_E_POLICY, NULL, what,
                           "'%s' is not one segment of a key, and so no table that has "
                           "the profiles' tables",
                           what);
    } else if (found < 0) {
        (void)cf_error_set(&e, CF_E_POLICY, NULL, what,
                           "'%s' is not a profile name: letters, digits, '_' and '-', "
                           "up to 32",
                           name);
    } else {
        what = cf_arena_dup(b->arena, what, n);
        own  = (found > 0) ? cf_arena_dup(b->arena, name, strlen(name)) : NULL;
        if ((what != NULL) && ((found == 0) || (own != NULL))) {
            b->profiles      = what;
            b->profile       = own;
            b->profile_given = (active != NULL) ? CF_TRUE : CF_FALSE;
            b->profile_key   = CF_TRUE;
            return CF_TRUE;
        }
        (void)cf_error_set(&e, CF_E_MEMORY, NULL, NULL, "no room for a profile");
    }
#else
    (void)own;
    (void)n;
    (void)name;
    (void)found;
    (void)active;
    (void)cf_error_set(&e, CF_E_CAPABILITY, NULL, what,
                       "the profiles' tables of a file are asked for, and this build "
                       "was compiled without CF_WITH_INCLUDE");
#endif
    builder_fail(b, &e);
    return CF_FALSE;
}

cf_bool cf_builder_app_files(cf_builder* b, const char* name, const char* format) {
    const cf_app_platform platform =
#if CF_PLATFORM_WIN32
        CF_APP_WINDOWS;
#elif CF_PLATFORM_MACOS
        CF_APP_MACOS;
#else
        CF_APP_POSIX;
#endif

    if (b == NULL) {
        return CF_FALSE;
    }
    return cfi_builder_app_files(b, name, format, platform,
                                 (b->env != NULL) ? b->env : cf_environ());
}

cf_bool cf_builder_search_up(cf_builder* b, const char* name, int rank,
                             const char* from, const char* const* files,
                             const char* const* roots, unsigned flags) {
    char        path[CF_PATH_MAX];
    const char* above = NULL;
    cf_error    e     = CF_ERROR_INIT;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (!cfi_search_up(b->arena, from, files, roots, flags, path, &above, &e)) {
        builder_fail(b, &e);
        return CF_FALSE;
    }
    if (!cf_builder_file(b, (name != NULL) ? name : path, rank, path, NULL,
                         flags & ~(unsigned)CF_TRUSTED_DIR)) {
        return CF_FALSE;
    }
    if (above != NULL) {
        cfi_source_file_trusted(&b->sources[b->nsources - 1u], above);
    }
    return CF_TRUE;
}

/* A copy of a string the caller handed over, in the builder's arena: no
   name, path or prefix is borrowed past the call that took it, so a
   buffer the caller frees afterwards is never read - by create, by
   explain(), or by a watcher. On no memory the builder fails, and create
   says so. */
static const char* builder_dup(cf_builder* b, const char* s) {
    char* out;

    if ((b == NULL) || (s == NULL)) {
        return s;
    }
    out = cf_arena_dup(b->arena, s, strlen(s));
    if ((out == NULL) && !b->failed) {
        cf_error e = CF_ERROR_INIT;
        (void)cf_error_set(&e, CF_E_MEMORY, NULL, s, "no room to copy '%s'", s);
        builder_fail(b, &e);
    }
    return (out != NULL) ? out : s;
}

static cf_source* builder_slot(cf_builder* b) {
    if ((b == NULL) || b->failed) {
        return NULL;
    }
    if (b->nsources >= CF_BUILDER_SOURCES) {
        cf_error e = CF_ERROR_INIT;
        (void)cf_error_set(&e, CF_E_POLICY, NULL, NULL,
                           "more than %zu sources: a precedence chain that long "
                           "is the problem this library exists to prevent",
                           (size_t)CF_BUILDER_SOURCES);
        builder_fail(b, &e);
        return NULL;
    }
    return &b->sources[b->nsources];
}

#if CF_WITH_COMPRESS
/* One more method: a new list in the arena, since the sources already made
   keep the old one. */
static cf_bool builder_unpackers_add(cf_builder* b, const struct cf_unpacker* u) {
    const size_t               n = b->nunpackers;
    const struct cf_unpacker** own =
        (const struct cf_unpacker**)cf_arena_alloc(b->arena, (n + 1u) * sizeof *own);
    size_t i;

    if (own == NULL) {
        return CF_FALSE;
    }
    for (i = 0; i < n; ++i) {
        own[i] = b->unpackers[i];
    }
    own[n]        = u;
    b->unpackers  = own;
    b->nunpackers = n + 1u;
    return CF_TRUE;
}
#endif

/* Whether `path` is a .cfx. file, compressed (app.cfx.toml.gz) or not. */
static cf_bool builder_is_cfx(const cf_builder* b, const char* path, unsigned flags) {
    return (b != NULL)
               ? cfi_path_is_cfx_in(path, flags, b->unpackers, b->nunpackers, b->arena)
               : CF_FALSE;
}

/* The codecs registered so far, copied into the arena: the builder goes
   when it creates, and a file, a document or a directory is read again
   on every reload. *out is the copy, or NULL when there are none; false,
   the builder failed, when there is no room for it. */
static cf_bool builder_codecs_copy(cf_builder* b, const char* what,
                                   const cf_codec* const** out) {
    const cf_codec** own;

    *out = NULL;
    if (b->ncodecs == 0u) {
        return CF_TRUE;
    }
    own = (const cf_codec**)cf_arena_alloc(b->arena, b->ncodecs * sizeof(cf_codec*));
    if (own == NULL) {
        cf_error e = CF_ERROR_INIT;
        (void)cf_error_set(&e, CF_E_MEMORY, NULL, what,
                           "no room for the codecs of '%s'", what);
        builder_fail(b, &e);
        return CF_FALSE;
    }
    codecs_copy(own, b->codecs, b->ncodecs);
    *out = own;
    return CF_TRUE;
}

/* A slot for a source that takes flags, refusing a bit that is not a
   source flag: a definition flag passed here by mistake, or one from a
   later 1.x this library does not know. `allowed` is what this kind of
   source knows: a directory knows more than the others (D-83). */
static cf_source* builder_slot_mask(cf_builder* b, const char* name, unsigned flags,
                                    unsigned allowed) {
    /* A value above the last encoding lies inside the mask a file source
       passes, and is as unknown as a bit outside it (D-108). */
    unsigned unknown = flags & ~allowed;

    if ((flags & CF_ENCODING_MASK) > (unsigned)CF_ENCODING_LAST) {
        unknown |= flags & (unsigned)CF_ENCODING_MASK;
    }
    if ((b != NULL) && !b->failed && (unknown != 0u)) {
        cf_error e = CF_ERROR_INIT;
        (void)cf_error_set(
            &e, CF_E_POLICY, NULL, name,
            "flags 0x%x are not source flags this library knows (CF_OPTIONAL "
            "is); a definition flag such as CF_REQUIRED belongs on the key",
            unknown);
        builder_fail(b, &e);
        return NULL;
    }
    return builder_slot(b);
}

static cf_source* builder_slot_flags(cf_builder* b, const char* name, unsigned flags) {
    return builder_slot_mask(b, name, flags, (unsigned)CF_SOURCE_FLAGS);
}

/* The slot of a file or a document, which may name its encoding (D-108) and
   its compression (D-200). */
static cf_source* builder_slot_file(cf_builder* b, const char* name, unsigned flags) {
    return builder_slot_mask(b, name, flags, CF_FILE_SOURCE_FLAGS);
}

/* The slot of an environment document or a .env file: text, never compressed. */
static cf_source* builder_slot_text(cf_builder* b, const char* name, unsigned flags) {
    return builder_slot_mask(b, name, flags, (unsigned)CF_TEXT_SOURCE_FLAGS);
}

cf_bool cf_builder_memory(cf_builder* b, const char* name, int rank,
                          const cf_pair* pairs, size_t count) {
    cf_source* s = builder_slot(b);
    if ((s == NULL) || !cf_source_memory(s, builder_dup(b, name), rank, pairs, count)) {
        return CF_FALSE;
    }
    ++b->nsources;
    return CF_TRUE;
}

cf_bool cf_builder_env(cf_builder* b, const char* name, int rank, const char* prefix,
                       char* const* environment) {
    cf_source* s = builder_slot(b);
    if ((s == NULL) || !cf_source_env(s, builder_dup(b, name), rank,
                                      builder_dup(b, prefix), environment)) {
        return CF_FALSE;
    }
    b->env = environment;
    ++b->nsources;
    return CF_TRUE;
}

cf_bool cf_builder_cli(cf_builder* b, const char* name, int rank, int argc,
                       char* const* argv) {
    cf_source* s = builder_slot(b);
    if ((s == NULL) || !cf_source_cli(s, builder_dup(b, name), rank, argc, argv)) {
        return CF_FALSE;
    }
    ++b->nsources;
    return CF_TRUE;
}

/* Include and import on for the source just added, as the options (or the
   double extension of its name) ask: nothing at all when neither is on. */
static void builder_include(cf_builder* b, const cf_file_source_options* o,
                            unsigned extensions) {
    const cf_source*         s;
    const cf_include_loader* loader = NULL;

    if ((b->nsources != 0u) && ((o->part != NULL) || (o->under != NULL))) {
        cfi_source_file_part(&b->sources[b->nsources - 1u], builder_dup(b, o->part),
                             builder_dup(b, o->under));
    }
    if (((extensions & (CF_EXT_INCLUDE | CF_EXT_IMPORT | CF_EXT_EXPR)) == 0u) ||
        (b->nsources == 0u)) {
        return;
    }
    s = &b->sources[b->nsources - 1u];
    if (o->loader != NULL) {
        /* Copied, as the names are: the program's struct may be gone when
           the configuration reloads. What its `ctx` points at is its own. */
        cf_include_loader* ld =
            (cf_include_loader*)cf_arena_calloc(b->arena, sizeof *ld);

        if (ld == NULL) {
            cf_error e = CF_ERROR_INIT;
            (void)cf_error_set(&e, CF_E_MEMORY, NULL, NULL,
                               "no room for an include loader");
            builder_fail(b, &e);
            return;
        }
        ld->size = sizeof *ld;
        ld->load = o->loader->load;
        ld->ctx  = o->loader->ctx;
        loader   = ld;
    }
    cfi_source_file_include(s, extensions, o->max_depth, builder_dup(b, o->root),
                            loader, o->expr_max_ops);
}

/* An overrides file is written back in its own format (D-128): one this
   build writes, by the format given or the file's name, and not a program's
   own format, which a derived configuration could not find again. The
   encoding is UTF-8: a writer does not recode. */
static cf_bool builder_overrides_ok(cf_builder* b, const char* path, const char* format,
                                    unsigned flags) {
    cf_error        e = CF_ERROR_INIT;
    const cf_codec* codec;

#if !CF_WITH_WRITEBACK
    (void)format;
    (void)flags;
    (void)codec;
#if !CF_WITH_EMIT
    (void)cf_error_set(&e, CF_E_CAPABILITY, NULL, path,
                       "'%s' cannot be an overrides file: writing a document needs "
                       "CF_WITH_EMIT, and this build was compiled without it",
                       (path != NULL) ? path : "");
#else
    (void)cf_error_set(&e, CF_E_CAPABILITY, NULL, path,
                       "'%s' cannot be an overrides file: this build needs "
                       "CF_WITH_WRITEBACK",
                       (path != NULL) ? path : "");
#endif
    builder_fail(b, &e);
    return CF_FALSE;
#else
    if (path == NULL) {
        return CF_TRUE; /* cf_source_file refuses it, as for any file */
    }
    codec = (format != NULL) ? cf_codec_by_name(format) : cf_codec_by_path(path);
    if (cf_codec_among(b->codecs, b->ncodecs, format, path) != NULL) {
        (void)cf_error_set(
            &e, CF_E_CAPABILITY, NULL, path,
            "'%s' cannot be an overrides file: a program's own format is "
            "not written back",
            path);
    } else if (codec == NULL) {
        (void)cf_error_set(
            &e, CF_E_CAPABILITY, NULL, path,
            "'%s' cannot be an overrides file: no format is called by its "
            "name",
            path);
    } else if ((codec->caps & CF_CODEC_WRITE) == 0) {
        (void)cf_error_set(&e, CF_E_CAPABILITY, NULL, path,
                           "'%s' cannot be an overrides file: '%s' can be read but not "
                           "written",
                           path, codec->name);
    } else if (((codec->caps & CF_CODEC_SCHEMA) == 0) && (codec->encoder == NULL)) {
        (void)cf_error_set(&e, CF_E_CAPABILITY, NULL, path,
                           "'%s' cannot be an overrides file: '%s' is written from a "
                           "whole document alone",
                           path, codec->name);
    } else if ((codec->caps & CF_CODEC_SCHEMA) != 0) {
        (void)cf_error_set(
            &e, CF_E_CAPABILITY, NULL, path,
            "'%s' cannot be an overrides file: '%s' is written only with "
            "its layout",
            path, codec->name);
    } else if ((flags & CF_ENCODING_MASK) != CF_ENCODING_UTF8) {
        (void)cf_error_set(
            &e, CF_E_CAPABILITY, NULL, path,
            "'%s' cannot be an overrides file: an overrides file is UTF-8", path);
    } else if ((flags & (unsigned)CF_FOLD_NAMES) != 0u) {
        (void)cf_error_set(&e, CF_E_CAPABILITY, NULL, path,
                           "'%s' cannot be an overrides file with CF_FOLD_NAMES: its "
                           "names are written back as they are",
                           path);
    } else {
        return CF_TRUE;
    }
    builder_fail(b, &e);
    return CF_FALSE;
#endif
}

static cf_bool builder_file(cf_builder* b, const char* name, int rank, const char* path,
                            const char* format, unsigned flags,
                            const cf_file_source_options* o, unsigned extensions) {
    cf_source*             s;
    void*                  st;
    const cf_codec*        own;
    const cf_codec* const* list;

    cf_bool ready = (b != NULL) ? CF_TRUE : CF_FALSE;

    if ((ready != CF_FALSE) && (o->writable != CF_FALSE)) {
        ready = builder_overrides_ok(b, path, format, flags);
        /* Whole-document writeback cannot keep a directive's origin
           or recreate its expression. Refuse this before reading. */
        if ((ready != CF_FALSE) &&
            ((extensions & (CF_EXT_INCLUDE | CF_EXT_IMPORT | CF_EXT_EXPR)) != 0u)) {
            cf_error e = CF_ERROR_INIT;
            ready =
                cf_error_set(&e, CF_E_CAPABILITY, NULL, path,
                             "an overrides file cannot use include, import or expr");
            builder_fail(b, &e);
        }
        if ((ready != CF_FALSE) && ((o->part != NULL) || (o->under != NULL))) {
            cf_error e = CF_ERROR_INIT;
            ready = cf_error_set(&e, CF_E_CAPABILITY, NULL, path,
                                 "an overrides file is read whole, with its own keys");
            builder_fail(b, &e);
        }
    }
    if (ready == CF_FALSE) {
        return CF_FALSE;
    }
    /* The program's own codec, by the name given or the file's: ahead
       of the built-in one, which is what registering it asks for. */
    own = cf_codec_among(b->codecs, b->ncodecs, format, path);
    if (own != NULL) {
        cf_bool ok = cf_builder_file_codec(b, name, rank, path, own, flags);
        if (ok != CF_FALSE) {
            cfi_source_file_attempts(&b->sources[b->nsources - 1u], o->read_attempts);
            builder_include(b, o, extensions);
            ok = builder_profiled(b, o->part);
        }
        return ok;
    }
    s = builder_slot_file(b, name, flags);
    if (s == NULL) {
        return CF_FALSE;
    }
    /* The file source keeps real state, so it comes from the arena
       rather than the inline union the simple sources use. */
    st = builder_source_state(b, cf_source_file_state_size(), path,
                              "no room for a file source");
    if (st == NULL) {
        return CF_FALSE;
    }
    if (!cf_source_file(s, builder_dup(b, name), rank, builder_dup(b, path),
                        builder_dup(b, format), flags, st,
                        cf_source_file_state_size())) {
        return CF_FALSE;
    }
    /* For a file the extension does not name: the content decides, the
       program's own codecs first. */
    if (!builder_codecs_copy(b, path, &list)) {
        return CF_FALSE;
    }
    cf_source_file_codecs(s, list, b->ncodecs);
    cf_source_file_unpackers(s, b->unpackers, b->nunpackers);
    if (o->writable != CF_FALSE) {
        cfi_write_how* how;

        (void)cf_source_file_overrides(s); /* a file source: never refused */
        how = cfi_file_write_how(s);
        if (how != NULL) {
            how->lock     = o->lock;
            how->wait_ms  = o->wait_ms;
            how->attempts = o->write_attempts;
        }
    }
    cfi_source_file_attempts(s, o->read_attempts);
    ++b->nsources;
    builder_include(b, o, extensions);
    return (o->writable != CF_FALSE) ? CF_TRUE : builder_profiled(b, o->part);
}

cf_bool cf_builder_file(cf_builder* b, const char* name, int rank, const char* path,
                        const char* format, unsigned flags) {
    cf_file_source_options o;

    cf_file_source_options_init(&o);
    return builder_file(b, name, rank, path, format, flags, &o,
                        builder_is_cfx(b, path, flags) ? (CF_EXT_REF | CF_EXT_INCLUDE |
                                                          CF_EXT_IMPORT | CF_EXT_EXPR)
                                                       : CF_EXT_REF);
}

/* The options a caller's struct holds, member by member as far as its size
   reaches (D-51), over the defaults. */
static cf_bool builder_options(cf_builder* b, const char* path,
                               const cf_file_source_options* in,
                               cf_file_source_options*       use) {
    cf_error e = CF_ERROR_INIT;

    cf_file_source_options_init(use);
    if (in == NULL) {
        return CF_TRUE;
    }
    if (in->size < offsetof(cf_file_source_options, flags)) {
        (void)cf_error_set(&e, CF_E_DEFINITION, NULL, path,
                           "the file source options have no size: set it with "
                           "cf_file_source_options_init (D-51)");
        builder_fail(b, &e);
        return CF_FALSE;
    }
    use->format = in->format;
    if (in->size >= offsetof(cf_file_source_options, extensions)) {
        use->flags = in->flags;
    }
    if (in->size >= offsetof(cf_file_source_options, max_depth)) {
        use->extensions = in->extensions;
    }
    if (in->size >= offsetof(cf_file_source_options, root)) {
        use->max_depth = in->max_depth;
    }
    if (in->size >= offsetof(cf_file_source_options, loader)) {
        use->root = in->root;
    }
    if (in->size >= offsetof(cf_file_source_options, expr_max_ops)) {
        use->loader = in->loader;
    }
    if (in->size >= offsetof(cf_file_source_options, writable)) {
        use->expr_max_ops = in->expr_max_ops;
    }
    if (in->size >= offsetof(cf_file_source_options, writable) + sizeof in->writable) {
        use->writable = in->writable;
    }
    if (in->size >= offsetof(cf_file_source_options, wait_ms)) {
        use->lock = in->lock;
    }
    if (in->size >= offsetof(cf_file_source_options, write_attempts)) {
        use->wait_ms = in->wait_ms;
    }
    if (in->size >= offsetof(cf_file_source_options, read_attempts)) {
        use->write_attempts = in->write_attempts;
    }
    if (in->size >=
        offsetof(cf_file_source_options, read_attempts) + sizeof in->read_attempts) {
        use->read_attempts = in->read_attempts;
    }
    if (in->size >= offsetof(cf_file_source_options, under)) {
        use->part = in->part;
    }
    if (in->size >= offsetof(cf_file_source_options, under) + sizeof in->under) {
        use->under = in->under;
    }
    if ((use->extensions & CF_EXT_REF) == 0u) {
        (void)cf_error_set(&e, CF_E_CAPABILITY, NULL, path,
                           "extensions: references cannot be turned off yet");
    } else if ((use->extensions & ~(unsigned)(CF_EXT_REF | CF_EXT_INCLUDE |
                                              CF_EXT_IMPORT | CF_EXT_EXPR)) != 0u) {
        (void)cf_error_set(
            &e, CF_E_DEFINITION, NULL, path,
            "extensions 0x%x are not extensions this library knows: ref, "
            "include, import, expr",
            use->extensions &
                ~(unsigned)(CF_EXT_REF | CF_EXT_INCLUDE | CF_EXT_IMPORT | CF_EXT_EXPR));
    } else if ((use->loader != NULL) &&
               (use->loader->size < offsetof(cf_include_loader, ctx) ||
                (use->loader->load == NULL))) {
        (void)cf_error_set(
            &e, CF_E_DEFINITION, NULL, path,
            "the include loader has no size or no load function: its first "
            "member is sizeof(cf_include_loader) (D-51)");
    } else if ((use->lock != NULL) &&
               ((use->lock->take == NULL) || (use->lock->give == NULL))) {
        (void)cf_error_set(
            &e, CF_E_DEFINITION, NULL, path,
            "the lock cannot be taken and given back: a cf_locker has both "
            "functions");
    } else if ((use->part != NULL) && !builder_part_ok(use->part)) {
        (void)cf_error_set(&e, CF_E_DEFINITION, NULL, path,
                           "'%s' is not the names of tables with a dot between them, "
                           "%u at most",
                           use->part, (unsigned)CF_FLATTEN_MAX_DEPTH);
#if !CF_WITH_INCLUDE
    } else if (use->part != NULL) {
        (void)cf_error_set(&e, CF_E_CAPABILITY, NULL, path,
                           "a part of '%s' is asked for, and this build was compiled "
                           "without CF_WITH_INCLUDE",
                           path);
#endif
    } else if ((use->under != NULL) && !cf_key_valid(use->under, strlen(use->under))) {
        (void)cf_error_set(&e, CF_E_KEY, NULL, path, "'%s' is not a valid key",
                           use->under);
    } else {
        return CF_TRUE;
    }
    builder_fail(b, &e);
    return CF_FALSE;
}

cf_bool cf_builder_file_with(cf_builder* b, const char* name, int rank,
                             const char* path, const cf_file_source_options* o) {
    cf_file_source_options use;

    if (b == NULL) {
        return CF_FALSE;
    }
    if (!builder_options(b, path, o, &use)) {
        return CF_FALSE;
    }
    if (builder_is_cfx(b, path, use.flags) != CF_FALSE) {
        use.extensions |= CF_EXT_INCLUDE | CF_EXT_IMPORT | CF_EXT_EXPR;
    }
    return builder_file(b, name, rank, path, use.format, use.flags, &use,
                        use.extensions);
}

cf_bool cf_builder_file_by(cf_builder* b, const char* name, int rank, const char* key,
                           const char* pattern, const cf_file_source_options* o) {
    cf_error        e      = CF_ERROR_INIT;
    config_choice*  choice = NULL;
    config_choice** end;
    const char*     star = (pattern != NULL) ? strchr(pattern, '*') : NULL;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if ((key == NULL) || !cf_key_valid(key, strlen(key))) {
        (void)cf_error_set(&e, CF_E_KEY, NULL, pattern, "'%s' is not a valid key",
                           (key != NULL) ? key : "");
    } else if ((star == NULL) || (strchr(star + 1, '*') != NULL)) {
        (void)cf_error_set(&e, CF_E_DEFINITION, NULL, pattern,
                           "'%s' has not one `*`, where the value of '%s' goes",
                           (pattern != NULL) ? pattern : "", key);
    } else if ((o != NULL) &&
               (o->size >=
                (offsetof(cf_file_source_options, writable) + sizeof o->writable)) &&
               (o->writable != CF_FALSE)) {
        (void)cf_error_set(&e, CF_E_CAPABILITY, NULL, pattern,
                           "'%s' cannot be written to: a value chooses it", pattern);
    } else {
        choice = (config_choice*)cf_arena_calloc(b->arena, sizeof *choice);
        if (choice != NULL) {
            choice->key     = cf_arena_dup(b->arena, key, strlen(key));
            choice->pattern = cf_arena_dup(b->arena, pattern, strlen(pattern));
        }
        if ((choice == NULL) || (choice->key == NULL) || (choice->pattern == NULL)) {
            (void)cf_error_set(&e, CF_E_MEMORY, NULL, NULL,
                               "no room for a chosen file");
            choice = NULL;
        }
    }
    if (choice == NULL) {
        builder_fail(b, &e);
        return CF_FALSE;
    }
    if (!cf_builder_file_with(b, (name != NULL) ? name : key, rank, pattern, o)) {
        return CF_FALSE;
    }
    choice->source = b->nsources - 1u;
    for (end = &b->choices; *end != NULL; end = &(*end)->next) {
        /* to the last one */
    }
    *end = choice;
    return CF_TRUE;
}

cf_bool cf_builder_overrides(cf_builder* b, const char* name, int rank,
                             const char* path) {
    cf_file_source_options o;

    cf_file_source_options_init(&o);
    o.flags    = CF_OPTIONAL;
    o.writable = CF_TRUE;
    return cf_builder_file_with(b, name, rank, path, &o);
}

/* A document as a source: the `n` bytes given, or - with `variable` - the
   value of that environment variable at every load. One path for both, so
   the format is chosen in one way. */
static cf_bool builder_document(cf_builder* b, const char* name, int rank,
                                const char* bytes, size_t n, const char* variable,
                                const char* format, unsigned flags) {
    cf_source*             s = (variable != NULL) ? builder_slot_text(b, name, flags)
                                                  : builder_slot_file(b, name, flags);
    void*                  st;
    const char*            copy;
    const cf_codec* const* list;
    cf_bool                ok;
    /* One error for every refusal below: a cf_error a block would put
       three on the frame, past the stack budget. */
    cf_error e = CF_ERROR_INIT;

    if (s == NULL) {
        return CF_FALSE;
    }
    if ((variable != NULL) &&
        ((variable[0] == '\0') || (strchr(variable, '=') != NULL))) {
        (void)cf_error_set(&e, CF_E_SOURCE, NULL, name,
                           "'%s' is not the name of an environment variable", variable);
        builder_fail(b, &e);
        return CF_FALSE;
    }
    if (((variable == NULL) && (name == NULL)) || ((bytes == NULL) && (n > 0u))) {
        (void)cf_error_set(&e, CF_E_SOURCE, NULL, name,
                           "a document needs a name, and bytes where it has a length");
        builder_fail(b, &e);
        return CF_FALSE;
    }
    /* Copied, like a name or a path: a buffer the program frees after the
       call is never read, and the configuration reads the document again
       on every reload. */
    copy = (n > 0u) ? cf_arena_dup(b->arena, bytes, n) : NULL;
    st   = cf_arena_calloc(b->arena, cf_source_file_state_size());
    if (((n > 0u) && (copy == NULL)) || (st == NULL)) {
        (void)cf_error_set(&e, CF_E_MEMORY, NULL, name, "no room for the document '%s'",
                           (name != NULL) ? name : variable);
        builder_fail(b, &e);
        return CF_FALSE;
    }
    if (variable != NULL) {
        ok = cf_source_env_document(s, builder_dup(b, name), rank,
                                    builder_dup(b, variable), builder_dup(b, format),
                                    flags, st, cf_source_file_state_size());
    } else {
        ok = cf_source_document(s, builder_dup(b, name), rank,
                                (copy != NULL) ? copy : "", n, builder_dup(b, format),
                                flags, st, cf_source_file_state_size());
    }
    if (!ok || !builder_codecs_copy(b, (name != NULL) ? name : variable, &list)) {
        return CF_FALSE;
    }
    cf_source_file_codecs(s, list, b->ncodecs);
    cf_source_file_unpackers(s, b->unpackers, b->nunpackers);
    ++b->nsources;
    if ((variable == NULL) && builder_is_cfx(b, name, flags)) {
        /* app.cfx.toml as a name: include and import on, with no directory
           to include from unless the program's loader serves them. */
        cf_file_source_options o;

        cf_file_source_options_init(&o);
        builder_include(b, &o,
                        CF_EXT_REF | CF_EXT_INCLUDE | CF_EXT_IMPORT | CF_EXT_EXPR);
    }
    return builder_profiled(b, NULL);
}

cf_bool cf_builder_document(cf_builder* b, const char* name, int rank,
                            const char* bytes, size_t n, const char* format,
                            unsigned flags) {
    return builder_document(b, name, rank, bytes, n, NULL, format, flags);
}

cf_bool cf_builder_env_document(cf_builder* b, const char* name, int rank,
                                const char* variable, const char* format,
                                unsigned flags) {
    return builder_document(b, name, rank, NULL, 0, (variable != NULL) ? variable : "",
                            format, flags);
}

cf_bool cf_builder_file_codec(cf_builder* b, const char* name, int rank,
                              const char* path, const struct cf_codec* codec,
                              unsigned flags) {
    cf_source* s = builder_slot_file(b, name, flags);
    void*      st;

    if (s == NULL) {
        return CF_FALSE;
    }
    if ((codec == NULL) || (codec->size < CODEC_SIZE_1_0)) {
        cf_error e = CF_ERROR_INIT;
        (void)cf_error_set(&e, CF_E_SOURCE, NULL, path,
                           (codec == NULL)
                               ? "no codec given for '%s'"
                               : "the codec for '%s' has no size: its first member is "
                                 "sizeof(cf_codec) (D-51)",
                           path);
        builder_fail(b, &e);
        return CF_FALSE;
    }
    st = builder_source_state(b, cf_source_file_state_size(), path,
                              "no room for a file source");
    if (st == NULL) {
        return CF_FALSE;
    }
    if (!cf_source_file_codec(s, builder_dup(b, name), rank, builder_dup(b, path),
                              codec, flags, st, cf_source_file_state_size())) {
        return CF_FALSE;
    }
    cf_source_file_unpackers(s, b->unpackers, b->nunpackers);
    ++b->nsources;
    return builder_profiled(b, NULL);
}

cf_bool cf_builder_dotenv(cf_builder* b, const char* name, int rank, const char* path,
                          const char* prefix, unsigned flags) {
    cf_source* s = builder_slot_text(b, name, flags);
    void*      st;

    if (s == NULL) {
        return CF_FALSE;
    }
    st = builder_source_state(b, cf_source_dotenv_state_size(), path,
                              "no room for a .env source");
    if (st == NULL) {
        return CF_FALSE;
    }
    if (!cf_source_dotenv(s, builder_dup(b, name), rank, builder_dup(b, path),
                          builder_dup(b, prefix), flags, st,
                          cf_source_dotenv_state_size())) {
        return CF_FALSE;
    }
    ++b->nsources;
    return CF_TRUE;
}

cf_bool cf_builder_secrets(cf_builder* b, const char* name, int rank, const char* path,
                           const char* prefix, unsigned flags) {
    cf_source* s = builder_slot_mask(b, name, flags, (unsigned)CF_DIR_SOURCE_FLAGS);
    void*      st;

    if (s == NULL) {
        return CF_FALSE;
    }
    st = builder_source_state(b, cf_source_secrets_state_size(), path,
                              "no room for a secrets source");
    if (st == NULL) {
        return CF_FALSE;
    }
    if (!cf_source_secrets(s, builder_dup(b, name), rank, builder_dup(b, path),
                           builder_dup(b, prefix), flags, st,
                           cf_source_secrets_state_size())) {
        return CF_FALSE;
    }
    ++b->nsources;
    return CF_TRUE;
}

cf_bool cf_builder_credentials(cf_builder* b, const char* name, int rank,
                               const char* prefix, unsigned flags) {
    cf_source* s = builder_slot_mask(b, name, flags, (unsigned)CF_DIR_SOURCE_FLAGS);
    void*      st;

    if (s == NULL) {
        return CF_FALSE;
    }
    st = builder_source_state(b, cf_source_secrets_state_size(), name,
                              "no room for a credentials source");
    if (st == NULL) {
        return CF_FALSE;
    }
    if (!cfi_source_credentials(s, builder_dup(b, name), rank, builder_dup(b, prefix),
                                flags, st, cf_source_secrets_state_size())) {
        return CF_FALSE;
    }
    ++b->nsources;
    return CF_TRUE;
}

cf_bool cf_builder_registry(cf_builder* b, const char* name, int rank, const char* root,
                            unsigned flags) {
    cf_source* s = builder_slot_flags(b, name, flags);
    void*      st;

    if (s == NULL) {
        return CF_FALSE;
    }
    st = builder_source_state(b, cf_source_registry_state_size(), root,
                              "no room for a registry source");
    if (st == NULL) {
        return CF_FALSE;
    }
    if (!cf_source_registry(s, builder_dup(b, name), rank, builder_dup(b, root), flags,
                            st, cf_source_registry_state_size())) {
        return CF_FALSE;
    }
    ++b->nsources;
    return CF_TRUE;
}

cf_bool cf_builder_preferences(cf_builder* b, const char* name, int rank,
                               const char* domain, unsigned flags) {
    cf_source* s = builder_slot_flags(b, name, flags);
    void*      st;

    if (s == NULL) {
        return CF_FALSE;
    }
    st = builder_source_state(b, cfi_source_preferences_state_size(), domain,
                              "no room for a user defaults source");
    if (st == NULL) {
        return CF_FALSE;
    }
    if (!cfi_source_preferences(s, builder_dup(b, name), rank, builder_dup(b, domain),
                                flags, st, cfi_source_preferences_state_size())) {
        return CF_FALSE;
    }
    ++b->nsources;
    return CF_TRUE;
}

cf_bool cf_builder_store(cf_builder* b, const char* name, int rank, const char* path,
                         unsigned flags) {
    cf_source* s = builder_slot_flags(b, name, flags);
    void*      st;

    if (s == NULL) {
        return CF_FALSE;
    }
    st = builder_source_state(b, cf_source_store_state_size(), path,
                              "no room for a store source");
    if (st == NULL) {
        return CF_FALSE;
    }
    if (!cf_source_store(s, builder_dup(b, name), rank, builder_dup(b, path), flags, st,
                         cf_source_store_state_size())) {
        return CF_FALSE;
    }
    ++b->nsources;
    return CF_TRUE;
}

cf_bool cf_builder_dir(cf_builder* b, const char* name, int rank, const char* path,
                       const char* format, unsigned flags) {
    static const char dir_contradict[] =
        "'%s': CF_TRUSTED_DIR and CF_ANY_WRITER contradict each other";
    const unsigned         both = (unsigned)CF_TRUSTED_DIR | (unsigned)CF_ANY_WRITER;
    cf_source*             s;
    void*                  st;
    const cf_codec* const* own = NULL;

    s = builder_slot_mask(b, name, flags, CF_DROPIN_SOURCE_FLAGS);
    if (s == NULL) {
        return CF_FALSE;
    }
    if ((flags & both) == both) {
        cf_error e = CF_ERROR_INIT;
        (void)cf_error_set(&e, CF_E_POLICY, NULL, name, dir_contradict,
                           (name != NULL) ? name : "");
        builder_fail(b, &e);
        return CF_FALSE;
    }
    st = builder_source_state(b, cf_source_dir_state_size(), path,
                              "no room for a directory source");
    if (st == NULL) {
        return CF_FALSE;
    }
    if (!cf_source_dir(s, builder_dup(b, name), rank, builder_dup(b, path),
                       builder_dup(b, format), flags, st, cf_source_dir_state_size())) {
        return CF_FALSE;
    }
    if (!builder_codecs_copy(b, path, &own)) {
        return CF_FALSE;
    }
    if (own != NULL) {
        cf_source_dir_codecs(s, own, b->ncodecs);
    }
    cf_source_dir_unpackers(s, b->unpackers, b->nunpackers);
    ++b->nsources;
    return builder_profiled(b, NULL);
}

/* A codec a builder can take: 1.0's size at least, a name, and reading
   or writing, each with what it needs. */
static cf_bool builder_codec_ok(const cf_codec* codec) {
    if ((codec == NULL) || (codec->size < CODEC_SIZE_1_0)) {
        return CF_FALSE;
    }
    if ((codec->name == NULL) || (codec->name[0] == '\0')) {
        return CF_FALSE;
    }
    if ((codec->caps & (CF_CODEC_READ | CF_CODEC_WRITE)) == 0u) {
        return CF_FALSE;
    }
    if (((codec->caps & CF_CODEC_READ) != 0u) && !cf_codec_can_read(codec)) {
        return CF_FALSE;
    }
    if (((codec->caps & CF_CODEC_WRITE) != 0u) && (codec->encoder == NULL) &&
        !cfi_codec_has_tree(codec)) {
        return CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool cf_builder_codec(cf_builder* b, const struct cf_codec* codec) {
    cf_error e = CF_ERROR_INIT;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (!builder_codec_ok(codec)) {
        (void)cf_error_set(
            &e, CF_E_SOURCE, NULL, NULL,
            "a codec needs its size, a name, and a way to read or to write "
            "(D-68)");
    } else if (cf_codec_among(b->codecs, b->ncodecs, codec->name, NULL) != NULL) {
        (void)cf_error_set(&e, CF_E_SOURCE, NULL, codec->name,
                           "this builder already has a codec called '%s'", codec->name);
    } else if (b->ncodecs >= CF_BUILDER_CODECS) {
        (void)cf_error_set(&e, CF_E_CAPABILITY, NULL, codec->name,
                           "a builder takes %d codecs of its own", CF_BUILDER_CODECS);
    } else {
        b->codecs[b->ncodecs++] = codec;
        return CF_TRUE;
    }
    builder_fail(b, &e);
    return CF_FALSE;
}

cf_bool cf_builder_unpacker(cf_builder* b, const struct cf_unpacker* u) {
    cf_error e = CF_ERROR_INIT;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
#if CF_WITH_COMPRESS
    /* The one-call form, or the streaming one where the struct reaches it. */
    if (u == NULL || u->size < offsetof(cf_unpacker, open) || u->name == NULL ||
        u->name[0] == '\0' ||
        (u->unpack == NULL && (u->size < sizeof *u || u->open == NULL))) {
        (void)cf_error_set(&e, CF_E_SOURCE, NULL, NULL,
                           "an unpacker needs its size, a name and a way to unpack "
                           "(D-200)");
    } else {
        size_t i = 0;

        while (i < b->nunpackers && strcmp(b->unpackers[i]->name, u->name) != 0) {
            ++i;
        }
        if (i < b->nunpackers) {
            (void)cf_error_set(&e, CF_E_SOURCE, NULL, u->name,
                               "this builder already has an unpacker called '%s'",
                               u->name);
        } else if (builder_unpackers_add(b, u)) {
            return CF_TRUE;
        } else {
            (void)cf_error_set(&e, CF_E_MEMORY, NULL, u->name,
                               "no room for the unpacker '%s'", u->name);
        }
    }
#else
    (void)u;
    (void)cf_error_set(&e, CF_E_CAPABILITY, NULL, NULL,
                       "an unpacker needs CF_WITH_COMPRESS, and this build was "
                       "compiled without it");
#endif
    builder_fail(b, &e);
    return CF_FALSE;
}

const struct cf_codec* cf_config_codec(const cf_config* c, const char* format) {
    const cf_codec* own;

    if (format == NULL) {
        return NULL;
    }
    own = (c != NULL) ? cf_codec_among(c->codecs, c->ncodecs, format, NULL) : NULL;
    return (own != NULL) ? own : cf_codec_by_name(format);
}

cf_bool cf_builder_replay(cf_builder* b, const char* name, int rank, const char* path,
                          unsigned flags) {
    cf_source* s = builder_slot_flags(b, name, flags);
    void*      st;

    if (s == NULL) {
        return CF_FALSE;
    }
    st = builder_source_state(b, cf_source_replay_state_size(), path,
                              "no room for a replay source");
    if (st == NULL) {
        return CF_FALSE;
    }
    if (!cf_source_replay(s, builder_dup(b, name), rank, builder_dup(b, path), flags,
                          st, cf_source_replay_state_size())) {
        return CF_FALSE;
    }
    ++b->nsources;
    return CF_TRUE;
}

cf_bool cf_builder_source(cf_builder* b, const cf_source* src) {
    cf_source* slot = builder_slot(b);

    if ((slot == NULL) || (src == NULL) || (src->vt == NULL)) {
        return CF_FALSE;
    }
    if (src->vt->size < CF_SOURCE_VTABLE_SIZE_1_0) {
        cf_error e = CF_ERROR_INIT;
        (void)cf_error_set(&e, CF_E_SOURCE, NULL, src->name,
                           "source '%s' has a table with no size: its first member is "
                           "sizeof(cf_source_vtable) (D-51)",
                           (src->name != NULL) ? src->name : "?");
        builder_fail(b, &e);
        return CF_FALSE;
    }
    /* 1.0's members one by one, never the struct whole: a later 1.x
       that adds one would read past a 1.0 caller's (D-51). */
    (void)memset(slot, 0, sizeof *slot);
    slot->vt   = src->vt;
    slot->name = builder_dup(b, src->name);
    slot->rank = src->rank;
    slot->ext  = src->ext;
    slot->ref  = src->ref;
    slot->u    = src->u;
    ++b->nsources;
    return CF_TRUE;
}

cf_bool cf_builder_relation(cf_builder* b, cf_relation kind, const char* key,
                            const char* const* others, size_t n, const char* value,
                            cf_error* err) {
    cf_error e  = CF_ERROR_INIT;
    cf_bool  ok = CF_FALSE;

    if ((b != NULL) && b->failed) {
        cf_error_copy(err, &b->pending);
    } else if (b != NULL) {
        ok = cfi_defset_relation(&b->defs, kind, key, others, n, value, &e);
        if (ok == CF_FALSE) {
            cf_error_copy(err, &e);
            builder_fail(b, &e);
        }
    } else {
        (void)cf_error_set(err, CF_E_DEFINITION, NULL, NULL, "no builder to relate in");
    }
    return ok;
}

cf_bool cf_builder_pattern_budget(cf_builder* b, unsigned long steps) {
    if (b == NULL) {
        return CF_FALSE;
    }
    b->defs.pattern_steps = steps;
    return CF_TRUE;
}

cf_bool cf_builder_open(cf_builder* b, const char* prefix) {
    cf_error e = CF_ERROR_INIT;

    if (b == NULL) {
        return CF_FALSE;
    }
    if (!cf_defset_open(&b->defs, prefix, &e)) {
        builder_fail(b, &e);
        return CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool cf_builder_alias(cf_builder* b, const char* key, const char* name) {
    cf_error e = CF_ERROR_INIT;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (!cfi_defset_alias(&b->defs, key, name, &e)) {
        builder_fail(b, &e);
        return CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool cf_builder_argument(cf_builder* b, const char* key) {
    cf_error e = CF_ERROR_INIT;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (!cfi_defset_argument(&b->defs, key, 0u, &e)) {
        builder_fail(b, &e);
        return CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool cf_builder_env_name(cf_builder* b, const char* key, const char* name) {
    cf_error e = CF_ERROR_INIT;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (!cfi_defset_env_name(&b->defs, key, name, &e)) {
        builder_fail(b, &e);
        return CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool cf_builder_describe(cf_builder* b, const char* table, const char* text) {
    cf_error e = CF_ERROR_INIT;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (!cfi_defset_describe(&b->defs, table, text, &e)) {
        builder_fail(b, &e);
        return CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool cf_builder_limits(cf_builder* b, const cf_limit_options* o) {
    cf_limit_options        defaults;
    const cf_limit_options* use;
    cf_error                e  = CF_ERROR_INIT;
    cf_bool                 ok = CF_FALSE;

    cf_limit_options_init(&defaults);
    use = (o != NULL) ? o : &defaults;
    if ((b != NULL) && (use->size >= (offsetof(cf_limit_options, max_open_prefixes) +
                                      sizeof(size_t)))) {
        const size_t limit = use->max_open_prefixes;

        if ((limit != 0u) && (b->defs.open_count > limit)) {
            (void)cf_error_set(&e, CF_E_DEFINITION, NULL, NULL,
                               "more than %zu open prefixes", limit);
            builder_fail(b, &e);
        } else {
            b->defs.open_limit = limit;
            ok                 = CF_TRUE;
        }
    }
    return ok;
}

cf_bool cf_builder_document_limits(cf_builder* b, size_t max_depth,
                                   size_t max_decode_bytes) {
    if ((b == NULL) || (max_depth > (size_t)CF_DEPTH_CEILING)) {
        return CF_FALSE;
    }
    b->document_depth  = max_depth;
    b->document_budget = max_decode_bytes;
    return CF_TRUE;
}

cf_bool cf_builder_document_write_depth(cf_builder* b, size_t max_depth) {
    if ((b == NULL) || (max_depth > (size_t)CF_DEPTH_CEILING)) {
        return CF_FALSE;
    }
    b->document_write_depth = max_depth;
    return CF_TRUE;
}

void cf_limit_options_init(cf_limit_options* o) {
    if (o != NULL) {
        (void)memset(o, 0, sizeof *o);
        o->size              = sizeof(cf_limit_options);
        o->max_open_prefixes = (size_t)CF_MAX_OPEN_PREFIXES;
    }
}

cf_bool cf_builder_schema(cf_builder* b, const char* text, size_t n, const char* name) {
    cf_error e = CF_ERROR_INIT;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (!cf_defset_schema(&b->defs, text, n, name, &e)) {
        builder_fail(b, &e);
        return CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool cf_builder_schema_file(cf_builder* b, const char* path) {
    cf_error e = CF_ERROR_INIT;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (!cf_defset_schema_file(&b->defs, path, &e)) {
        builder_fail(b, &e);
        return CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool cf_builder_define(cf_builder* b, const cf_def* d) {

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (!cf_define(&b->defs, d, &b->pending)) {
        b->failed = CF_TRUE;
        return CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool cf_builder_bool(cf_builder* b, const char* key, cf_bool dflt, unsigned flags) {
    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (!cf_def_bool(&b->defs, key, dflt, flags, &b->pending)) {
        b->failed = CF_TRUE;
        return CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool cf_builder_int(cf_builder* b, const char* key, cf_i64 dflt, cf_i64 min,
                       cf_i64 max, unsigned flags) {
    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (!cf_def_int(&b->defs, key, dflt, min, max, flags, &b->pending)) {
        b->failed = CF_TRUE;
        return CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool cf_builder_text(cf_builder* b, const char* key, const char* dflt,
                        unsigned flags) {
    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (!cf_def_text(&b->defs, key, dflt, flags, &b->pending)) {
        b->failed = CF_TRUE;
        return CF_FALSE;
    }
    return CF_TRUE;
}

#if CF_WITH_REAL
cf_bool cf_builder_real(cf_builder* b, const char* key, double dflt, double min,
                        double max, unsigned flags) {
    if (b == NULL || b->failed) {
        return CF_FALSE;
    }
    if (!cf_def_real(&b->defs, key, dflt, min, max, flags, &b->pending)) {
        b->failed = CF_TRUE;
        return CF_FALSE;
    }
    return CF_TRUE;
}
#endif

/* The type the default's text reads as, tried from the narrowest:
   "true" a bool, "8080" an int, "0.5" a real, anything else text. */
static cf_type key_infer(const char* s, size_t n) {
    cf_value v;
    if (cf_value_from_text(CF_TYPE_BOOL, s, n, &v) != CF_FALSE) {
        return CF_TYPE_BOOL;
    }
    if (cf_value_from_text(CF_TYPE_INT, s, n, &v) != CF_FALSE) {
        return CF_TYPE_INT;
    }
#if CF_WITH_REAL
    if (cf_value_from_text(CF_TYPE_REAL, s, n, &v)) {
        return CF_TYPE_REAL;
    }
#endif
    return CF_TYPE_TEXT;
}

/* A bound, read as the key's type, into the definition's range. */
static cf_bool key_bound(cf_def* d, const char* s, cf_bool upper) {
    cf_value v;
    if (s == NULL) {
        return CF_TRUE;
    }
    if (!cf_value_from_text(d->type, s, strlen(s), &v)) {
        return CF_FALSE;
    }
    d->has_range = CF_TRUE;
    if (d->type == CF_TYPE_INT) {
        *(upper ? &d->imax : &d->imin) = v.u.i;
        return CF_TRUE;
    }
#if CF_WITH_REAL
    if (d->type == CF_TYPE_REAL) {
        *(upper ? &d->rmax : &d->rmin) = v.u.r;
        return CF_TRUE;
    }
#endif
    return CF_FALSE;
}

cf_bool cf_builder_key(cf_builder* b, const char* key, cf_type type, const char* dflt,
                       const char* min, const char* max, unsigned flags) {
    cf_error e = CF_ERROR_INIT;
    cf_def   d;
    size_t   n;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (key == NULL) {
        key = "";
    }
    n = (dflt != NULL) ? strlen(dflt) : 0;
    if (type == CF_TYPE_NULL) {
        if (dflt == NULL) {
            (void)cf_error_set(&e, CF_E_DEFINITION, key, NULL,
                               "'%s' has neither a type nor a default", key);
            builder_fail(b, &e);
            return CF_FALSE;
        }
        type = key_infer(dflt, n);
    }
    cf_def_init(&d, type, key);
    d.flags = flags;
    if ((dflt != NULL) && ((flags & CF_REQUIRED) == 0u)) {
        if (!cf_value_from_text(type, dflt, n, &d.default_value)) {
            (void)cf_error_set(&e, CF_E_DEFINITION, key, NULL,
                               "the default of '%s', '%s', is not a %s", key, dflt,
                               cf_type_name(type));
            builder_fail(b, &e);
            return CF_FALSE;
        }
        d.has_default = CF_TRUE;
    }
    if (((min != NULL) != (max != NULL)) || !key_bound(&d, min, CF_FALSE) ||
        !key_bound(&d, max, CF_TRUE)) {
        (void)cf_error_set(&e, CF_E_DEFINITION, key, NULL,
                           "the range of '%s' is not two bounds of its type, %s", key,
                           cf_type_name(type));
        builder_fail(b, &e);
        return CF_FALSE;
    }
    if (!cf_define(&b->defs, &d, &e)) {
        builder_fail(b, &e);
        return CF_FALSE;
    }
    return CF_TRUE;
}

void cf_builder_unknown(cf_builder* b, cf_unknown_policy policy) {
    if (b != NULL) {
        b->unknown = policy;
    }
}

void cf_builder_on_invalid(cf_builder* b, cf_on_invalid mode) {
    if ((b != NULL) && ((mode == CF_INVALID_STRICT) || (mode == CF_INVALID_FALLBACK))) {
        size_t i;

        for (i = 0; i < b->defs.count; ++i) {
            b->defs.defs[i].on_invalid = mode;
        }
    }
}

void cf_builder_track_reads(cf_builder* b) {
    if (b != NULL) {
        b->track_reads = CF_TRUE;
    }
}

void cf_number_options_init(cf_number_options* o) {
    if (o != NULL) {
        (void)memset(o, 0, sizeof *o);
        o->size      = sizeof(cf_number_options);
        o->keep_text = CF_FALSE;
        o->underflow = CF_UNDERFLOW_ZERO;
        o->nonfinite = CF_NONFINITE_REFUSE;
        o->overflow  = CF_OVERFLOW_REFUSE;
    }
}

cf_bool cf_builder_numbers(cf_builder* b, const cf_number_options* o) {
    cf_error e        = CF_ERROR_INIT;
    int      overflow = CF_OVERFLOW_REFUSE;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if (o == NULL) {
        b->keep_numbers = CF_FALSE;
        b->numbers      = 0u;
        return CF_TRUE;
    }
    if (o->size < offsetof(cf_number_options, nonfinite) + sizeof(int)) {
        (void)cf_error_set(&e, CF_E_POLICY, NULL, NULL,
                           "number options of an unknown size");
        builder_fail(b, &e);
        return CF_FALSE;
    }
    if (o->size >= offsetof(cf_number_options, overflow) + sizeof o->overflow) {
        overflow = o->overflow;
    }
    if (((o->underflow != CF_UNDERFLOW_ZERO) &&
         (o->underflow != CF_UNDERFLOW_REFUSE)) ||
        ((o->nonfinite != CF_NONFINITE_REFUSE) &&
         (o->nonfinite != CF_NONFINITE_ACCEPT)) ||
        ((overflow != CF_OVERFLOW_REFUSE) && (overflow != CF_OVERFLOW_TEXT))) {
        (void)cf_error_set(&e, CF_E_POLICY, NULL, NULL,
                           "number options with a value that has no meaning");
        builder_fail(b, &e);
        return CF_FALSE;
    }
    b->keep_numbers = o->keep_text ? CF_TRUE : CF_FALSE;
    b->numbers      = 0u;
    if (o->underflow == CF_UNDERFLOW_REFUSE) {
        b->numbers |= CF_NUMBERS_NO_UNDERFLOW;
    }
    if (o->nonfinite == CF_NONFINITE_ACCEPT) {
        b->numbers |= CF_NUMBERS_NONFINITE;
    }
    if (overflow == CF_OVERFLOW_TEXT) {
        b->numbers |= CF_NUMBERS_TEXT;
    }
    return CF_TRUE;
}

void cf_builder_track_misreads(cf_builder* b) {
    if (b != NULL) {
        b->track_misreads = CF_TRUE;
    }
}

cf_bool cf_builder_digest_key(cf_builder* b, const unsigned char* key, size_t n) {
    cf_error       e = CF_ERROR_INIT;
    unsigned char* copy;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if ((key == NULL) || (n != 16u)) {
        (void)cf_error_set(&e, CF_E_POLICY, NULL, NULL,
                           "a digest key is 16 bytes, not %zu",
                           (key == NULL) ? (size_t)0 : n);
        builder_fail(b, &e);
        return CF_FALSE;
    }
    /* In the arena the configuration is built in, so cf_arena_free wipes
       the key with everything else. */
    copy = (unsigned char*)cf_arena_alloc(b->arena, 16);
    if (copy == NULL) {
        (void)cf_error_set(&e, CF_E_MEMORY, NULL, NULL, "no room for the digest key");
        builder_fail(b, &e);
        return CF_FALSE;
    }
    (void)memcpy(copy, key, 16);
    b->defs.digest_key = copy;
    return CF_TRUE;
}

static void builder_two_digests(cf_builder* b) {
    cf_error e = CF_ERROR_INIT;

    (void)cf_error_set(&e, CF_E_POLICY, NULL, NULL,
                       "a fingerprint has one kind: SHA-256 or the program's own "
                       "digest function, not both");
    builder_fail(b, &e);
}

cf_bool cf_builder_fingerprint(cf_builder* b, cf_fp_kind kind) {
    cf_error e  = CF_ERROR_INIT;
    cf_bool  ok = CF_FALSE;

    if ((b == NULL) || b->failed) {
        /* nothing to set */
    } else if ((kind != CF_FP_FNV1A) && (kind != CF_FP_SHA256)) {
        (void)cf_error_set(&e, CF_E_POLICY, NULL, NULL, "no fingerprint of kind %d",
                           (int)kind);
        builder_fail(b, &e);
    } else if ((kind == CF_FP_SHA256) && (b->defs.digest_fn != NULL)) {
        builder_two_digests(b);
    } else {
        b->defs.fp_kind = (int)kind;
        ok              = CF_TRUE;
    }
    return ok;
}

/* 1 to 16 of a-z, 0-9 and '-', and not the library's own. */
static cf_bool digest_name_valid(const char* name) {
    static const char* const ours[] = {"fnv1a", "sip24", "sha256"};
    size_t                   n      = 0u;
    size_t                   i;
    cf_bool                  ok = (name != NULL) ? CF_TRUE : CF_FALSE;

    while ((ok != CF_FALSE) && (name[n] != '\0')) {
        if ((n == 16u) ||
            (strchr("abcdefghijklmnopqrstuvwxyz0123456789-", name[n]) == NULL)) {
            ok = CF_FALSE;
        }
        ++n;
    }
    for (i = 0u; (ok != CF_FALSE) && (i < (sizeof(ours) / sizeof(ours[0]))); ++i) {
        if (strcmp(name, ours[i]) == 0) {
            ok = CF_FALSE;
        }
    }
    return ((ok != CF_FALSE) && (n != 0u)) ? CF_TRUE : CF_FALSE;
}

cf_bool cf_builder_decoder(cf_builder* b, const char* name, cf_decode_fn fn, void* user,
                           unsigned flags) {
    cf_error          e    = CF_ERROR_INIT;
    const char*       what = NULL;
    const cf_decoder* k;
    cf_decoder*       own;
    size_t            n;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    n = (name != NULL) ? strlen(name) : 0u;
    if ((n == 0u) || !cf_key_valid(name, n) || (memchr(name, '.', n) != NULL)) {
        what = "a decoder's name is as one segment of a key";
    } else if ((fn == NULL) || ((flags & ~(unsigned)CF_DECODES_PLAIN) != 0u)) {
        what = "a decoder needs its function, and has no flag but CF_DECODES_PLAIN";
    } else {
        for (k = b->defs.decoders; k != NULL; k = k->next) {
            if (strcmp(k->name, name) == 0) {
                what = "this builder already has a decoder of that name";
            }
        }
    }
    if (what != NULL) {
        (void)cf_error_set(&e, CF_E_POLICY, NULL, name, "%s", what);
        builder_fail(b, &e);
        return CF_FALSE;
    }
    own = (cf_decoder*)cf_arena_alloc(b->arena, sizeof *own);
    if (own != NULL) {
        own->name = cf_arena_dup(b->arena, name, n);
    }
    if ((own == NULL) || (own->name == NULL)) {
        (void)cf_error_set(&e, CF_E_MEMORY, NULL, NULL, "no room for a decoder");
        builder_fail(b, &e);
        return CF_FALSE;
    }
    own->fn          = fn;
    own->user        = user;
    own->flags       = flags;
    own->next        = b->defs.decoders;
    b->defs.decoders = own;
    return CF_TRUE;
}

cf_bool cf_builder_digest_fn(cf_builder* b, const cf_digest_fn* fn) {
    cf_error      e    = CF_ERROR_INIT;
    const char*   what = NULL;
    cf_digest_fn* copy = NULL;
    const char*   name = NULL;
    cf_bool       ok   = CF_FALSE;

    if ((b == NULL) || b->failed) {
        /* nothing to set */
    } else if (b->defs.fp_kind == (int)CF_FP_SHA256) {
        builder_two_digests(b);
    } else {
        if ((fn == NULL) || (fn->size != sizeof *fn)) {
            what = "a digest function of an unknown size";
        } else if (!digest_name_valid(fn->name)) {
            what = "a digest's name is 1 to 16 of a-z, 0-9 and '-', and none of "
                   "the library's own (fnv1a, sip24, sha256)";
        } else if ((fn->out_len < 8u) || (fn->out_len > (size_t)CFI_DIGEST_MAX)) {
            what = "a digest is 8 to 64 bytes long";
        } else if ((fn->init == NULL) || (fn->update == NULL) || (fn->final == NULL)) {
            what = "a digest function needs init, update and final";
        } else {
            copy = (cf_digest_fn*)cf_arena_alloc(b->arena, sizeof *copy);
            name = cf_arena_dup(b->arena, fn->name, strlen(fn->name));
        }
        if ((copy != NULL) && (name != NULL)) {
            *copy             = *fn;
            copy->name        = name;
            b->defs.digest_fn = copy;
            b->defs.fp_store  = cfi_defset_fingerprint_store;
            ok                = CF_TRUE;
        } else {
            (void)cf_error_set(
                &e, (what != NULL) ? CF_E_POLICY : CF_E_MEMORY, NULL, NULL, "%s",
                (what != NULL) ? what : "no room for the digest function");
            builder_fail(b, &e);
        }
    }
    return ok;
}

/* What the sizing mode lets the key space take (D-176): MANUAL the build's
   limits, SEMI and DYNAMIC a key up to the cap, none for DYNAMIC without
   one, and a value up to the cap. A cap below the build's own key limit
   leaves the build's: a mode never refuses what manual takes. */
static void config_ks_sizing(cf_keyspace* ks, const cf_defset* ds) {
    size_t cap;

    if (ds->sizing_mode == (int)CF_SIZING_MANUAL) {
        return;
    }
    cap = ds->sizing_cap;
    if (cap == 0u) {
        cfi_ks_limits(ks, (size_t)-1, 0);
    } else {
        cfi_ks_limits(
            ks, (cap > ((size_t)CF_KEY_MAX - 1u)) ? cap : ((size_t)CF_KEY_MAX - 1u),
            cap);
    }
}

void cf_sizing_options_init(cf_sizing_options* o) {
    if (o != NULL) {
        (void)memset(o, 0, sizeof *o);
        o->size = sizeof(cf_sizing_options);
        o->mode = CF_SIZING_MANUAL;
        o->cap  = 0;
    }
}

cf_bool cf_builder_sizing(cf_builder* b, const cf_sizing_options* o) {
    cf_error          e = CF_ERROR_INIT;
    cf_sizing_options want;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    cf_sizing_options_init(&want);
    if (o != NULL) {
        if (o->size < offsetof(cf_sizing_options, cap) + sizeof(size_t)) {
            (void)cf_error_set(&e, CF_E_POLICY, NULL, NULL,
                               "sizing options of an unknown size");
            builder_fail(b, &e);
            return CF_FALSE;
        }
        want.mode = o->mode;
        want.cap  = o->cap;
    }
    if ((unsigned)want.mode > (unsigned)CF_SIZING_DYNAMIC) {
        (void)cf_error_set(&e, CF_E_POLICY, NULL, NULL, "an unknown sizing mode");
        builder_fail(b, &e);
        return CF_FALSE;
    }
    if ((want.mode == CF_SIZING_SEMI) && (want.cap == 0u)) {
        (void)cf_error_set(&e, CF_E_POLICY, NULL, NULL,
                           "semi-dynamic sizing needs a cap");
        builder_fail(b, &e);
        return CF_FALSE;
    }
#if CF_FIXED_LIMITS
    if (want.mode != CF_SIZING_MANUAL) {
        cf_error_set(&e, CF_E_CAPABILITY, NULL, NULL,
                     "this build has fixed limits (profile minimal)");
        builder_fail(b, &e);
        return CF_FALSE;
    }
#endif
    b->defs.sizing_mode = (int)want.mode;
    b->defs.sizing_cap  = want.cap;
    return CF_TRUE;
}

cf_bool cf_config_sizing(const cf_config* c, cf_sizing_options* o) {
    if ((c == NULL) || (o == NULL) ||
        (o->size < offsetof(cf_sizing_options, cap) + sizeof(size_t))) {
        return CF_FALSE;
    }
    o->mode = (cf_sizing)c->defs.sizing_mode;
    o->cap  = c->defs.sizing_cap;
    return CF_TRUE;
}

void cf_error_options_init(cf_error_options* o) {
    if (o != NULL) {
        o->size    = sizeof *o;
        o->collect = CF_FALSE;
        o->handler = NULL;
        o->user    = NULL;
    }
}

static void    config_log_events(const cf_config* c, const cfi_errors* errors);
static cf_bool config_missed(const cf_config* c, const cf_builder* b, cf_bool failing,
                             cf_error* e);
static cf_bool config_ask(cf_config* c, const cf_builder* b);

cf_bool cf_builder_errors(cf_builder* b, const cf_error_options* o) {
    cf_bool ok = CF_FALSE;

    if ((b != NULL) && (o == NULL)) {
        b->errors = NULL;
        ok        = CF_TRUE;
    } else if ((b != NULL) &&
               (o->size >= (offsetof(cf_error_options, user) + sizeof(void*)))) {
        cfi_errors* s = b->errors;

        if (s == NULL) {
            s = (cfi_errors*)cf_arena_calloc(b->arena, sizeof *s);
        }
        if (s == NULL) {
            cf_error e = CF_ERROR_INIT;

            (void)cf_error_set(&e, CF_E_MEMORY, NULL, NULL,
                               "no room for the errors' options");
            builder_fail(b, &e);
        } else {
            s->collect    = o->collect;
            s->handler    = o->handler;
            s->user       = o->user;
            s->first.size = sizeof s->first;
            b->errors     = s;
            b->tell       = config_log_events;
            ok            = CF_TRUE;
        }
    } else {
        /* no builder, or options of another layout */
    }
    return ok;
}

void cf_builder_log(cf_builder* b, cf_log_fn fn, void* user, cf_log_level min) {
    if (b != NULL) {
        b->log      = fn;
        b->log_user = user;
        b->log_min  = min;
        b->tell     = config_log_events;
    }
}

void cfi_builder_expect_like(cf_builder* b, const cf_config* previous) {
    if ((b != NULL) && (previous != NULL)) {
        b->expect = cf_ks_candidate_count(&previous->keys);
    }
}

/* The name of the source a candidate came from: two may share a rank. */
static const char* config_name_of(const void* ctx, const cf_candidate* c) {
    const cf_source* s = cfi_cand_source((const cf_source_view*)ctx, c);

    return (s != NULL) ? s->name : NULL;
}

/* One event to the configuration's log, if it has one and the level
   reaches the floor it asked for. */
static void config_log(const cf_config* c, const cfi_errors* errors, cf_log_level level,
                       const char* event, cf_code code, const char* key,
                       const char* source, const char* message) {
    cf_log_event e;

    if ((errors != NULL) && (errors->handler != NULL)) {
        cf_error warning = CF_ERROR_INIT;

        (void)cf_error_set(&warning, code, key, source, "%s", message);
        errors->handler(&warning, (int)level, errors->user);
        cf_error_clear(&warning);
        if (errors->count != 0u) {
            return; /* the build fails: only the handler hears of it */
        }
    }
    if ((c->log == NULL) || (level < c->log_min)) {
        return;
    }
    e.size        = sizeof e;
    e.level       = level;
    e.event       = event;
    e.code        = code;
    e.key         = key;
    e.source      = source;
    e.message     = message;
    e.previous    = 0;
    e.fingerprint = 0;
    c->log(c->log_user, &e);
}

/* ------------------------------------------------------------------ *
 * What is not there (D-332)
 * ------------------------------------------------------------------ */

cf_bool cf_builder_missing(cf_builder* b, const char* what, int level) {
    missing_rule* r;

    if ((b == NULL) || ((level != CF_MISSING_SILENT) && (level != (int)CF_LOG_DEBUG) &&
                        (level != (int)CF_LOG_INFO) && (level != (int)CF_LOG_WARN) &&
                        (level != (int)CF_LOG_ERROR))) {
        return CF_FALSE;
    }
    r = (missing_rule*)cf_arena_calloc(b->arena, sizeof *r);
    if (r == NULL) {
        return CF_FALSE;
    }
    if (what != NULL) {
        r->what = cf_arena_dup(b->arena, what, strlen(what));
        if (r->what == NULL) {
            return CF_FALSE;
        }
    }
    r->level   = level;
    r->next    = b->missing;
    b->missing = r;
    b->missed  = config_missed;
    return CF_TRUE;
}

/* The level said for a name or its other name, else for everything. */
static int missing_level(const missing_rule* rules, const char* name, const char* path,
                         cf_bool* named) {
    const missing_rule* r;
    int                 wide = CF_MISSING_SILENT;
    cf_bool             some = CF_FALSE;

    *named = CF_FALSE;
    for (r = rules; r != NULL; r = r->next) {
        if (r->what == NULL) {
            if (some == CF_FALSE) {
                wide = r->level;
                some = CF_TRUE;
            }
        } else if (((name != NULL) && (strcmp(r->what, name) == 0)) ||
                   ((path != NULL) && (strcmp(r->what, path) == 0))) {
            *named = CF_TRUE;
            return r->level;
        } else {
            /* another's */
        }
    }
    return wide;
}

/* What a source or a key says of itself: kept as an error while the build may
   still fail, told as an event once it cannot. */
static cf_bool missing_say(const cf_config* c, const cf_builder* b, cf_bool failing,
                           int level, cf_code code, const char* key, const char* source,
                           const char* message, cf_error* e) {
    cf_bool ok = CF_TRUE;

    if (level == (int)CF_LOG_ERROR) {
        if (failing != CF_FALSE) {
            (void)cf_error_set(e, code, key, source, "%s", message);
            ok = cfi_errors_keep(b->errors, e);
        }
    } else if ((level != CF_MISSING_SILENT) && (failing == CF_FALSE)) {
        config_log(c, b->errors, (cf_log_level)level,
                   (key != NULL) ? "missing-value" : "missing-source", code, key,
                   source, message);
    } else {
        /* silent, or told later */
    }
    return ok;
}

/* A name that is no source's and no key's: a mistake of the program. */
static cf_bool missing_known(const cf_config* c, const cf_builder* b, cf_error* e) {
    const missing_rule* r;

    for (r = b->missing; r != NULL; r = r->next) {
        cf_bool known = (r->what == NULL) ? CF_TRUE : CF_FALSE;
        size_t  i;

        for (i = 0; !known && (i < c->sv.count); ++i) {
            const char* path = cf_source_path(&c->sources[i]);

            if (((c->sources[i].name != NULL) &&
                 (strcmp(r->what, c->sources[i].name) == 0)) ||
                ((path != NULL) && (strcmp(r->what, path) == 0))) {
                known = CF_TRUE;
            }
        }
        for (i = 0; !known && (i < c->defs.count); ++i) {
            if ((strcmp(r->what, c->defs.defs[i].key) == 0) &&
                (cfi_member_key(c->defs.defs[i].key) == CF_FALSE)) {
                known = CF_TRUE;
            }
        }
        if (!known) {
            (void)cf_error_set(e, CF_E_KEY, r->what, NULL,
                               "cf_builder_missing: '%s' is neither a source nor a "
                               "defined key",
                               r->what);
            if (!cfi_errors_keep(b->errors, e)) {
                return CF_FALSE;
            }
        }
    }
    return CF_TRUE;
}

/* No source gives the key: it has no value, or its definition's. */
static cf_bool missing_value(const cf_config* c, const cf_def* d, const char* scope) {
    const cf_entry* e;
    char            count[CF_KEY_MAX];
    const char*     key = d->key;

    if (cfi_member_key(key) ||
        (cfi_command_in(&c->defs, scope, key) != CFI_COMMAND_IN)) {
        return CF_FALSE;
    }
    if (d->list_mode != CF_LIST_NONE) {
        (void)cf_fmt(count, sizeof count, "%s.count", key);
        key = count;
    }
    e = cf_ks_find(&c->keys, key, strlen(key));
    if ((e != NULL) && (cfi_entry_failed(e) || cfi_said_null(&c->keys, d, key, e))) {
        return CF_FALSE; /* given, and refused or null */
    }
    return ((e == NULL) || (e->selected == NULL) ||
            (e->selected->source == CF_RANK_DEFAULT))
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool config_missed(const cf_config* c, const cf_builder* b, cf_bool failing,
                             cf_error* e) {
    char    msg[CF_MESSAGE_MAX];
    char    scope[CF_KEY_MAX];
    cf_bool named;
    size_t  i;

    if ((b->inherit != NULL) || b->predicted || c->defs.open_run) {
        return CF_TRUE; /* not the program's own run, or told by the original */
    }
    if (failing && !missing_known(c, b, e)) {
        return CF_FALSE;
    }
    for (i = 0; i < c->sv.count; ++i) {
        const char* path  = cf_source_path(&c->sources[i]);
        const char* name  = c->sources[i].name;
        const int   level = missing_level(b->missing, name, path, &named);
        if ((path == NULL) || (level == CF_MISSING_SILENT) ||
            (c->source_absent[i] == 0u)) {
            continue;
        }
        (void)cf_fmt(msg, sizeof msg, "'%s' is not there", path);
        if (!missing_say(c, b, failing, level, CF_E_SOURCE, NULL,
                         (name != NULL) ? name : path, msg, e)) {
            return CF_FALSE;
        }
    }
    cfi_command_scope(&c->defs, &c->keys, scope, sizeof scope);
    for (i = 0; i < c->defs.count; ++i) {
        const cf_def* d     = &c->defs.defs[i];
        const int     level = missing_level(b->missing, d->key, NULL, &named);

        if ((level == CF_MISSING_SILENT) || ((d->flags & CF_REQUIRED) != 0u) ||
            (d->has_default && !named) || !missing_value(c, d, scope)) {
            continue;
        }
        if (d->has_default != CF_FALSE) {
            (void)cf_fmt(msg, sizeof msg,
                         (level == (int)CF_LOG_ERROR)
                             ? "'%s' is given by no source"
                             : "'%s' is given by no source; its default is used",
                         d->key);
        } else {
            (void)cf_fmt(msg, sizeof msg, "'%s' has no value", d->key);
        }
        if (!missing_say(c, b, failing, level, CF_E_REQUIRED, d->key, NULL, msg, e)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The source "asked" gives nothing of itself: its keys are known once every other
   source is read. */
static cf_bool asked_load(const cf_source* s, cf_keyspace* ks) {
    (void)s;
    (void)ks;
    return CF_TRUE;
}

static const cf_source_vtable k_asked = {
    sizeof(cf_source_vtable), "asked", asked_load, NULL, NULL, NULL, NULL};

cf_bool cf_builder_ask(cf_builder* b, cf_ask_fn fn, void* user) {
    cf_source* s;

    if ((b == NULL) || (fn == NULL) || (b->ask != NULL)) {
        return CF_FALSE;
    }
    s = builder_slot(b);
    if (s == NULL) {
        return CF_FALSE;
    }
    (void)memset(s, 0, sizeof *s);
    s->vt   = &k_asked;
    s->name = "asked";
    s->rank = CF_RANK_DEFAULT - 1;
    ++b->nsources;
    b->ask      = fn;
    b->ask_user = user;
    b->asking   = config_ask;
    return CF_TRUE;
}

/* Each required key that is still missing, asked of the program; the key space is
   resolved again when one was answered. */
static cf_bool config_ask(cf_config* c, const cf_builder* b) {
    char*  text = NULL;
    char   scope[CF_KEY_MAX];
    size_t i;
    size_t from     = 0;
    size_t answered = 0;

    if ((b->inherit != NULL) || b->predicted || c->defs.open_run) {
        return CF_TRUE;
    }
    for (i = 0; i < c->sv.count; ++i) {
        if (c->sources[i].vt == &k_asked) {
            from = i + 1u;
        }
    }
    cfi_command_scope(&c->defs, &c->keys, scope, sizeof scope);
    /* Asked first and added after: a resolved key space takes no candidate. */
    c->keys.loading = (int)from;
    for (i = 0; i < c->defs.count; ++i) {
        const cf_def* d = &c->defs.defs[i];
        cf_bool       ok;
        size_t        k;

        if (((d->flags & CF_REQUIRED) == 0u) || (d->list_mode != CF_LIST_NONE)) {
            continue;
        }
        c->keys.resolved = CF_TRUE;
        if (!missing_value(c, d, scope)) {
            continue;
        }
        /* Only a key that is actually asked for needs this buffer. The
           callback may write a secret even when it declines the answer. */
        if (text == NULL) {
            text = (char*)cf_arena_calloc(c->arena, CF_ASK_MAX);
            if (text == NULL) {
                return CF_FALSE;
            }
        }
        ok = CF_TRUE;
        if (b->ask(b->ask_user, d->key, text, CF_ASK_MAX) != CF_FALSE) {
            text[CF_ASK_MAX - 1u] = '\0';
            c->keys.resolved      = CF_FALSE;
            ok = cf_ks_add_text(&c->keys, d->key, strlen(d->key), CF_RANK_DEFAULT - 1,
                                text, strlen(text), NULL);
            ++answered;
        }
        for (k = 0; k < CF_ASK_MAX; ++k) {
            ((volatile char*)text)[k] = '\0';
        }
        if (!ok) {
            return CF_FALSE;
        }
    }
    c->keys.loading  = 0;
    c->keys.resolved = (answered == 0u) ? CF_TRUE : CF_FALSE;
    return cf_ks_resolve(&c->keys);
}

/* What a created configuration has to say that is not an error: keys
   nobody defined (under CF_UNKNOWN_WARN), deprecated keys in use, and
   values refused and fallen back from. Read from the resolved key space
   after the fact, so the resolver itself stays free of side effects. */
static void config_log_events(const cf_config* c, const cfi_errors* errors) {
    size_t i;
    size_t walk = 0;
    char   msg[CF_MESSAGE_MAX];

    if (((c->log == NULL) || (c->log_min > CF_LOG_WARN)) &&
        ((errors == NULL) || (errors->handler == NULL))) {
        return;
    }
    for (i = 0; i < cf_ks_count(&c->keys); ++i) {
        const cf_entry*     e = cf_ks_at(&c->keys, i);
        const cf_def*       d;
        const cf_candidate* k;
        const char*         from;

        if ((e == NULL) || (e->selected == NULL)) {
            continue;
        }
        from = config_name_of(&c->sv, e->selected);
        d    = cfi_defset_near(&c->defs, e->key, e->keylen, &walk);
        if (d == NULL) {
            if ((c->unknown == CF_UNKNOWN_WARN) &&
                !cf_defset_is_open(&c->defs, e->key, e->keylen)) {
                (void)cf_fmt(msg, sizeof msg, "unknown key '%s', set by %s", e->key,
                             (from != NULL) ? from : "?");
                config_log(c, errors, CF_LOG_WARN, "unknown-key", CF_E_KEY, e->key,
                           (e->selected->at != NULL) ? e->selected->at : from, msg);
            }
            continue;
        }
        if (((d->flags & CF_DEPRECATED) != 0u) &&
            (e->selected->source != CF_RANK_DEFAULT)) {
            if (d->replaced_by != NULL) {
                (void)cf_fmt(msg, sizeof msg, "'%s' is deprecated: use '%s'", e->key,
                             d->replaced_by);
            } else {
                (void)cf_fmt(msg, sizeof msg, "'%s' is deprecated", e->key);
            }
            config_log(c, errors, CF_LOG_WARN, "deprecated-key", CF_OK, e->key,
                       (e->selected->at != NULL) ? e->selected->at : from, msg);
        }
        for (k = e->chain; k != NULL; k = k->next) {
            if ((k->outcome == CF_OUT_REJECTED) &&
                (d->on_invalid == CF_INVALID_FALLBACK)) {
                const char* by = config_name_of(&c->sv, k);
                (void)cf_fmt(msg, sizeof msg,
                             "%s: %s from %s refused (%s); %s used instead", e->key,
                             (by != NULL) ? by : "?", (k->at != NULL) ? k->at : "-",
                             /* A secret's reason is the fixed wording of its kind
                                (cf_refusal_text), never the value. */
                             (k->reason == NULL) ? "invalid" : k->reason,
                             (from != NULL) ? from : "?");
                config_log(c, errors, CF_LOG_WARN, "fallback", CF_E_VALIDATE, e->key,
                           (k->at != NULL) ? k->at : by, msg);
            }
        }
    }
}

cf_bool cf_builder_writable(cf_builder* b, const char* source_name) {
    const char* name;

    if ((b == NULL) || (source_name == NULL)) {
        return CF_FALSE;
    }
    name = cf_arena_dup(b->arena, source_name, strlen(source_name));
    if ((name == NULL) || (b->nwritable >= (size_t)CF_BUILDER_SOURCES)) {
        cf_error e = CF_ERROR_INIT;
        (void)cf_error_set(&e, CF_E_MEMORY, NULL, source_name,
                           "no room to grant '%s' writing", source_name);
        builder_fail(b, &e);
        return CF_FALSE;
    }
    b->writable[b->nwritable++] = builder_dup(b, name);
    return CF_TRUE;
}

cf_bool cf_builder_write_wait(cf_builder* b, unsigned long wait_ms) {
    if (b == NULL) {
        return CF_FALSE;
    }
    b->write_wait_ms = wait_ms;
    return CF_TRUE;
}

/* How `s` is written, or NULL for a source that is not an overrides file, a
   store or a stand-in for one. */
static cfi_write_how* config_write_how(const cf_source* s) {
    cfi_write_how* how = cfi_file_write_how(s);

    return (how != NULL) ? how : cfi_store_write_how(s);
}

/* The wait of a source that sets none: the configuration's, else what its
   locker asks for (D-188). A derived configuration's was resolved before. */
static void config_write_wait(const cf_source* s, unsigned long wait_ms) {
    cfi_write_how* how = config_write_how(s);

    if ((how != NULL) && (how->wait_ms == 0u)) {
        how->wait_ms = wait_ms;
        if ((wait_ms == 0u) && (how->lock != NULL)) {
            how->wait_ms = how->lock->suggested_wait_ms;
        }
    }
}

/* ------------------------------------------------------------------ *
 * Creation
 *
 * The whole error surface of the library is this function.
 * ------------------------------------------------------------------ */

/* Whether `s` is the stand-in a derived configuration holds for `o`. */
static cf_bool config_stands_for(const cf_source* s, const cf_source* o) {
    return (config_is_ghost(s) && (s->rank == o->rank) &&
            (strcmp(s->name, o->name) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

/* The inherited candidates name their source by the original's numbering.
   The stand-ins are the original's sources in order; one with none is the
   source this change adds again, under the same name and rank. */
static void config_inherit_origins(cf_config* c, const cf_config* base) {
    int    map[CF_BUILDER_SOURCES];
    size_t i;
    size_t k;
    size_t next = 0;

    (void)memset(map, 0, sizeof map);
    for (i = 0; i < base->sv.count; ++i) {
        const cf_source* o = base->sv.items[i];

        if ((next < c->sv.count) && config_stands_for(&c->sources[next], o)) {
            map[i] = (int)++next;
            continue;
        }
        for (k = 0; k < c->sv.count; ++k) {
            if ((c->sources[k].rank == o->rank) &&
                (strcmp(c->sources[k].name, o->name) == 0)) {
                map[i] = (int)k + 1;
                break;
            }
        }
    }
    cfi_ks_map_origins(&c->keys, map, base->sv.count);
}

/* `own`, when not NULL, is the error `what` is (the builder's pending one or
   a local): it is cleared, since the builder's arena would not release a
   long text it held. */
static cf_config* create_failed(cf_builder* b, cf_error* err, const cf_error* what,
                                cf_error* own) {
    cfi_errors* s = b->errors;

    if (s != NULL) {
        cf_bool collected = (s->count != 0u) ? CF_TRUE : CF_FALSE;

        cfi_errors_hand(s, what);
        if (collected && (what->code != CF_E_MEMORY)) {
            what = &s->first;
        }
    }
    cf_error_copy(err, what);
    cf_error_clear(own);
    if (s != NULL) {
        cf_error_clear(&s->first);
    }
    if (b->owns_arena != CF_FALSE) {
        cf_arena_free(b->arena);
    }
    return NULL;
}

/* Whether a text has "${" in it. */
static cf_bool cf_memmem_ref(const char* p, size_t n) {
    size_t i;
    for (i = 0; (i + 1u) < n; ++i) {
        if ((p[i] == '$') && (p[i + 1u] == '{')) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* What the rename pass's hook needs to migrate a value (D-122). */
typedef struct migrate_ctx {
    const cf_def* old;
    const cf_def* repl; /* the new key's definition, or NULL */
    cf_arena*     arena;
    cf_error*     err;
    const char*   target;
    cf_migrate_fn run;
    void*         user;
} migrate_ctx;

/* Run on each candidate of a deprecated key as the rename copies it: the
   old key's function turns the value into the new key's, so precedence then
   chooses among values all in the new key's unit. */
static int migrate_hook(void* ctx, cf_candidate* c) {
    migrate_ctx*  m   = (migrate_ctx*)ctx;
    const cf_def* old = m->old;
    const cf_def* nw  = m->repl;
    cf_value      values[2];
    cf_value*     in  = &values[0];
    cf_value*     out = &values[1];
    char          why[CF_MESSAGE_MAX];

    /* References are read later, in the apply pass, which flags a template
       then; what somebody wrote and has a "${" in it is one already. */
    if (((c->flags & (unsigned)CF_CAND_TEMPLATE) != 0u) ||
        (((c->flags & (unsigned)CF_CAND_AUTHORED) != 0u) &&
         (c->value.type == CF_TYPE_TEXT) && (c->value.u.t.n > (size_t)1) &&
         cf_memmem_ref(c->value.u.t.p, c->value.u.t.n))) {
        (void)cf_error_set(m->err, CF_E_VALIDATE, old->key, c->at,
                           "%s: a value that holds a reference cannot be migrated",
                           old->key);
        return CF_KS_CONV_FAIL;
    }
    /* Both values are copied as whole structs; clear their padding. */
    (void)memset(values, 0, sizeof values);
    if (((c->flags & (unsigned)CF_CAND_TEXTUAL) != 0u) ||
        ((old->unit != NULL) && (c->value.type == CF_TYPE_TEXT))) {
        if (!cfi_read_defined_text(old, &c->value.u.t, in, NULL)) {
            return CF_KS_CONV_SKIP;
        }
    } else if (c->value.type != old->type) {
        return CF_KS_CONV_SKIP;
    } else {
        *in = c->value;
    }
    out->type = CF_TYPE_NULL;
    why[0]    = 0;
    if (!m->run(in, out, m->user, why, sizeof why)) {
        why[(sizeof why) - (size_t)1] = 0;
        {
            cf_bool redact =
                (cfi_named_secret(old, old->key, strlen(old->key), CF_TYPE_TEXT) ||
                 ((nw != NULL) && ((nw->flags & (unsigned)CF_SENSITIVE) != 0u)))
                    ? CF_TRUE
                    : CF_FALSE;
            (void)cf_error_set(m->err, CF_E_VALIDATE, old->key, c->at,
                               "%s: the migration to %s failed%s%s", old->key,
                               m->target, redact ? "" : ": ", redact ? "" : why);
        }
        return CF_KS_CONV_FAIL;
    }
    if ((nw != NULL) && (out->type != nw->type)) {
        (void)cf_error_set(m->err, CF_E_VALIDATE, old->key, c->at,
                           "%s: the migration to %s produced %s where %s was declared",
                           old->key, m->target, cf_type_name(out->type),
                           cf_type_name(nw->type));
        return CF_KS_CONV_FAIL;
    }
    if (out->type == CF_TYPE_TEXT) {
        const char* copy = cf_arena_dup(m->arena, out->u.t.p, out->u.t.n);
        if (copy == NULL) {
            (void)cf_error_set(m->err, CF_E_MEMORY, old->key, c->at,
                               "no room to rename '%s'", old->key);
            return CF_KS_CONV_FAIL;
        }
        out->u.t.p = copy;
    }
    c->value = *out;
    c->flags &= ~(unsigned)CF_CAND_TEXTUAL;
    c->written = NULL;
    return CF_KS_CONV_OK;
}

/* A split relationship is checked against the whole contract, before
   loading sources, so the old and new keys may be declared in any order. */
static cf_bool config_split_order(cf_config* c, const cf_config* base, cf_error* e) {
    const char* const* prior = (base != NULL) ? base->split_order : NULL;
    size_t             i;
    size_t             n  = 0;
    cf_bool            ok = CF_TRUE;
    for (i = 0; i < c->defs.count; ++i) {
        const cf_def* d = &c->defs.defs[i];
        if (d->migrate_from_key == NULL) {
            continue;
        }
        if (cfi_split_source(&c->defs, d->migrate_from_key) == NULL) {
            ok = cfi_split_error(e, d->key);
            break;
        }
        if (d->migrate_from != NULL) {
            ++n;
        }
    }
    if ((ok != CF_FALSE) && (n != (size_t)0)) {
        c->split_order =
            (const char**)cf_arena_calloc(c->arena, (n + (size_t)1) * (sizeof(char*)));
        if (c->split_order == NULL) {
            ok = cf_error_set(e, CF_E_MEMORY, NULL, NULL, "no room for the config");
        } else {
            n = 0;
            for (i = 0; i < c->defs.count; ++i) {
                const cf_def* d = &c->defs.defs[i];
                if (d->migrate_from != NULL) {
                    if (prior != NULL) {
                        const char* key = *prior;
                        ++prior;
                        d = cf_defset_find(&c->defs, key, strlen(key));
                    }
                    c->split_order[n] = d->key;
                    ++n;
                }
            }
        }
    }
    return ok;
}

/* Run ordinary renames before splits. Both share the same copy and
   conversion path; splits retain declaration order, including on derive. */
static cf_bool config_rename_all(cf_config* c, cf_error* e) {
    const char** split = c->split_order;
    migrate_ctx  m;
    size_t       i  = 0;
    cf_bool      ok = CF_TRUE;
    m.arena         = c->arena;
    m.err           = e;
    while ((i < c->defs.count) || ((split != NULL) && (*split != NULL))) {
        const char* old_key;
        size_t      old_len;
        size_t      target_len;
        cf_bool     renamed;
        if (i < c->defs.count) {
            const cf_def* d = &c->defs.defs[i];
            ++i;
            /* A definition with replaced_by is already checked as deprecated. */
            if (d->replaced_by == NULL) {
                continue;
            }
            m.old      = d;
            m.target   = d->replaced_by;
            m.run      = d->migrate;
            m.user     = d->migrate_user;
            target_len = strlen(m.target);
            if (m.run != NULL) {
                m.repl = cf_defset_find(&c->defs, m.target, target_len);
            }
        } else {
            m.target = *split;
            ++split;
            target_len = strlen(m.target);
            m.repl     = cf_defset_find(&c->defs, m.target, target_len);
            m.old      = cfi_split_source(&c->defs, m.repl->migrate_from_key);
            m.run      = m.repl->migrate_from;
            m.user     = m.repl->migrate_from_user;
        }
        old_key = m.old->key;
        old_len = strlen(old_key);
        if (m.run != NULL) {
            renamed = cf_ks_rename_with(&c->keys, old_key, old_len, m.target,
                                        target_len, migrate_hook, &m);
        } else if (m.old->list_mode != CF_LIST_NONE) {
            renamed =
                cf_ks_rename_list(&c->keys, old_key, old_len, m.target, target_len);
        } else {
            renamed = cf_ks_rename(&c->keys, old_key, old_len, m.target, target_len);
        }
        if (!renamed) {
            if (e->code == (int)CF_OK) {
                (void)cf_error_set(e, CF_E_MEMORY, old_key, NULL,
                                   "no room to rename '%s'", old_key);
            }
            ok = CF_FALSE;
            break;
        }
    }
    return ok;
}

/* Whether `lit`, a text a textual source wrote, is the literal of the
   number `v` its candidate became: it reads back as that same value. Not
   so for a unit's text or a reference's (D-241). */
static cf_bool number_text_is(const char* lit, const cf_value* v) {
    cf_value back;

    (void)memset(&back, 0, sizeof back);
    if (!cf_value_from_text(v->type, lit, strlen(lit), &back)) {
        return CF_FALSE;
    }
    return cf_value_equal(&back, v);
}

/* Every selected number's text, when the builder kept them (D-241): the
   literal its reader gave, the text its textual source wrote when that
   reads back as the value, else the shortest text that reads back. */
static cf_bool config_number_texts(cf_config* c) {
    size_t i;

    if (c->keys.number_text == NULL) {
        return CF_TRUE;
    }
    for (i = 0; i < cf_ks_count(&c->keys); ++i) {
        const cf_entry*     e     = cf_ks_at(&c->keys, i);
        const cf_candidate* sc    = (e != NULL) ? e->selected : NULL;
        cf_bool             typed = CF_FALSE;
        const char*         lit;
        char                buf[40];
        size_t              n;

        if ((sc == NULL) ||
            ((sc->value.type != CF_TYPE_INT) && (sc->value.type != CF_TYPE_REAL))) {
            continue;
        }
        lit = cfi_ks_number_text(&c->keys, sc, &typed);
        if ((lit != NULL) && (typed || number_text_is(lit, &sc->value))) {
            continue;
        }
        if (sc->value.type == CF_TYPE_INT) {
            n = cf_i64_to_text(sc->value.u.i, buf, sizeof buf);
        } else {
#if CF_WITH_REAL
            n = cf_value_to_text(&sc->value, buf, sizeof buf);
#else
            n = 0;
#endif
        }
        if ((n == 0u) || (n >= sizeof buf) ||
            !cfi_ks_set_number_text(&c->keys, sc, buf, n)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

static config_choice* config_choice_of(const cf_config* c, size_t source) {
    config_choice* x = c->choices;

    while ((x != NULL) && (x->source != source)) {
        x = x->next;
    }
    return x;
}

/* The error says which value chose the file that could not be read. */
static void config_choice_told(const config_choice* x, cf_error* e) {
    char         message[CF_MESSAGE_MAX];
    char         source[CF_SOURCE_MAX];
    const int    code   = e->code;
    const int    reason = e->reason;
    const cf_loc where  = e->where;
    const size_t offset = e->offset;

    if ((x == NULL) || (x->value == NULL) || (code == CF_E_MEMORY)) {
        return;
    }
    (void)cf_fmt(message, sizeof message, "%s", e->message);
    (void)cf_fmt(source, sizeof source, "%s", e->source);
    (void)cf_error_set(e, (cf_code)code, x->key, (source[0] != '\0') ? source : NULL,
                       "%s (chosen by '%s', which is '%s')", message, x->key, x->value);
    cf_error_place_at(e, reason, where.line, where.col, offset);
}

/* Reads one source into the key space; CF_FALSE with `e` set when the creation ends
   there, which it does not while errors are collected. */
static cf_bool config_load(cf_config* c, cfi_errors* errors, size_t i, cf_error* e) {
    const cf_error* detail;
    cf_bool         loaded;

    /* What each candidate records as its source: the rank may be
       another source's too. */
    c->keys.loading = (int)i + 1;
    loaded          = cfi_source_load_outcome(&c->sources[i], &c->keys);
    c->keys.loading = 0;
    if (loaded != CF_FALSE) {
        if ((loaded == CFI_SOURCE_ABSENT) && (c->source_absent != NULL)) {
            c->source_absent[i] = 1u;
        }
        return CF_TRUE;
    }
    /* A file source knows a dozen ways to fail and keeps the
       detail; everything else fails in one way. Reporting the
       generic message over the specific one would throw away
       the line number the reader needs. */
    detail = cf_source_file_error(&c->sources[i]);
    if (detail == NULL) {
        detail = cf_source_replay_error(&c->sources[i]);
    }
    if (detail == NULL) {
        detail = cf_source_dotenv_error(&c->sources[i]);
    }
    if (detail == NULL) {
        detail = cf_source_image_error(&c->sources[i]);
    }
    if (detail == NULL) {
        detail = cf_source_dir_error(&c->sources[i]);
    }
    if (detail == NULL) {
        detail = cf_source_store_error(&c->sources[i]);
    }
    if (detail == NULL) {
        detail = cf_source_secrets_error(&c->sources[i]);
    }
    if (detail == NULL) {
        detail = cf_source_registry_error(&c->sources[i]);
    }
    if (detail == NULL) {
        detail = cfi_ks_refusal(&c->keys);
    }
    if (detail == NULL) {
        detail = cfi_source_preferences_error(&c->sources[i]);
    }
    if (detail != NULL) {
        cf_error_copy(e, detail);
        config_choice_told(config_choice_of(c, i), e);
        if ((errors == NULL) || !errors->collect) {
            return CF_FALSE;
        }
        if (!cfi_errors_keep(errors, e)) {
            return CF_FALSE;
        }
        errors->unread  = CF_TRUE;
        c->keys.refusal = NULL; /* handed over: not the next one's */
        return CF_TRUE;
    }
    if (cfi_arena_refused(c->arena) != CF_FALSE) {
        /* The source had no reason of its own: it ran out of room. */
        (void)cf_error_set(e, CF_E_MEMORY, NULL, c->sources[i].name,
                           "no room to read source '%s'", c->sources[i].name);
        return CF_FALSE;
    }
    (void)cf_error_set(e, CF_E_SOURCE, NULL, c->sources[i].name,
                       "source '%s' could not be read", c->sources[i].name);
    if (!cfi_errors_keep(errors, e)) {
        return CF_FALSE;
    }
    errors->unread = CF_TRUE;
    return CF_TRUE;
}

/* Whether a null says nothing for the key (D-290's CF_NULLABLE). */
static cf_bool nullable(const cf_def* d) {
    return ((d != NULL) && ((d->flags & (unsigned)CF_NULLABLE) != 0u)) ? CF_TRUE
                                                                       : CF_FALSE;
}

/* What `key` has by now, under an old name of it too. */
static const cf_candidate* config_leading(const cf_config* c, const char* key,
                                          const cf_def* own) {
    const cf_candidate* best =
        cfi_ks_leading(&c->keys, key, strlen(key), nullable(own));
    size_t i;

    for (i = 0; i < c->defs.count; ++i) {
        const cf_def* d = &c->defs.defs[i];

        if ((d->replaced_by != NULL) && (strcmp(d->replaced_by, key) == 0)) {
            const cf_candidate* old =
                cfi_ks_leading(&c->keys, d->key, strlen(d->key), nullable(d));

            if ((old != NULL) && ((best == NULL) || (old->source < best->source))) {
                best = old;
            }
        }
    }
    return best;
}

/* The path that the value of its key makes of the pattern, given to the source. */
static cf_bool config_choose(cf_config* c, config_choice* x, cf_error* e) {
    const cf_def*       d    = cf_defset_find(&c->defs, x->key, strlen(x->key));
    const cf_candidate* v    = config_leading(c, x->key, d);
    const char*         path = NULL;
    char                text[64];
    char                name[64];
    int                 ok = 0;

    if ((d != NULL) && ((d->flags & CF_SENSITIVE) != 0u)) {
        return cf_error_set(e, CF_E_DEFINITION, x->key, x->pattern,
                            "'%s' is sensitive, and the name of a file is not", x->key);
    }
    if ((d != NULL) && ((d->type != CF_TYPE_TEXT) || (d->list_mode != CF_LIST_NONE))) {
        return cf_error_set(e, CF_E_DEFINITION, x->key, x->pattern,
                            "'%s' chooses a file by its name and is no text", x->key);
    }
    name[0] = '\0';
    if (v != NULL) {
        ok = -1;
        if ((v->value.type == CF_TYPE_TEXT) && (v->value.u.t.n < sizeof text)) {
            (void)memcpy(text, v->value.u.t.p, v->value.u.t.n);
            text[v->value.u.t.n] = '\0';
            ok                   = (strlen(text) == v->value.u.t.n)
                                       ? cfi_profile_name(text, name, sizeof name)
                                       : -1;
        }
    }
    if (ok < 0) {
        return cf_error_set(e, CF_E_POLICY, x->key, v->at,
                            "'%s' chooses a file by its name, and what it has is none: "
                            "letters, digits, '_' and '-', up to 32",
                            x->key);
    }
    if (ok > 0) {
        const size_t before = strcspn(x->pattern, "*");
        const size_t n      = strlen(name);
        const size_t after  = strlen(x->pattern) - before - 1u;
        char*        made   = (char*)cf_arena_alloc(c->arena, before + n + after + 1u);

        x->value = cf_arena_dup(c->arena, name, n);
        if ((made == NULL) || (x->value == NULL)) {
            return cf_error_set(e, CF_E_MEMORY, NULL, NULL,
                                "no room for a chosen file");
        }
        (void)memcpy(made, x->pattern, before);
        (void)memcpy(&made[before], name, n + 1u);
        (void)memcpy(&made[before + n], &x->pattern[before + 1u], after + 1u);
        path = made;
    }
    cfi_source_file_path(&c->sources[x->source], path);
    return CF_TRUE;
}

/* Whether each key that chose a file still has the value that did: the file may set it,
   a policy may refuse it, and a derived configuration may have another. */
static cf_bool config_chosen(const cf_config* c, cf_error* e) {
    const config_choice* x;

    for (x = c->choices; x != NULL; x = x->next) {
        const cf_entry* now = cf_ks_find(&c->keys, x->key, strlen(x->key));
        const char*     was = (x->value != NULL) ? x->value : "";
        cf_bool         same;

        if ((now == NULL) || (now->selected == NULL)) {
            same = (was[0] == '\0') ? CF_TRUE : CF_FALSE;
        } else {
            const cf_value* v = &now->selected->value;

            same = ((v->type == CF_TYPE_TEXT) && (v->u.t.n == strlen(was)) &&
                    (memcmp(v->u.t.p, was, v->u.t.n) == 0))
                       ? CF_TRUE
                       : CF_FALSE;
        }
        if (same == CF_FALSE) {
            return cf_error_set(e, CF_E_POLICY, x->key, NULL,
                                "'%s' chose a file by '%s' and has another value now: "
                                "neither that file nor a derived configuration can set "
                                "it",
                                x->key, was);
        }
    }
    return CF_TRUE;
}

cf_config* cf_builder_create(cf_builder* b, cf_error* err) {
    cf_error*      e;
    cf_config*     c;
    config_choice* choice;
    size_t         i;

    if (err != NULL) {
        cf_error_clear(err);
    }
    if (b == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                           "the builder could not be created");
        return NULL;
    }
    builder_define_profile(b);
    if (b->failed != CF_FALSE) {
        return create_failed(b, err, &b->pending, &b->pending);
    }

    /* Creation consumes the builder. Its pending error is empty on this
       path; reuse that storage rather than reserving a second cf_error
       on the stack. create_failed copies it before clearing the diagnostic
       and releasing any owned arena. */
    e = &b->pending;
    c = (cf_config*)cf_arena_calloc(b->arena, sizeof(cf_config));
    if (c != NULL) {
        /* One owner to start with. calloc left it at zero, which would
           make the first release free a configuration nobody had taken
           a second reference to - correct today and wrong the moment
           anyone does. */
        cf_ref_init(&c->refs, 1);
        c->owns_arena = b->owns_arena;
        c->unknown    = b->unknown;
        c->log        = b->log;
        c->log_user   = b->log_user;
        c->log_min    = b->log_min;
        codecs_copy(c->codecs, b->codecs, b->ncodecs);
        c->ncodecs = b->ncodecs;
    }
    if (c == NULL) {
        (void)cf_error_set(e, CF_E_MEMORY, NULL, NULL, "no room for the config");
        return create_failed(b, err, e, e);
    }
    c->arena   = b->arena;
    c->defs    = b->defs;
    c->profile = b->profile;
    c->choices = b->choices;

    for (i = 0; i < b->nsources; ++i) {
        c->sources[i] = b->sources[i];
        c->view[i]    = &c->sources[i];
        config_write_wait(&c->sources[i], b->write_wait_ms);
    }
    c->sv.items = c->view;
    c->sv.count = b->nsources;

    /* What the program grants, against what each source can do, before
       anything is read: a grant to a source that cannot be written, or
       to no source at all, is a mistake in the program, and the time to
       say so is now rather than at the first write. */
    for (i = 0; i < b->nwritable; ++i) {
        size_t  k;
        cf_bool found = CF_FALSE;

        for (k = 0; k < b->nsources; ++k) {
            const cf_source* s = &c->sources[k];
            if ((s->name == NULL) || (strcmp(s->name, b->writable[i]) != 0)) {
                continue;
            }
            found = CF_TRUE;
            if ((s->vt == NULL) || (s->vt->write == NULL)) {
                (void)cf_error_set(e, CF_E_CAPABILITY, NULL, s->name,
                                   "'%s' is granted writing, and a %s source cannot be "
                                   "written: a running program's changes go to a store",
                                   s->name, (s->vt != NULL) ? s->vt->kind : "?");
                return create_failed(b, err, e, e);
            }
            c->writable[k] = CF_TRUE;
        }
        if (!found) {
            (void)cf_error_set(e, CF_E_POLICY, NULL, b->writable[i],
                               "'%s' is granted writing, and no source has that name",
                               b->writable[i]);
            return create_failed(b, err, e, e);
        }
    }

    if (!config_split_order(c, b->inherit, e) || !cfi_commands_check(&c->defs, e)) {
        return create_failed(b, err, e, e);
    }
    cf_defset_seal(&c->defs);

    /* Hand the key list to the sources that can use it: the
       environment gains its natural spelling, the command line gains
       --key value, --no-key and aliases. Neither can be parsed
       unambiguously without it, which is why both are Tier 1. */
    if (cf_defset_count(&c->defs) > 0u) {
        for (i = 0; i < c->sv.count; ++i) {
            if (c->sources[i].vt == NULL) {
                continue;
            }
            if (config_is_ghost(&c->sources[i]) != CF_FALSE) {
#if CF_WITH_WRITEBACK
                /* No writer means no writable ghost metadata. */
                if (cfi_source_is_overrides_write(&c->sources[i]) != CF_FALSE) {
                    cfi_overrides_ghost* ghost = c->sources[i].ext;
                    ghost->defs                = &c->defs;
                }
#endif
                continue;
            }
            if (strcmp(c->sources[i].vt->kind, "env") == 0) {
                cf_source_env_defs(&c->sources[i], &c->defs);
            } else if (strcmp(c->sources[i].vt->kind, "cli") == 0) {
                cf_source_cli_defs(&c->sources[i], &c->defs);
            } else if (strcmp(c->sources[i].vt->kind, "dotenv") == 0) {
                cf_source_dotenv_defs(&c->sources[i], &c->defs);
            } else if ((strcmp(c->sources[i].vt->kind, "file") == 0) ||
                       (strcmp(c->sources[i].vt->kind, "document") == 0) ||
                       (strcmp(c->sources[i].vt->kind, "dir") == 0)) {
                cf_source_file_defs(&c->sources[i], &c->defs);
            } else {
                /* every other case needs nothing */
            }
        }
    }

    /* Defaults are a source like any other, at the lowest rank. They
       are appended after the caller's sources so that a caller who
       registered their own default source still gets theirs. */
    /* Not when deriving: the original's defaults arrive with its other
       candidates, from the same definitions, and seeding them again put
       every default in the chain twice. */
    if ((cf_defset_count(&c->defs) > 0u) && (c->sv.count < CF_BUILDER_SOURCES) &&
        (b->inherit == NULL)) {
        size_t at = c->sv.count;
        (void)cf_source_defaults(&c->sources[at], "default", CF_RANK_DEFAULT, &c->defs);
        c->view[at] = &c->sources[at];
        c->sv.count = at + 1u;
    }

    /* A default for each, and what the files say of some. */
    i = c->defs.count + (c->defs.count / 2u) + 16u;
    if ((c->defs.count == 0u) || (i < 48u)) {
        i = (c->defs.count == 0u) ? 64u : 48u;
    }
    if (!cf_ks_init(&c->keys, c->arena, cf_arena_is_fixed(c->arena) ? 64u : i)) {
        (void)cf_error_set(e, CF_E_MEMORY, NULL, NULL, "no room for the key space");
        return create_failed(b, err, e, e);
    }
    cfi_ks_expect(&c->keys, b->expect); /* a reload's guess; zero for none */
    config_ks_sizing(&c->keys, &c->defs);
    c->keys.document_depth       = b->document_depth;
    c->keys.document_write_depth = b->document_write_depth;
    c->keys.document_budget      = b->document_budget;
    c->keys.numbers              = b->numbers;
    if (b->keep_numbers && !cfi_ks_keep_numbers(&c->keys)) {
        (void)cf_error_set(e, CF_E_MEMORY, NULL, NULL,
                           "no room for the numbers' texts");
        return create_failed(b, err, e, e);
    }

    /* A derived configuration's inheritance: every candidate the
       original held, at the rank it had. Loaded before the sources, not
       after - a second change to one key lands at the same override
       rank as the first, and the later of two equal ranks wins. And not
       as a source: its candidates belong to the sources their ranks
       name, which the ghosts stand in for. */
    if (b->inherit != NULL) {
        cf_source snap;
        if (!cf_source_snapshot(&snap, "inherited", &b->inherit->keys) ||
            !cf_source_load(&snap, &c->keys)) {
            (void)cf_error_set(e, CF_E_MEMORY, NULL, NULL,
                               "no room for the inherited configuration");
            return create_failed(b, err, e, e);
        }
        config_inherit_origins(c, b->inherit);
    }

    if ((b->missed != NULL) && (c->sv.count != 0u)) {
        c->source_absent = (unsigned char*)cf_arena_calloc(c->arena, c->sv.count);
        if (c->source_absent == NULL) {
            (void)cf_error_set(e, CF_E_MEMORY, NULL, NULL,
                               "no room for the sources' absence records");
            return create_failed(b, err, e, e);
        }
    }
    for (i = 0; i < c->sv.count; ++i) {
        if ((config_choice_of(c, i) == NULL) && !config_load(c, b->errors, i, e)) {
            return create_failed(b, err, e, e);
        }
    }
    /* What a value chooses is read after what gives the value. */
    for (choice = c->choices; choice != NULL; choice = choice->next) {
        if ((choice->source < c->sv.count) &&
            (!config_choose(c, choice, e) ||
             !config_load(c, b->errors, choice->source, e))) {
            return create_failed(b, err, e, e);
        }
    }

    /* Stamped after the sources were read, not before: a file that
       changed while it was being read has already produced a
       configuration nobody asked for, and the stamp taken afterwards is
       the one that makes the next check notice. */
    {
        /* One slot per source, the files its load read besides its own
           (an include's), and the original's files for a derive; sized after
           the load, which is when the files are known. */
        size_t cap =
            c->sv.count + 1u + ((b->inherit != NULL) ? b->inherit->watch_count : 0);

        for (i = 0; i < c->sv.count; ++i) {
            const char* const* list;
            cap += source_extra(&c->sources[i], &list);
        }
        c->watch_paths  = (const char**)cf_arena_calloc(c->arena, cap * sizeof(char*));
        c->watch_stamps = (cf_stamp*)cf_arena_calloc(c->arena, cap * sizeof(cf_stamp));
        if ((c->watch_paths == NULL) || (c->watch_stamps == NULL)) {
            (void)cf_error_set(e, CF_E_MEMORY, NULL, NULL,
                               "no room for the watched files");
            return create_failed(b, err, e, e);
        }
        for (i = 0; i < c->sv.count; ++i) {
            const char*        p = cf_source_path(&c->sources[i]);
            const char* const* list;
            size_t             k;
            size_t             n = source_extra(&c->sources[i], &list);

            if ((p != NULL) && !config_is_ghost(&c->sources[i])) {
                c->watch_paths[c->watch_count] = p;
                if (!cfi_source_file_stamp(&c->sources[i],
                                           &c->watch_stamps[c->watch_count])) {
                    (void)cf_platform_stamp(p, &c->watch_stamps[c->watch_count]);
                }
                ++c->watch_count;
            }
            /* What an include read: watched beside the file that named it. */
            for (k = 0; k < n; ++k) {
                c->watch_paths[c->watch_count] = list[k];
                (void)cf_platform_stamp(list[k], &c->watch_stamps[c->watch_count]);
                ++c->watch_count;
            }
        }
        /* The original's files with the stamps they had when it was
           read, not now: a file that changed after the original was
           built and before the derive is still a change. There is room,
           as each of those files has a ghost among the sources. */
        if (b->inherit != NULL) {
            const cf_config* o = b->inherit;
            for (i = 0; (i < o->watch_count) && (c->watch_count < cap); ++i) {
                const char* p = cf_arena_dup(c->arena, o->watch_paths[i],
                                             strlen(o->watch_paths[i]));
                if (p == NULL) {
                    (void)cf_error_set(e, CF_E_MEMORY, NULL, NULL,
                                       "no room for the watched files");
                    return create_failed(b, err, e, e);
                }
                c->watch_paths[c->watch_count]  = p;
                c->watch_stamps[c->watch_count] = o->watch_stamps[i];
                ++c->watch_count;
            }
        }
    }

    if (!config_rename_all(c, e)) {
        return create_failed(b, err, e, e);
    }

    if (!cf_ks_resolve(&c->keys)) {
        (void)cf_error_set(e, CF_E_MEMORY, NULL, NULL,
                           "no room to resolve %u candidates",
                           (unsigned)cf_ks_candidate_count(&c->keys));
        return create_failed(b, err, e, e);
    }
    if ((b->asking != NULL) && !b->asking(c, b)) {
        (void)cf_error_set(e, CF_E_MEMORY, NULL, NULL, "no room for what was asked");
        return create_failed(b, err, e, e);
    }

    /* Conversion, validation and Tier 0 inference, in that order and
       in one place. Everything that can go wrong has gone wrong by the
       time this returns, which is what lets every read afterwards be
       infallible. */
    /* A policy that names no source this build actually has means the
       key can never be set by anything, which is a typo rather than an
       intention. Checked here because this is where the sources are,
       and only when *none* of the named ones exists: naming a source
       that is present on some deployments and absent on others is
       legitimate, and failing on that would make the feature unusable
       for the case it exists for. */
    for (i = 0; i < c->defs.count; ++i) {
        const cf_def* d = &c->defs.defs[i];
        size_t        j;
        size_t        k;
        cf_bool       any = CF_FALSE;

        if ((d->policy == NULL) || c->defs.open_run) {
            continue; /* a source of the program's run may be the one named */
        }
        for (j = 0; (d->policy[j] != NULL) && !any; ++j) {
            for (k = 0; k < c->sv.count; ++k) {
                if ((c->sv.items[k] != NULL) && (c->sv.items[k]->name != NULL) &&
                    (strcmp(c->sv.items[k]->name, d->policy[j]) == 0)) {
                    any = CF_TRUE;
                    break;
                }
            }
        }
        if (!any) {
            char list[CF_MESSAGE_MAX];
            cf_policy_text(d->policy, list, sizeof list);
            (void)cf_error_set(e, CF_E_POLICY, d->key, NULL,
                               "the policy for '%s' names only %s, and this build "
                               "has none of them, so nothing could ever set it",
                               d->key, list);
            if (!cfi_errors_keep(b->errors, e)) {
                return create_failed(b, err, e, e);
            }
            k = cf_ks_lower_bound(&c->keys, d->key, strlen(d->key));
            if ((k < cf_ks_count(&c->keys)) &&
                (strcmp(cf_ks_at(&c->keys, k)->key, d->key) == 0)) {
                cfi_entry_fail(cf_ks_at_mut(&c->keys, k)); /* the policy's error */
            }
        }
    }

    {
        cfi_names names;

        names.of     = config_name_of;
        names.ctx    = &c->sv;
        names.ranks  = NULL;
        names.errors = b->errors;
        if (!cfi_defs_apply(&c->keys, &c->defs, &names, b->unknown, &c->report, e,
                            b->predicted)) {
            return create_failed(b, err, e, e);
        }
    }
    if ((b->missed != NULL) && !b->missed(c, b, CF_TRUE, e)) {
        return create_failed(b, err, e, e);
    }
    if ((b->errors != NULL) && (b->errors->count != 0u)) {
        b->tell(c, b->errors);
        cf_error_copy(e, &b->errors->first);
        cf_error_clear(&b->errors->first);
        b->errors = NULL; /* every one was handed over */
        return create_failed(b, err, e, e);
    }
    if (!config_chosen(c, e) || !config_places(c, e)) {
        return create_failed(b, err, e, e);
    }
    if (!config_number_texts(c)) {
        (void)cf_error_set(e, CF_E_MEMORY, NULL, NULL,
                           "no room for the numbers' texts");
        return create_failed(b, err, e, e);
    }
    if ((c->defs.fp_store != NULL) && !c->defs.fp_store(&c->defs, &c->keys, c->arena)) {
        (void)cf_error_set(e, CF_E_MEMORY, NULL, NULL, "no room for the fingerprint");
        return create_failed(b, err, e, e);
    }
    /* After the definitions, which may add keys. One more than the
       count, so an empty configuration still says it tracks. */
    if (b->track_reads != CF_FALSE) {
        c->reads = (cf_refcount*)cf_arena_calloc(
            c->arena, (cf_ks_count(&c->keys) + 1u) * sizeof(cf_refcount));
        if (c->reads == NULL) {
            (void)cf_error_set(e, CF_E_MEMORY, NULL, NULL, "no room to track reads");
            return create_failed(b, err, e, e);
        }
    }
    if (b->track_misreads != CF_FALSE) {
        c->misreads =
            (cf_misread_log*)cf_arena_calloc(c->arena, sizeof(cf_misread_log));
        if (c->misreads == NULL) {
            (void)cf_error_set(e, CF_E_MEMORY, NULL, NULL, "no room to track misreads");
            return create_failed(b, err, e, e);
        }
    }
    cf_error_clear(e);
    if (b->tell != NULL) {
        b->tell(c, b->errors);
    }
    if (b->missed != NULL) {
        (void)b->missed(c, b, CF_FALSE, e);
    }
    return c;
}

cf_bool cf_builder_predict(cf_builder* b, unsigned what) {
    cf_error e = CF_ERROR_INIT;

    if ((b == NULL) || b->failed) {
        return CF_FALSE;
    }
    if ((what & ~((unsigned)CF_PREDICT_LATER | (unsigned)CF_PREDICT_REFUSED)) != 0u) {
        (void)cf_error_set(&e, CF_E_POLICY, NULL, NULL,
                           "cf_builder_predict: no such prediction");
        builder_fail(b, &e);
        return CF_FALSE;
    }
    if ((what & (unsigned)CF_PREDICT_LATER) != 0u) {
        b->defs.open_run = CF_TRUE;
    }
    if ((what & (unsigned)CF_PREDICT_REFUSED) != 0u) {
        b->predicted = CF_TRUE;
        cf_builder_on_invalid(b, CF_INVALID_FALLBACK);
    }
    return CF_TRUE;
}

cf_config* cf_app(const char* name, int argc, char* const* argv, cf_error* err) {
    return cf_builder_create(cf_app_builder(name, argc, argv), err);
}

/* ------------------------------------------------------------------ *
 * Deriving
 *
 * A snapshot is immutable, so setting a value means building another
 * one. The derived configuration copies what it needs rather than
 * pointing into the original, so neither has to outlive the other -
 * which costs a pass over the key space and saves the caller a lifetime
 * to reason about.
 * ------------------------------------------------------------------ */

/* What the original's files were chosen by, copied: no source of the derived one's
   reads them, so the index is none. */
static cf_bool derive_choices(cf_builder* b, const config_choice* from) {
    config_choice** end = &b->choices;

    for (; from != NULL; from = from->next) {
        config_choice* to = (config_choice*)cf_arena_calloc(b->arena, sizeof *to);

        if (to == NULL) {
            return CF_FALSE;
        }
        to->source = (size_t)-1;
        to->key    = cf_arena_dup(b->arena, from->key, strlen(from->key));
        to->value  = (from->value != NULL)
                         ? cf_arena_dup(b->arena, from->value, strlen(from->value))
                         : NULL;
        if ((to->key == NULL) || ((from->value != NULL) && (to->value == NULL))) {
            return CF_FALSE;
        }
        *end = to;
        end  = &to->next;
    }
    return CF_TRUE;
}

/* A ghost of `o` in `b`: everything copied into the derived arena, so
   the original may be freed first. */
static cf_bool derive_ghost(cf_builder* b, const cf_source* o) {
    cf_source_vtable*    vt    = cf_arena_calloc(b->arena, sizeof *vt);
    const char*          path  = cf_source_path(o);
    const cfi_write_how* how   = config_write_how(o);
    cfi_overrides_ghost* ghost = NULL;
    cf_source*           s;
    cf_bool              ready = CF_TRUE;

    if (vt == NULL) {
        return CF_FALSE;
    }
    vt->size    = sizeof *vt;
    vt->kind    = cf_arena_dup(b->arena, o->vt->kind, strlen(o->vt->kind));
    vt->load    = config_ghost_load;
    vt->destroy = NULL;
    vt->path    = config_ghost_path;
    vt->write   = o->vt->write; /* through the path, which the ghost has */
    s           = builder_slot(b);
    /* A stand-in is written as the original is: with its lock, its wait and
       its attempts (D-188). */
    if (how != NULL) {
        ghost = (cfi_overrides_ghost*)cf_arena_calloc(b->arena, sizeof *ghost);
        if (ghost != NULL) {
            ghost->how = *how;
        }
        ready = (ghost != NULL) ? CF_TRUE : CF_FALSE;
    }
#if CF_WITH_WRITEBACK
    /* An overrides file's stand-in keeps the format it was given, a copy:
       the path alone may not name it (D-128). */
    if ((ghost != NULL) && (cfi_source_is_overrides_write(o) != CF_FALSE)) {
        const char* format = NULL;
        if (!cfi_source_overrides_format(o, &format)) {
            const cfi_overrides_ghost* original = o->ext;
            format                              = original->format;
        }
        if (format != NULL) {
            ghost->format = cf_arena_dup(b->arena, format, strlen(format));
            ready         = (ghost->format != NULL) ? CF_TRUE : CF_FALSE;
        }
    }
#endif
    if ((ready == CF_FALSE) || (s == NULL) || (vt->kind == NULL)) {
        return CF_FALSE;
    }
    (void)memset(s, 0, sizeof *s);
    s->vt   = vt;
    s->rank = o->rank;
    s->name = cf_arena_dup(b->arena, o->name, strlen(o->name));
    s->ref  = (path != NULL) ? cf_arena_dup(b->arena, path, strlen(path)) : NULL;
    s->ext  = ghost;
    if ((s->name == NULL) || ((path != NULL) && (s->ref == NULL))) {
        return CF_FALSE;
    }
    ++b->nsources;
    return CF_TRUE;
}

static cf_config* derive_onto(const cf_config* base, cf_arena* ar, cf_bool owns,
                              const char* source_name, const cf_pair* pairs,
                              size_t count, const cf_source* overlay, cf_error* err) {
    cf_builder*          b;
    const cf_rel*        rel;
    const cf_table_text* told;
    const cf_env_name*   own;
    const cf_argument*   given;
    const cf_decoder*    k;
    size_t               i;
    const char*          name;

    b = builder_on(ar, owns);
    if (b == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                           "no room to derive a configuration");
        return NULL;
    }

    /* Every candidate the base holds, not only the winners: dropping
       the losers would make explain() on the derived configuration say
       less than on the one it came from, which is the wrong direction
       for this library to move in. cf_builder_create loads them, before
       the sources, from here. */
    b->inherit              = base;
    b->document_depth       = base->keys.document_depth;
    b->document_write_depth = base->keys.document_write_depth;
    b->document_budget      = base->keys.document_budget;
    /* Copied: the change's source is named in every explain() of the
       derived configuration, which outlives the caller's string as it
       outlives the caller's pairs (whose values the load copies). */
    name = cf_arena_dup(ar, (source_name != NULL) ? source_name : "set",
                        strlen((source_name != NULL) ? source_name : "set"));
    if (name == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                           "no room to derive a configuration");
        cf_builder_abort(b);
        return NULL;
    }

    /* And the sources they came from, by name, rank, kind and file, so
       that the derived configuration explains itself as the original
       did. A source this derive is about to add again - a second change
       from "admin" - is left to the live one, or every key it does not
       set would be "admin: not present" twice. */
    for (i = 0; i < base->sv.count; ++i) {
        const cf_source* o = base->sv.items[i];
        if ((o == NULL) || (o->vt == NULL)) {
            continue;
        }
        if ((count > 0u) && (o->rank == CF_RANK_OVERRIDE) &&
            (strcmp(o->name, name) == 0)) {
            continue;
        }
        if (!derive_ghost(b, o)) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                               "no room for the inherited sources");
            cf_builder_abort(b);
            return NULL;
        }
    }

    /* And what it was allowed to write. A grant lost on deriving would
       make the change just made impossible to keep from the
       configuration that holds it. */
    for (i = 0; i < base->sv.count; ++i) {
        const cf_source* o = base->sv.items[i];
        if ((o == NULL) || !base->writable[i] ||
            ((count > 0u) && (o->rank == CF_RANK_OVERRIDE) &&
             (strcmp(o->name, name) == 0))) {
            continue;
        }
        (void)cf_builder_writable(b, o->name);
    }

    /* The overrides go in after the base, not before. Rank already puts
       them above everything, so the order looks irrelevant - and is
       not, because deriving twice gives two candidates at the same
       override rank and the later one has to win. Adding them first
       made the *inherited* override the later of the two, so a second
       change to the same key did nothing. */
    if (count > 0u) {
        if (overlay != NULL) {
            (void)cf_builder_source(b, overlay);
        } else {
            (void)cf_builder_memory(b, name, CF_RANK_OVERRIDE, pairs, count);
        }
    }

    /* The contract travels with it, or the derived configuration would
       accept values the original refused. */
    for (i = 0; i < base->defs.count; ++i) {
        if (!cf_builder_define(b, &base->defs.defs[i])) {
            (void)cf_error_set(err, CF_E_MEMORY, base->defs.defs[i].key, NULL,
                               "no room for the inherited definitions");
            cf_builder_abort(b);
            return NULL;
        }
    }
    for (rel = base->defs.relations; rel != NULL; rel = rel->next) {
        if (!cf_builder_relation(b, rel->kind, rel->key, rel->others, rel->count,
                                 rel->text, err)) {
            cf_builder_abort(b);
            return NULL;
        }
    }
    for (given = base->defs.arguments; given != NULL; given = given->next) {
        if (!cfi_defset_argument(&b->defs, given->key, given->turn, err)) {
            cf_builder_abort(b);
            return NULL;
        }
    }
    for (own = base->defs.env_names; own != NULL; own = own->next) {
        if (!cfi_defset_env_name(&b->defs, own->key, own->name, err)) {
            cf_builder_abort(b);
            return NULL;
        }
    }
    for (told = base->defs.texts; told != NULL; told = told->next) {
        if (!cfi_defset_table(&b->defs, told->name, told->text, err)) {
            cf_builder_abort(b);
            return NULL;
        }
    }
    b->defs.open_limit    = base->defs.open_limit;
    b->defs.pattern_steps = base->defs.pattern_steps;
    for (i = 0; i < base->defs.open_count; ++i) {
        (void)cf_builder_open(b, base->defs.open_prefixes[i]);
    }
    cf_builder_unknown(b, base->unknown);
    if (base->profile != NULL) {
        b->profile = cf_arena_dup(b->arena, base->profile, strlen(base->profile));
        if (b->profile == NULL) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for the profile");
            cf_builder_abort(b);
            return NULL;
        }
    }
    if (!derive_choices(b, base->choices)) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for a chosen file");
        cf_builder_abort(b);
        return NULL;
    }
    cf_builder_log(b, base->log, base->log_user, base->log_min);
    codecs_copy(b->codecs, base->codecs, base->ncodecs);
    b->ncodecs = base->ncodecs;
    /* Tracking travels, the reads do not: each snapshot records what
       was read through it. */
    b->track_reads    = (base->reads != NULL) ? CF_TRUE : CF_FALSE;
    b->keep_numbers   = (base->keys.number_text != NULL) ? CF_TRUE : CF_FALSE;
    b->numbers        = base->keys.numbers;
    b->track_misreads = (base->misreads != NULL) ? CF_TRUE : CF_FALSE;
    /* So does the digest key (D-85): a derived configuration's secrets
       are digested as the original's were. */
    if (base->defs.digest_key != NULL) {
        (void)cf_builder_digest_key(b, base->defs.digest_key, 16);
    }
    /* And the fingerprint's kind (D-184), or the program's own (D-185). */
    b->defs.fp_kind = base->defs.fp_kind;
    if (base->defs.digest_fn != NULL) {
        (void)cf_builder_digest_fn(b, base->defs.digest_fn);
    }
    /* And its decoders (D-300): a value that lost may win now. */
    for (k = base->defs.decoders; k != NULL; k = k->next) {
        (void)cf_builder_decoder(b, k->name, k->fn, k->user, k->flags);
    }
    /* And its sizing mode (D-175). */
    b->defs.sizing_mode = base->defs.sizing_mode;
    b->defs.sizing_cap  = base->defs.sizing_cap;

    return cf_builder_create(b, err);
}

cf_config* cf_derive(const cf_config* base, const char* source_name,
                     const cf_pair* pairs, size_t count, cf_error* err) {
    const cf_allocator* alloc;

    if (base == NULL) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "nothing to derive from");
        return NULL;
    }
    alloc = cf_arena_allocator(base->arena);
    if (alloc == NULL) {
        /* Built inside a caller's buffer, so there is no allocator to
           borrow and falling back to malloc would be the one thing a
           target with no heap cannot survive. */
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                           "this configuration was built in a fixed arena; derive "
                           "into one with cf_derive_in");
        return NULL;
    }
    return derive_onto(base, cf_arena_new(alloc, 0), CF_TRUE, source_name, pairs, count,
                       NULL, err);
}

cf_config* cf_derive_in(const cf_config* base, cf_arena* arena, const char* source_name,
                        const cf_pair* pairs, size_t count, cf_error* err) {
    if ((base == NULL) || (arena == NULL)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "nothing to derive from");
        return NULL;
    }
    return derive_onto(base, arena, CF_FALSE, source_name, pairs, count, NULL, err);
}

const cf_allocator* cfi_config_allocator(const cf_config* c) {
    return (c != NULL) ? cf_arena_allocator(c->arena) : NULL;
}

cf_config* cfi_config_keep_values(const cf_config* base, const cf_config* running,
                                  const char* const* keys, size_t count,
                                  cf_error* err) {
    const cf_allocator* alloc = cf_arena_allocator(base->arena);
    cf_arena*           ar;
    cf_keyspace*        values;
    cf_source           source;
    size_t              i;

    if (alloc == NULL) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                           "cannot keep restart values in a fixed-arena configuration");
        return NULL;
    }
    ar     = cf_arena_new(alloc, 0);
    values = (ar != NULL) ? (cf_keyspace*)cf_arena_alloc(ar, sizeof *values) : NULL;
    if (values == NULL) {
        cf_arena_free(ar);
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for running values");
        return NULL;
    }
    if (!cf_ks_init(values, ar, count)) {
        cf_arena_free(ar);
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for running values");
        return NULL;
    }
    for (i = 0; i < count; ++i) {
        size_t          n = strlen(keys[i]);
        const cf_value* v = cf_ks_get(cf_keys(running), keys[i], n);
        cf_bool         added;
        if (v == NULL) {
            (void)cf_error_set(err, CF_E_SOURCE, keys[i], NULL,
                               "running value is absent");
            cf_arena_free(ar);
            return NULL;
        }
        added = (cf_defset_list(&base->defs, keys[i], n) != NULL)
                    ? cfi_ks_add_pinned(values, keys[i], n, CF_RANK_OVERRIDE, v)
                    : cf_ks_add_resolved(values, keys[i], n, CF_RANK_OVERRIDE, v, NULL);
        if (!added) {
            (void)cf_error_set(err, CF_E_MEMORY, keys[i], NULL,
                               "no room for running values");
            cf_arena_free(ar);
            return NULL;
        }
    }
    if (!cf_ks_resolve(values) || !cf_source_snapshot(&source, "running", values)) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for running values");
        cf_arena_free(ar);
        return NULL;
    }
    source.rank = CF_RANK_OVERRIDE;
    return derive_onto(base, ar, CF_TRUE, "running", NULL, count, &source, err);
}

/* ------------------------------------------------------------------ *
 * Writing
 *
 * Three questions, in the order the specification asks them, and any
 * "no" refuses every item before one is written: can the source be
 * written, may this program write it, and would the contract accept
 * each value from it.
 *
 * The last is the read side's own answer, not a second set of rules:
 * the items become candidates from the target, at its rank, and the
 * contract is applied to them exactly as it is when the store is read
 * back. A value that would be rejected there is refused here, because
 * written it would sit in the store rejected on every start - and a
 * key whose policy leaves the store out is a lock an operator set,
 * which a program able to write past it would have lifted.
 * ------------------------------------------------------------------ */

/* Whether the key's policy leaves this source out: a lock, which is a
   policy refusal rather than a value the contract found wrong. */
static cf_bool write_locked(const cf_def* d, const char* name) {
    size_t j;

    if ((d == NULL) || (d->policy == NULL)) {
        return CF_FALSE;
    }
    for (j = 0; d->policy[j] != NULL; ++j) {
        if (strcmp(d->policy[j], name) == 0) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The items as the read side would see them from `s`. Required keys
   and strict invalidity are left out of the copy of the contract: the
   items are a few keys, not a configuration, and a refusal is reported
   here with the reason, not as the first failure the pass meets. */
static cf_bool write_authorized(const cf_config* c, const cf_source* s,
                                const cf_write_item* items, size_t count,
                                cf_error* err) {
    const cf_allocator* alloc = cf_arena_allocator(c->arena);
    cf_arena*           ar;
    cf_keyspace*        ks;
    cf_defset*          ds;
    cfi_names           names;
    cf_bool             ok = CF_TRUE;
    size_t              i;

    /* The write path is cold, and the store's own library allocates
       whatever this does; a configuration built in a fixed arena
       borrows the default allocator rather than growing that arena,
       which readers may be using. */
    ar = cf_arena_new((alloc != NULL) ? alloc : cf_default_allocator(), 0);
    ks = (ar != NULL) ? (cf_keyspace*)cf_arena_calloc(ar, sizeof *ks) : NULL;
    ds = (ar != NULL) ? (cf_defset*)cf_arena_calloc(ar, sizeof *ds) : NULL;
    if ((ks == NULL) || (ds == NULL) || !cf_ks_init(ks, ar, count + 1u) ||
        !cf_defset_init(ds, ar, c->defs.count + 1u)) {
        cf_arena_free(ar);
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room to check a write");
    }
    for (i = 0; ok && (i < c->defs.count); ++i) {
        cf_def d = c->defs.defs[i];
        d.flags &= ~(unsigned)CF_REQUIRED;
        d.on_invalid = CF_INVALID_FALLBACK;
        ok           = cf_define(ds, &d, err);
    }
    ds->open_limit = c->defs.open_limit;
    for (i = 0; ok && (i < c->defs.open_count); ++i) {
        ok = cf_defset_open(ds, c->defs.open_prefixes[i], err);
    }
    cf_defset_seal(ds);
    ds->partial = CF_TRUE;
    if (cfi_source_is_overrides_write(s) != CF_FALSE) {
        cfi_ks_limits(ks, c->keys.key_limit, c->keys.text_limit);
    }

    /* The items come from the target: the policy asks about it, not about
       the first source of its rank. */
    for (i = 0; i < c->sv.count; ++i) {
        if (c->sv.items[i] == s) {
            ks->loading = (int)i + 1;
        }
    }
    for (i = 0; ok && (i < count); ++i) {
        const char*   key = items[i].key;
        size_t        n   = (key != NULL) ? strlen(key) : 0;
        const cf_def* d;

        if (!cfi_key_valid_n(key, n, cfi_ks_key_limit(ks))) {
            ok = cf_error_set(err, CF_E_KEY, key, s->name, "'%s' is not a valid key",
                              (key != NULL) ? key : "");
            break;
        }
        if ((items[i].op != CF_WRITE_SET) && (items[i].op != CF_WRITE_DELETE)) {
            ok = cf_error_set(err, CF_E_CAPABILITY, key, s->name,
                              "'%s': %u is not a write operation (CF_WRITE_SET, "
                              "CF_WRITE_DELETE)",
                              key, items[i].op);
            break;
        }
        if (items[i].op == CF_WRITE_DELETE) {
            continue; /* no value to hold to the contract */
        }
        d = cf_defset_find(&c->defs, key, n);
        if ((d != NULL) && ((d->flags & CF_TRANSIENT) != 0u)) {
            /* A command, not a setting: written, it would run again on
               every start. */
            ok = cf_error_set(err, CF_E_VALIDATE, key, s->name,
                              "'%s' is a command, not a setting, and is not written",
                              key);
            break;
        }
        if (!cf_ks_add(ks, key, n, s->rank, &items[i].value, s->name)) {
            ok = cf_error_set(err, CF_E_MEMORY, key, s->name,
                              "no room to check a write");
        }
    }
    if (ok && !cf_ks_resolve(ks)) {
        ok = cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room to check a write");
    }
    if (ok != CF_FALSE) {
        names.of     = config_name_of;
        names.ctx    = &c->sv;
        names.ranks  = NULL;
        names.errors = NULL;
        ok           = cfi_defs_apply(ks, ds, &names, c->unknown, NULL, err, CF_FALSE);
    }
    for (i = 0; ok && (i < cf_ks_count(ks)); ++i) {
        const cf_entry*     e = cf_ks_at(ks, i);
        const cf_candidate* k;

        for (k = e->chain; k != NULL; k = k->next) {
            if (k->outcome == CF_OUT_REJECTED) {
                const cf_def* d   = cf_defset_find(&c->defs, e->key, e->keylen);
                const char*   why = (k->reason != NULL) ? k->reason : "refused";
                cf_code code = write_locked(d, s->name) ? CF_E_POLICY : CF_E_VALIDATE;

                ok = cf_error_set(err, code, e->key, s->name,
                                  "'%s' is not written to '%s': %s", e->key, s->name,
                                  why);
                break;
            }
        }
    }
    cf_arena_free(ar);
    return ok;
}

/* Only an existing contributing element has an unambiguous local
   coordinate. A count-free source instead writes final-index patches.
   Item constraints are shared by every index, so mapping cannot change
   the authorization just checked. */
static cf_bool write_local_keys(const cf_config* c, const cf_source* s,
                                const cf_write_item* items, size_t count,
                                cf_arena** storage, const cf_write_item** local,
                                cf_error* err) {
    cf_write_item* mapped = NULL;
    size_t         i;
    for (i = 0; i < count; ++i) {
        const char*         key = items[i].key;
        size_t              n   = strlen(key);
        const cf_def*       d   = cf_defset_list(&c->defs, key, n);
        const cf_entry*     length;
        const cf_entry*     element;
        const cf_candidate* candidate;
        const char*         original;
        const char*         suffix;
        size_t              rootlen;
        char                physical[CF_KEY_MAX];
        cf_bool             contributes = CF_FALSE;
        if ((d == NULL) || (d->list_mode != CF_LIST_APPEND)) {
            continue;
        }
        rootlen = strlen(d->key);
        if ((n <= (rootlen + 1u)) || !cf_is_digit((unsigned char)key[rootlen + 1u]) ||
            (cf_defset_find(&c->defs, key, n) == NULL)) {
            return cf_error_set(err, CF_E_CAPABILITY, key, s->name,
                                "append list structure requires a source-local edit; "
                                "cf_write addresses existing final indices");
        }
        element = cf_ks_find(&c->keys, key, n);
        if ((element == NULL) || (element->selected == NULL)) {
            return cf_error_set(err, CF_E_CAPABILITY, key, s->name,
                                "'%s' is not an existing appended element", key);
        }
        n      = cf_fmt(physical, sizeof physical, "%s.count", d->key);
        length = cf_ks_find(&c->keys, physical, n);
        for (candidate = (length != NULL) ? length->chain : NULL; candidate != NULL;
             candidate = candidate->next) {
            if (((candidate->flags & CF_CAND_LIST_RESULT) == 0u) &&
                (cfi_cand_source(&c->sv, candidate) == s)) {
                contributes = CF_TRUE;
                break;
            }
        }
        if (!contributes) {
            continue;
        }
        if (items[i].op == CF_WRITE_DELETE) {
            return cf_error_set(err, CF_E_CAPABILITY, key, s->name,
                                "removing an appended element requires a source-local "
                                "edit of the list and its count");
        }
        for (candidate = element->chain; candidate != NULL;
             candidate = candidate->next) {
            if (cf_outcome_can_win(candidate->outcome) &&
                (cfi_cand_source(&c->sv, candidate) == s)) {
                break;
            }
        }
        if (candidate == NULL) {
            return cf_error_set(err, CF_E_CAPABILITY, key, s->name,
                                "'%s' does not contribute this appended element",
                                s->name);
        }
        original = cf_ks_original_key(&c->keys, candidate);
        if (original == NULL) {
            continue;
        }
        suffix = strrchr(original, '.');
        if ((suffix == NULL) || (cf_fmt(physical, sizeof physical, "%s%s", d->key,
                                        suffix) >= sizeof physical)) {
            return cf_error_set(err, CF_E_KEY, key, s->name,
                                "the source-local list key exceeds the key limit");
        }
        if (strcmp(key, physical) == 0) {
            continue;
        }
        if (mapped == NULL) {
            const cf_allocator* alloc = cf_arena_allocator(c->arena);
            *storage =
                cf_arena_new((alloc != NULL) ? alloc : cf_default_allocator(), 0);
            if ((*storage != NULL) && (count <= ((size_t)-1 / sizeof *mapped))) {
                mapped =
                    (cf_write_item*)cf_arena_alloc(*storage, count * sizeof *mapped);
            }
            if (mapped == NULL) {
                return cf_error_set(err, CF_E_MEMORY, key, s->name,
                                    "no room to map appended list indices");
            }
            (void)memcpy(mapped, items, count * sizeof *mapped);
            *local = mapped;
        }
        {
            cf_write_item* slot = mapped + i; /* mapped holds count, i < count */
            slot->key           = cf_arena_dup(*storage, physical, strlen(physical));
            if (slot->key == NULL) {
                return cf_error_set(err, CF_E_MEMORY, key, s->name,
                                    "no room to map appended list indices");
            }
        }
    }
    return CF_TRUE;
}

const cf_keyspace* cfi_config_keys(const cf_config* c) {
    return &c->keys;
}

const cf_source* cfi_config_named(const cf_config* c, const char* name) {
    size_t i;

    for (i = 0; i < c->sv.count; ++i) {
        if ((c->sv.items[i]->name != NULL) &&
            (strcmp(c->sv.items[i]->name, name) == 0)) {
            return c->sv.items[i];
        }
    }
    return NULL;
}

const cf_source* cfi_config_gave(const cf_config* c, const cf_candidate* k) {
    return (k->source != (int)CF_RANK_DEFAULT) ? cfi_cand_source(&c->sv, k) : NULL;
}

/* Whether the text is a path that the working directory has no part in. */
static cf_bool place_full(const cf_text* t) {
    cf_bool full = ((t->n == 0u) || place_sep(t->p[0])) ? CF_TRUE : CF_FALSE;

#if CF_PLATFORM_WIN32
    if ((t->n > 1u) && (t->p[1] == ':')) {
        full = CF_TRUE;
    }
#endif
    return full;
}

cf_bool cfi_config_rewrite(const cf_config* c, cf_arena* ar, const char* key,
                           const cf_candidate* k, const cf_source* to,
                           const char** text, cf_value* value) {
    const cf_bool here = (cfi_cand_source(&c->sv, k) == to) ? CF_TRUE : CF_FALSE;
    const cf_def* d    = cf_defset_find(&c->defs, key, strlen(key));
    char          dir[CF_PATH_MAX];

    *text = NULL;
    if ((here == CF_FALSE) && (d != NULL) &&
        ((d->flags & (unsigned)CF_FILE_RELATIVE) != 0u) &&
        (value->type == CF_TYPE_TEXT) && !place_full(&value->u.t)) {
        /* Its directory is another's, or none: the file it goes to has its own. */
        char*  p;
        size_t n;

        if (!cf_platform_cwd(dir, sizeof dir)) {
            return CF_FALSE;
        }
        n = strlen(dir);
        p = (char*)cf_arena_alloc(ar, n + value->u.t.n + 2u);
        if (p == NULL) {
            return CF_FALSE;
        }
        (void)memcpy(p, dir, n);
        if ((n > 0u) && !place_sep(dir[n - 1u])) {
            p[n] = '/';
            ++n;
        }
        (void)memcpy(&p[n], value->u.t.p, value->u.t.n);
        p[n + value->u.t.n] = '\0';
        cf_value_text(value, p, n + value->u.t.n);
    } else if ((here != CF_FALSE) ||
               ((k->flags & (CF_CAND_EXPR | CFI_CAND_PLACED)) == 0u)) {
        *text = k->written;
    } else {
        /* An expression is one where its source says so, and a path that has its
           file's directory in front is another beside another file: the value. */
    }
    return CF_TRUE;
}

/* The items as the source gets them, each with its text as it was written. */
static cf_bool write_raw(const cf_source* s, const cf_write_item* items,
                         const cfi_as_written* raws, size_t count, cf_arena** storage,
                         const cf_write_item** out, cf_error* err) {
    const cf_bool  file = cfi_source_is_overrides_write(s);
    cf_write_item* made;
    size_t         i;

    if (*storage == NULL) {
        *storage = cf_arena_new(NULL, 0);
    }
    made = (*storage != NULL)
               ? (cf_write_item*)cf_arena_calloc(*storage, (count + 1u) * sizeof *made)
               : NULL;
    if (made == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, s->name, "no room for the change");
    }
    for (i = 0; i < count; ++i) {
        made[i] = items[i];
        if (items[i].op != CF_WRITE_SET) {
            continue;
        }
        if (raws[i].length != CF_FALSE) {
            if (file != CF_FALSE) {
                made[i].op = CFI_WRITE_LENGTH;
            }
        } else if (raws[i].text != NULL) {
            cf_value_text(&made[i].value, raws[i].text, strlen(raws[i].text));
            if (file != CF_FALSE) {
                made[i].op = CFI_WRITE_RAW;
            }
        } else {
            /* its value */
        }
    }
    *out = made;
    return CF_TRUE;
}

cf_bool cf_write(const cf_config* c, const char* target, const cf_write_item* items,
                 size_t count, const char* meta, cf_error* err) {
    return cfi_write(c, target, items, NULL, count, meta, err);
}

cf_bool cfi_write(const cf_config* c, const char* target, const cf_write_item* items,
                  const cfi_as_written* raws, size_t count, const char* meta,
                  cf_error* err) {
    const cf_source*     s       = NULL;
    cf_bool              granted = CF_FALSE;
    cf_bool              ok;
    cf_arena*            storage = NULL;
    const cf_write_item* local   = items;
    size_t               i;

    if (err != NULL) {
        cf_error_clear(err);
    }
    if ((c == NULL) || (target == NULL) || ((items == NULL) && (count > 0u))) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "nothing to write, or nowhere to write it");
    }
    for (i = 0; (i < c->sv.count) && !granted; ++i) {
        const cf_source* o = c->sv.items[i];
        if ((o != NULL) && (o->name != NULL) && (strcmp(o->name, target) == 0)) {
            s       = o;
            granted = c->writable[i];
        }
    }
    if (s == NULL) {
        return cf_error_set(err, CF_E_SOURCE, NULL, target,
                            "this configuration has no source named '%s'", target);
    }
    /* What it can do, then what it may. */
    if ((s->vt == NULL) || (s->vt->write == NULL)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, target,
                            "'%s' is a %s source, which cannot be written: a running "
                            "program's changes go to a store",
                            target, (s->vt != NULL) ? s->vt->kind : "?");
    }
    if (!granted) {
        return cf_error_set(err, CF_E_POLICY, NULL, target,
                            "'%s' may not be written: nothing granted it "
                            "(cf_builder_writable)",
                            target);
    }
    if (!write_authorized(c, s, items, count, err)) {
        return CF_FALSE;
    }
    ok = write_local_keys(c, s, items, count, &storage, &local, err);
    if ((ok != CF_FALSE) && (raws != NULL)) {
        ok = write_raw(s, local, raws, count, &storage, &local, err);
    }
    if (ok != CF_FALSE) {
        if (cfi_source_is_overrides_write(s) != CF_FALSE) {
            ok = cfi_overrides_write(s, &c->keys, local, count, meta, NULL, NULL, err);
        } else {
            ok = s->vt->write(s, local, count, meta, err);
        }
    }
    cf_arena_free(storage);
    return ok;
}

/* ------------------------------------------------------------------ *
 * Change notification
 *
 * A pollable question, not a callback. A library that owns a thread and
 * calls you back has made a threading decision that belongs to the
 * caller, and calling back while that caller reads is the race the
 * threading contract exists to avoid.
 *
 * Reload is a rebuild: run the builder again and swap. The old snapshot
 * stays valid for as long as anybody holds it, so enabling this changes
 * no contract - which the design expected to be the one real conflict
 * between the simple and the capable tiers, and is not, because
 * snapshots became immutable and counted for other reasons.
 * ------------------------------------------------------------------ */

size_t cf_watch_count(const cf_config* c) {
    return (c != NULL) ? c->watch_count : 0;
}

const char* cf_watch_path(const cf_config* c, size_t i) {
    if ((c == NULL) || (i >= c->watch_count)) {
        return NULL;
    }
    return c->watch_paths[i];
}

cf_bool cf_changed(const cf_config* c) {
    size_t i;

    if (c == NULL) {
        return CF_FALSE;
    }
    for (i = 0; i < c->watch_count; ++i) {
        cf_stamp now;
        (void)cf_platform_stamp(c->watch_paths[i], &now);
        /* Appearing and disappearing are both changes: an optional file
           that was missing and now is not is exactly the case somebody
           wants to be told about. */
        if ((now.present != c->watch_stamps[i].present) ||
            (now.mtime != c->watch_stamps[i].mtime) ||
            (now.size != c->watch_stamps[i].size)) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* The watcher is the platform's object under a public name. Nothing is
   added on top of it, so there is nothing here to keep in step. */
cf_watcher* cf_watcher_open(const cf_config* c, const cf_allocator* a, cf_error* err) {
    if (c == NULL) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                           "no configuration to watch");
        return NULL;
    }
    if (c->watch_count == 0u) {
        /* A handle that can never be signalled would let a loop wait
           forever on it and look healthy doing so. */
        (void)cf_error_set(
            err, CF_E_CAPABILITY, NULL, NULL,
            "this configuration was read from no file, so nothing can change "
            "under it");
        return NULL;
    }
    if (a == NULL) {
        a = cf_default_allocator();
    }
    return cf_platform_wake_open(c->watch_paths, c->watch_count, a, err);
}

int cf_watcher_fd(const cf_watcher* w) {
    return cf_platform_wake_fd(w);
}

void* cf_watcher_handle(const cf_watcher* w) {
    return cf_platform_wake_handle(w);
}

cf_bool cf_watcher_drain(cf_watcher* w) {
    return cf_platform_wake_drain(w);
}

int cf_watcher_wait(cf_watcher* w, long timeout_ms) {
    return cf_platform_wake_wait(w, timeout_ms);
}

void cf_watcher_close(cf_watcher* w) {
    cf_platform_wake_close(w);
}

void cf_config_ref(cf_config* c) {
    if (c != NULL) {
        (void)cf_ref_inc(&c->refs);
    }
}

void cf_config_free(cf_config* c) {
    if (c == NULL) {
        return;
    }
    /* The config lives inside the arena it releases, so the count has
       to be decremented before anything is freed and its result read
       from a local. Touching c after the free is a use-after-free of
       the object doing the freeing. */
    if ((cf_ref_dec(&c->refs) == 0) && c->owns_arena) {
        cf_arena_free(c->arena);
    }
}

/* ------------------------------------------------------------------ *
 * Reading
 * ------------------------------------------------------------------ */

/* Was this typed read one the contract does not have (D-121)? Called
   only when the configuration tracks and the read asks for a value. */
static void misread_judge(const cf_config* c, const char* key, size_t keylen,
                          cf_type want, const cf_entry* e) {
    const cf_def*   d = cf_defset_find(&c->defs, key, keylen);
    const cf_value* v =
        ((e != NULL) && (e->selected != NULL)) ? &e->selected->value : NULL;

    if ((d == NULL) && (c->defs.count > 0u) &&
        !cf_defset_is_open(&c->defs, key, keylen)) {
        cfi_misread_record(c->misreads, key, keylen, CF_MISREAD_UNDEFINED, want,
                           CF_TYPE_NULL);
    } else if (v != NULL) {
        if (v->type != want) {
            cfi_misread_record(c->misreads, key, keylen, CF_MISREAD_TYPE, want,
                               v->type);
        }
    } else if ((d != NULL) && (d->list_mode == CF_LIST_NONE) && (d->type != want)) {
        cfi_misread_record(c->misreads, key, keylen, CF_MISREAD_TYPE, want, d->type);
    } else {
        /* every other case needs nothing */
    }
}

/* `want` is the type the read asks for; CF_TYPE_NULL for a probe, which
   judges nothing. */
static const cf_value* lookup_as(const cf_config* c, const char* key, cf_type want) {
    const cf_entry* e;
    size_t          keylen;

    if ((c == NULL) || (key == NULL)) {
        return NULL;
    }
    keylen = strlen(key);
    e      = cf_ks_find(&c->keys, key, keylen);
    if ((c->misreads != NULL) && (want != CF_TYPE_NULL)) {
        misread_judge(c, key, keylen, want, e);
    }
    if (e == NULL) {
        return NULL;
    }
    if (c->reads != NULL) {
        cf_refcount* flag = &c->reads[e - c->keys.entries];
        if (cf_ref_get(flag) == 0) {
            (void)cf_ref_inc(flag);
        }
    }
    return (e->selected != NULL) ? &e->selected->value : NULL;
}

cf_bool cf_get_bool(const cf_config* c, const char* key, cf_bool fallback) {
    const cf_value* v = lookup_as(c, key, CF_TYPE_BOOL);
    return ((v != NULL) && (v->type == CF_TYPE_BOOL)) ? v->u.b : fallback;
}

cf_i64 cf_get_int(const cf_config* c, const char* key, cf_i64 fallback) {
    const cf_value* v = lookup_as(c, key, CF_TYPE_INT);
    return ((v != NULL) && (v->type == CF_TYPE_INT)) ? v->u.i : fallback;
}

const char* cf_get_text(const cf_config* c, const char* key, const char* fallback) {
    const cf_value* v = lookup_as(c, key, CF_TYPE_TEXT);
    return ((v != NULL) && (v->type == CF_TYPE_TEXT)) ? v->u.t.p : fallback;
}

const char* cf_get_text_n(const cf_config* c, const char* key, size_t* len,
                          const char* fallback) {
    const cf_value* v = lookup_as(c, key, CF_TYPE_TEXT);

    if ((v != NULL) && (v->type == CF_TYPE_TEXT)) {
        if (len != NULL) {
            *len = v->u.t.n;
        }
        return v->u.t.p;
    }
    if (len != NULL) {
        *len = (fallback != NULL) ? strlen(fallback) : 0;
    }
    return fallback;
}

const char* cf_get_number_text(const cf_config* c, const char* key, size_t* len) {
    const cf_value*     v;
    const cf_candidate* sc;
    const char*         lit;

    if ((c == NULL) || (key == NULL) ||
        ((c->keys.number_text == NULL) &&
         ((c->keys.numbers & CF_NUMBERS_TEXT) == 0u))) {
        return NULL;
    }
    v = lookup_as(c, key, CF_TYPE_NULL);
    if ((v == NULL) || ((v->type != CF_TYPE_INT) && (v->type != CF_TYPE_REAL) &&
                        (v->type != CF_TYPE_TEXT))) {
        return NULL;
    }
    {
        const cf_entry* e = cf_ks_find(&c->keys, key, strlen(key));
        sc                = (e != NULL) ? e->selected : NULL;
    }
    if ((sc == NULL) || (&sc->value != v)) {
        return NULL; /* a value that is not the selected candidate's */
    }
    if (v->type == CF_TYPE_TEXT) {
        /* A number past the range is its literal; other text is none. */
        lit = ((sc->flags & CF_CAND_NUMBER_TEXT) != 0u) ? v->u.t.p : NULL;
    } else {
        lit = cfi_ks_number_text(&c->keys, sc, NULL);
    }
    if ((lit != NULL) && (len != NULL)) {
        *len = strlen(lit);
    }
    return lit;
}

#if CF_WITH_REAL
double cf_get_real(const cf_config* c, const char* key, double fallback) {
    const cf_value* v = lookup_as(c, key, CF_TYPE_REAL);
    return (v != NULL && v->type == CF_TYPE_REAL) ? v->u.r : fallback;
}
#endif

cf_code cfi_config_value(const cf_config* c, const char* key, cf_type want,
                         const cf_value** out) {
    const cf_value* v = lookup_as(c, key, want);

    if (v == NULL) {
        return CF_E_KEY;
    }
    if (v->type != want) {
        return CF_E_CONVERT;
    }
    *out = v;
    return CF_OK;
}

cf_code cf_try_bool(const cf_config* c, const char* key, cf_bool* out) {
    const cf_value* v = NULL;
    cf_code         r = cfi_config_value(c, key, CF_TYPE_BOOL, &v);
    if ((r == CF_OK) && (out != NULL)) {
        *out = v->u.b;
    }
    return r;
}

cf_code cf_try_int(const cf_config* c, const char* key, cf_i64* out) {
    const cf_value* v = NULL;
    cf_code         r = cfi_config_value(c, key, CF_TYPE_INT, &v);
    if ((r == CF_OK) && (out != NULL)) {
        *out = v->u.i;
    }
    return r;
}

cf_code cf_try_text(const cf_config* c, const char* key, const char** out,
                    size_t* len) {
    const cf_value* v = NULL;
    cf_code         r = cfi_config_value(c, key, CF_TYPE_TEXT, &v);
    if (r == CF_OK) {
        if (out != NULL) {
            *out = v->u.t.p;
        }
        if (len != NULL) {
            *len = v->u.t.n;
        }
    }
    return r;
}

#if CF_WITH_REAL
cf_code cf_try_real(const cf_config* c, const char* key, double* out) {
    const cf_value* v = NULL;
    cf_code         r = cfi_config_value(c, key, CF_TYPE_REAL, &v);
    if (r == CF_OK && out != NULL) {
        *out = v->u.r;
    }
    return r;
}
#endif

cf_type cf_type_of(const cf_config* c, const char* key) {
    const cf_value* v = lookup_as(c, key, CF_TYPE_NULL);
    return (v != NULL) ? v->type : CF_TYPE_NULL;
}

cf_bool cf_has(const cf_config* c, const char* key) {
    return (lookup_as(c, key, CF_TYPE_NULL) != NULL) ? CF_TRUE : CF_FALSE;
}

cf_bool cf_tracks_misreads(const cf_config* c) {
    return ((c != NULL) && (c->misreads != NULL)) ? CF_TRUE : CF_FALSE;
}

size_t cf_misreads(const cf_config* c) {
    return ((c != NULL) && (c->misreads != NULL)) ? cfi_misread_count(c->misreads) : 0;
}

cf_bool cf_misread_at(const cf_config* c, size_t i, const char** key,
                      cf_misread_kind* kind, cf_type* wanted, cf_type* found) {
    const cf_misread_slot* s;

    if ((c == NULL) || (c->misreads == NULL)) {
        return CF_FALSE;
    }
    s = cfi_misread_at(c->misreads, i);
    if (s == NULL) {
        return CF_FALSE;
    }
    if (key != NULL) {
        *key = s->key;
    }
    if (kind != NULL) {
        *kind = (cf_misread_kind)s->kind;
    }
    if (wanted != NULL) {
        *wanted = (cf_type)s->wanted;
    }
    if (found != NULL) {
        *found = (cf_type)s->found;
    }
    return CF_TRUE;
}

cf_bool cf_tracks_reads(const cf_config* c) {
    return ((c != NULL) && (c->reads != NULL)) ? CF_TRUE : CF_FALSE;
}

cf_bool cf_was_read(const cf_config* c, const char* key) {
    const cf_entry* e;

    if ((c == NULL) || (c->reads == NULL) || (key == NULL)) {
        return CF_FALSE;
    }
    e = cf_ks_find(&c->keys, key, strlen(key));
    return ((e != NULL) && (cf_ref_get(&c->reads[e - c->keys.entries]) != 0))
               ? CF_TRUE
               : CF_FALSE;
}

size_t cf_read_count(const cf_config* c) {
    size_t i;
    size_t n = 0;

    if ((c == NULL) || (c->reads == NULL)) {
        return 0;
    }
    for (i = 0; i < cf_ks_count(&c->keys); ++i) {
        if (cf_ref_get(&c->reads[i]) != 0) {
            ++n;
        }
    }
    return n;
}

/* ------------------------------------------------------------------ *
 * Diagnostics
 * ------------------------------------------------------------------ */

static size_t explain_with(const cf_config* c, const cf_defset* ds, const char* key,
                           char* buf, size_t cap) {
    cf_iter it;
    size_t  n;

    if ((c == NULL) || (key == NULL)) {
        if ((buf != NULL) && (cap > 0u)) {
            buf[0] = '\0';
        }
        return 0;
    }
    n = cf_ks_explain_redacted(&c->keys, &c->sv, ds, key, strlen(key), buf, cap);
    if ((n == 0u) && (key[0] != '\0')) {
        /* A list or a table: each key it holds. */
        cf_bool more = cf_iter_keys(&it, c, key);

        while (more && cf_iter_next(&it)) {
            const size_t at = n + ((n != 0u) ? 1u : 0u);

            if ((n != 0u) && (buf != NULL) && (at < cap)) {
                buf[n]  = '\n';
                buf[at] = '\0';
            }
            n = at + cf_ks_explain_redacted(&c->keys, &c->sv, ds, it.key, it.keylen,
                                            (at < cap) ? (buf + at) : NULL,
                                            (at < cap) ? (cap - at) : 0u);
        }
    }
    if ((n == 0u) && (key[0] != '\0')) {
        /* Nothing gives it, and that is the answer. */
        const cf_def* nearest  = NULL;
        size_t        distance = 0;

        n = cf_fmt_append(buf, (buf != NULL) ? cap : 0u, 0u, "%s: ", key);
        if (cf_defset_find(&c->defs, key, strlen(key)) != NULL) {
            return cf_fmt_append(buf, (buf != NULL) ? cap : 0u, n,
                                 "defined, and no source gives it a value\n");
        }
        n       = cf_fmt_append(buf, (buf != NULL) ? cap : 0u, n,
                                "not defined and not given");
        nearest = cf_defset_nearest(&c->defs, key, strlen(key), &distance);
        if (nearest != NULL) {
            n = cf_fmt_append(buf, (buf != NULL) ? cap : 0u, n, " (did you mean '%s'?)",
                              nearest->key);
        }
        n = cf_fmt_append(buf, (buf != NULL) ? cap : 0u, n, "\n");
    }
    return n;
}

size_t cf_explain(const cf_config* c, const char* key, char* buf, size_t cap) {
    return explain_with(c, (c != NULL) ? &c->defs : NULL, key, buf, cap);
}

size_t cf_explain_revealed(const cf_config* c, const char* key, char* buf, size_t cap) {
    return explain_with(c, NULL, key, buf, cap); /* no definition, no secret */
}

const char* cf_where(const cf_config* c, const char* key) {
    const cf_entry* e = NULL;
    const char*     at;

    if ((c != NULL) && (key != NULL)) {
        e = cf_ks_find(&c->keys, key, strlen(key));
    }
    if ((e == NULL) || (e->selected == NULL)) {
        return NULL;
    }
    at = e->selected->at;
    if (at == NULL) {
        at = config_name_of(&c->sv, e->selected);
    }
    return (at != NULL) ? at : "?";
}

size_t cf_inspect(const cf_config* c, char* buf, size_t cap) {
    if (c == NULL) {
        if ((buf != NULL) && (cap > 0u)) {
            buf[0] = '\0';
        }
        return 0;
    }
    return cf_ks_inspect_redacted(&c->keys, &c->sv, &c->defs, buf, cap);
}

size_t cf_schema(const cf_config* c, const char* title, char* buf, size_t cap) {
    cf_error e = CF_ERROR_INIT;

    if (c == NULL) {
        if ((buf != NULL) && (cap > 0u)) {
            buf[0] = '\0';
        }
        return 0;
    }
    return cf_schema_write(&c->defs, title,
                           (c->unknown == CF_UNKNOWN_REJECT) ? CF_TRUE : CF_FALSE, buf,
                           cap, &e);
}

cf_u64 cf_digest(const cf_config* c) {
    return (c != NULL) ? cf_ks_digest(&c->keys) : 0;
}

cf_u64 cf_fingerprint(const cf_config* c) {
    return cf_defset_fingerprint((c != NULL) ? &c->defs : NULL,
                                 (c != NULL) ? &c->keys : NULL);
}

size_t cf_fingerprint_format(cf_u64 fp, char* buf, size_t cap) {
    return cf_ks_digest_text(fp, buf, cap);
}

size_t cf_fingerprint_text(const cf_config* c, char* buf, size_t cap) {
    return (c == NULL) ? cf_ks_digest_text(cf_fingerprint_seed(), buf, cap)
                       : cf_defset_fingerprint_text(&c->defs, &c->keys, buf, cap);
}

size_t cf_count(const cf_config* c) {
    return (c != NULL) ? cf_ks_count(&c->keys) : 0;
}

cf_bool cf_key_info_at(const cf_config* c, size_t i, cf_key_info* k) {
    static const cf_key_info none;
    const cf_entry*          e;
    const cf_source*         s;
    const cf_def*            d;

    if ((c == NULL) || (k == NULL) || (i >= cf_ks_count(&c->keys))) {
        return CF_FALSE;
    }
    e         = cf_ks_at(&c->keys, i);
    *k        = none;
    k->key    = e->key;
    k->keylen = e->keylen;
    if (e->selected != NULL) {
        s             = cfi_cand_source(&c->sv, e->selected);
        k->value      = &e->selected->value;
        k->source     = (s != NULL) ? s->name : NULL;
        k->at         = e->selected->at;
        k->rank       = e->selected->source;
        k->is_default = (k->rank == (int)CF_RANK_DEFAULT) ? CF_TRUE : CF_FALSE;
    } else {
        k->refused = (e->chain != NULL) ? CF_TRUE : CF_FALSE;
    }
    d = cf_defset_find(&c->defs, e->key, e->keylen);
    if (d != NULL) {
        k->secret = ((d->flags & CF_SENSITIVE) != 0u) ? CF_TRUE : CF_FALSE;
    } else if (e->chain != NULL) {
        k->secret =
            ((e->chain->flags & CF_CAND_SECRET_LIKE) != 0u) ? CF_TRUE : CF_FALSE;
    } else {
        /* a name that nothing is known of */
    }
    return CF_TRUE;
}

cf_bool cf_is_array_length(const cf_config* c, const char* key) {
    static const char tail[] = ".count";
    const size_t      tn     = sizeof(tail) - 1u;
    const size_t      n      = (key != NULL) ? strlen(key) : 0u;

    if ((c == NULL) || (n <= tn) || (strcmp(&key[n - tn], tail) != 0)) {
        return CF_FALSE;
    }
    return cfi_ks_is_array(&c->keys, key, n - tn);
}

const cf_apply_report* cf_apply_stats(const cf_config* c) {
    return (c != NULL) ? &c->report : NULL;
}

const cf_source_view* cf_sources(const cf_config* c) {
    return (c != NULL) ? &c->sv : NULL;
}

const cf_defset* cf_defs(const cf_config* c) {
    return (c != NULL) ? &c->defs : NULL;
}

size_t cf_explain_json(const cf_config* c, const char* key, cf_report_mode mode,
                       char* buf, size_t cap) {
    if ((c == NULL) || (key == NULL)) {
        if ((buf != NULL) && (cap > 0u)) {
            buf[0] = '\0';
        }
        return 0;
    }
    return cf_report_key_write(&c->keys, &c->defs, &c->sv, key, strlen(key), mode, buf,
                               cap);
}

size_t cf_report(const cf_config* c, const cf_report_info* info, char* buf,
                 size_t cap) {
    if (c == NULL) {
        if ((buf != NULL) && (cap > 0u)) {
            buf[0] = '\0';
        }
        return 0;
    }
    if ((c->profile != NULL) &&
        ((info == NULL) ||
         ((info->size >= (offsetof(cf_report_info, profile) + sizeof(const char*))) &&
          (info->profile == NULL)))) {
        /* The library knows the profile; a caller's own, above, wins. */
        cf_report_info own = CF_REPORT_INFO_INIT;

        if (info != NULL) {
            /* Only as far as the caller's struct reaches (an older caller's
               is shorter), and `own` says so. */
            size_t n = (info->size < sizeof own) ? info->size : sizeof own;

            (void)memcpy(&own, info, n);
            own.size = n;
        }
        own.profile = c->profile;
        return cfi_report_reads(&c->keys, &c->defs, &c->sv, &own, c->reads, c->misreads,
                                buf, cap);
    }
    return cfi_report_reads(&c->keys, &c->defs, &c->sv, info, c->reads, c->misreads,
                            buf, cap);
}

const cf_keyspace* cf_keys(const cf_config* c) {
    return (c != NULL) ? &c->keys : NULL;
}

const char* cf_log_level_name(cf_log_level level) {
    switch (level) {
    case CF_LOG_DEBUG:
        return "debug";
    case CF_LOG_INFO:
        return "info";
    case CF_LOG_WARN:
        return "warn";
    case CF_LOG_ERROR:
        return "error";
    }
    return "?";
}
