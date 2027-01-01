/*
 * build.c - `gen build`: files made one configuration when the program is
 * built, and that written as an image, a report or a file (D-205).
 *
 * The same inputs give the same bytes: no clock, no host name and no
 * environment is read. What the program's own run may still set is only
 * named, by --runtime, and checked against the contract (D-206).
 */

#include "../out_file.h"
#include "build.h"
#include "gen.h"

#include <configforge/cf_emit.h>
#include <configforge/cf_image.h>
#include <configforge/cf_report.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

const build_rank build_ranks[BUILD_RANKS] = {{"override", CF_RANK_OVERRIDE},
                                             {"cli", CF_RANK_CLI},
                                             {"env", CF_RANK_ENV},
                                             {"user-profile", CF_RANK_USER_PROFILE},
                                             {"user-file", CF_RANK_USER_FILE},
                                             {"sys-dropin", CF_RANK_SYS_DROPIN},
                                             {"sys-profile", CF_RANK_SYS_PROFILE},
                                             {"sys-file", CF_RANK_SYS_FILE}};

int build_usage(void) {
    fputs("  configforge gen build --schema <schema> --source <file>=<rank> ... "
          "--target image|report|c|c-baked|<format> [--out <file>|-]\n"
          "      [--runtime <rank>,...|none] [--include defaults|secrets|provenance] "
          "[--profile <name>] "
          "[--manifest <file>] [--manifest-in-image] [--unknown warn|reject] "
          "[--symbol <name>] [--int64] [--verbose] [--json]\n"
          "  configforge gen build --file <build file>\n",
          stderr);
    return 2;
}

void gen_error_print(const cf_error* err) {
    const size_t n = strlen(err->source);

    /* A refused value's source is its place, as explain writes one. */
    if (n != 0 && strncmp(err->message, err->source, n) != 0) {
        printf("%s: ", err->source);
    }
    printf("%s\n", err->message);
}

/* The rank `n` bytes at `s` name, or NULL with what is one on stderr. */
const build_rank* build_rank_of(const char* s, size_t n) {
    size_t i;

    for (i = 0; i < BUILD_RANKS; ++i) {
        if (strlen(build_ranks[i].name) == n &&
            memcmp(build_ranks[i].name, s, n) == 0) {
            return &build_ranks[i];
        }
    }
    fprintf(stderr, "gen: unknown rank '%.*s'; ranks are", (int)((n < 80) ? n : 80), s);
    for (i = 0; i < BUILD_RANKS; ++i) {
        fprintf(stderr, "%s %s", (i == 0) ? "" : ",", build_ranks[i].name);
    }
    fputc('\n', stderr);
    return NULL;
}

/* "<file>=<rank>": the last '=' splits them, so a file's name may hold one.
   `arg` is one of the program's own, and the path is the part of it before
   the '=', cut there: nothing to copy, and nothing to free. */
static cf_bool build_take_source(build_args* a, char* arg) {
    const char*       eq = strrchr(arg, '=');
    const build_rank* rank;

    if (eq == NULL || eq == arg) {
        fprintf(stderr, "gen: --source takes <file>=<rank>, not '%s'\n", arg);
        return CF_FALSE;
    }
    rank = build_rank_of(eq + 1, strlen(eq + 1));
    if (rank == NULL) {
        return CF_FALSE;
    }
    if (a->nsource == BUILD_SOURCES) {
        fputs("gen: too many sources\n", stderr);
        return CF_FALSE;
    }
    arg[eq - arg]              = '\0';
    a->source[a->nsource].path = arg;
    a->source[a->nsource].rank = rank;
    a->nsource += 1;
    return CF_TRUE;
}

static cf_bool build_take_runtime(build_args* a, const char* arg) {
    a->runtime_given = CF_TRUE;
    if (strcmp(arg, "none") == 0) {
        return CF_TRUE;
    }
    for (;;) {
        size_t            n = strcspn(arg, ",");
        const build_rank* r = build_rank_of(arg, n);

        if (r == NULL) {
            return CF_FALSE;
        }
        a->runtime[r - build_ranks] = CF_TRUE;
        if (arg[n] == '\0') {
            return CF_TRUE;
        }
        arg += n + 1;
    }
}

/* The options that take a value. CF_FALSE with the reason on stderr. */
static cf_bool build_take(build_args* a, const char* name, char* value) {
    const char** once = NULL;

    if (strcmp(name, "--source") == 0) {
        return build_take_source(a, value);
    }
    if (strcmp(name, "--runtime") == 0 && !a->runtime_given) {
        return build_take_runtime(a, value);
    }
    if (strcmp(name, "--include") == 0) {
        if (strcmp(value, "defaults") == 0) {
            a->defaults = CF_TRUE;
            return CF_TRUE;
        }
        if (strcmp(value, "secrets") == 0) {
            a->secrets = CF_TRUE;
            return CF_TRUE;
        }
        if (strcmp(value, "provenance") == 0) {
            a->provenance = CF_TRUE;
            return CF_TRUE;
        }
    } else if (strcmp(name, "--unknown") == 0) {
        if (strcmp(value, "warn") == 0 || strcmp(value, "reject") == 0) {
            a->unknown = (value[0] == 'w') ? CF_UNKNOWN_WARN : CF_UNKNOWN_REJECT;
            return CF_TRUE;
        }
    } else if (strcmp(name, "--schema") == 0) {
        once = &a->schema;
    } else if (strcmp(name, "--profile") == 0) {
        once = &a->profile;
    } else if (strcmp(name, "--target") == 0) {
        once = &a->target;
    } else if (strcmp(name, "--out") == 0) {
        once = &a->out;
    } else if (strcmp(name, "--manifest") == 0) {
        once = &a->manifest;
    } else if (strcmp(name, "--symbol") == 0) {
        once = &a->symbol;
    }
    if (once == NULL || *once != NULL) {
        (void)build_usage();
        return CF_FALSE;
    }
    *once = value;
    return CF_TRUE;
}

char* build_path(const build_args* a, const char* path, cf_arena* arena) {
    const size_t nd = (a->dir != NULL) ? a->ndir : 0;
    const size_t n  = strlen(path);
    char*        out;

#ifdef _WIN32
    if (nd == 0 || path[0] == '/' || path[0] == '\\' || (n > 1 && path[1] == ':')) {
#else
    if (nd == 0 || path[0] == '/') {
#endif
        return cf_arena_dup(arena, path, n);
    }
    out = (char*)cf_arena_alloc(arena, nd + n + 1);
    if (out != NULL) {
        memcpy(out, a->dir, nd);
        memcpy(out + nd, path, n + 1);
    }
    return out;
}

/* What --target names: an image, a report, or a codec that writes. */
cf_bool build_target_known(const char* target) {
    const cf_codec* codec = cf_codec_by_name(target);
    size_t          i;

    if (strcmp(target, "image") == 0 || strcmp(target, "report") == 0 ||
        strcmp(target, "c") == 0 || strcmp(target, "c-baked") == 0 ||
        (codec != NULL && codec->encoder != NULL &&
         (codec->caps & CF_CODEC_WRITE) != 0)) {
        return CF_TRUE;
    }
    fprintf(stderr,
            "gen: unknown target '%s'; targets are image, report, c, c-baked and the "
            "formats that can be written:",
            target);
    for (i = 0; i < cf_codec_count(); ++i) {
        codec = cf_codec_at(i);
        if (codec->encoder != NULL && (codec->caps & CF_CODEC_WRITE) != 0) {
            fprintf(stderr, " %s", codec->name);
        }
    }
    fputc('\n', stderr);
    return CF_FALSE;
}

static cf_bool build_parse(build_args* a, gen_diagnostics* list, int argc,
                           char** argv) {
    int i;

    a->unknown = CF_UNKNOWN_REJECT;
    for (i = 0; i < argc; ++i) {
        if (strcmp(argv[i], "--verbose") == 0) {
            a->verbose = CF_TRUE;
        } else if (strcmp(argv[i], "--json") == 0) {
            a->list = list;
        } else if (strcmp(argv[i], "--int64") == 0) {
            a->int64 = CF_TRUE;
        } else if (strcmp(argv[i], "--manifest-in-image") == 0) {
            a->manifest_in_image = CF_TRUE;
        } else if (i + 1 == argc) {
            (void)build_usage();
            return CF_FALSE;
        } else {
            if (!build_take(a, argv[i], argv[i + 1])) {
                return CF_FALSE;
            }
            ++i;
        }
    }
    if (a->schema == NULL || a->target == NULL || a->nsource == 0) {
        (void)build_usage();
        return CF_FALSE;
    }
    if (a->list != NULL && (a->out == NULL || strcmp(a->out, "-") == 0 ||
                            (a->manifest != NULL && strcmp(a->manifest, "-") == 0))) {
        fputs("gen: --json writes to standard output; give the target --out\n", stderr);
        return CF_FALSE;
    }
    return build_target_sound(a);
}

static cf_bool build_is_plain(const build_args* a) {
    return (strcmp(a->target, "c") == 0) ? CF_TRUE : CF_FALSE;
}

static cf_bool build_is_baked(const build_args* a) {
    return (strcmp(a->target, "c-baked") == 0) ? CF_TRUE : CF_FALSE;
}

static cf_bool build_c_sound(const build_args* a) {
    const size_t n = (a->out != NULL) ? strlen(a->out) : 0;

    if (a->symbol != NULL && !build_is_plain(a) && !build_is_baked(a)) {
        fputs("gen: a symbol is for the targets c and c-baked\n", stderr);
        return CF_FALSE;
    }
    if (a->symbol != NULL && !gen_c_symbol(a->symbol)) {
        fprintf(stderr, "gen: '%s' cannot name something in C\n", a->symbol);
        return CF_FALSE;
    }
    if (a->int64 && !build_is_plain(a)) {
        fputs("gen: --int64 is for the target c\n", stderr);
        return CF_FALSE;
    }
    if (build_is_plain(a) && (n < 3 || strcmp(a->out + n - 2, ".h") != 0)) {
        fputs("gen: the target c is two files: name the header with --out, <name>.h, "
              "and <name>.c is written beside it\n",
              stderr);
        return CF_FALSE;
    }
    if (build_is_plain(a) && !gen_c_header(a->out)) {
        fprintf(stderr, "gen: '%s' cannot be named in an #include\n", a->out);
        return CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool build_target_sound(const build_args* a) {
    if (!build_target_known(a->target)) {
        return CF_FALSE;
    }
    if ((a->provenance || a->manifest_in_image) && strcmp(a->target, "image") != 0) {
        fputs("gen: --include provenance and --manifest-in-image are an image's\n",
              stderr);
        return CF_FALSE;
    }
    if (strcmp(a->target, "image") == 0 && a->out == NULL) {
        fputs("gen: an image is binary; give --out, or `out` in the build file\n",
              stderr);
        return CF_FALSE;
    }
    return build_c_sound(a);
}

/* ------------------------------------------------------------------ *
 * What the contract says of the result
 * ------------------------------------------------------------------ */

/* Whether a source of the program's run may set `d`: one --runtime names,
   that the definition's policy, if it has one, names too. */
static cf_bool build_open(const build_args* a, const cf_def* d) {
    size_t i, j;

    for (i = 0; i < BUILD_RANKS; ++i) {
        if (!a->runtime[i]) {
            continue;
        }
        if (d->policy == NULL) {
            return CF_TRUE;
        }
        for (j = 0; d->policy[j] != NULL; ++j) {
            if (strcmp(d->policy[j], build_ranks[i].name) == 0) {
                return CF_TRUE;
            }
        }
    }
    return CF_FALSE;
}

static cf_bool build_has_value(const cf_config* c, const cf_def* d) {
    const cf_entry* e;
    char            key[CF_KEY_MAX + sizeof ".count"];

    if (strpbrk(d->key, "*<") != NULL) { /* in any table of the list or map */
        const cf_keyspace* ks = cf_keys(c);
        size_t             i;

        for (i = 0; i < cf_ks_count(ks); ++i) {
            e = cf_ks_at(ks, i);
            if (e->selected != NULL &&
                cf_defset_find(cf_defs(c), e->key, e->keylen) == d) {
                return CF_TRUE;
            }
        }
        return CF_FALSE;
    }
    if (d->list_mode == CF_LIST_NONE) {
        e = cf_ks_find(cf_keys(c), d->key, strlen(d->key));
    } else {
        size_t n = cf_fmt(key, sizeof key, "%s.count", d->key);

        e = cf_ks_find(cf_keys(c), key, n);
    }
    return (e != NULL && e->selected != NULL) ? CF_TRUE : CF_FALSE;
}

/* One thing the contract refuses: on stdout, or in the list. */
static void build_refuse(const build_args* a, cf_code code, const char* key,
                         const char* text) {
    if (a->list != NULL) {
        gen_diagnostics_say(a->list, code, key, text);
    } else {
        printf("%s\n", text);
    }
}

/* The keys the build leaves to the run (D-206), one GEN_KEY_* in `state` for
   each definition: a required key nothing here sets and nothing there may, is
   one that can never be set. Returns how many of those there are, each on
   stdout; with --verbose the keys the run may not change on stderr. */
static int build_check_open(const build_args* a, const cf_config* c,
                            unsigned char* state) {
    const cf_defset* ds    = cf_defs(c);
    int              wrong = 0;
    size_t           i, k;

    for (i = 0; i < cf_defset_count(ds); ++i) {
        const cf_def* d    = cf_defset_at(ds, i);
        cf_bool       open = build_open(a, d);
        cf_bool       has  = build_has_value(c, d);

        if (open || !has) {
            state[i] = (open && !has) ? GEN_KEY_OPEN : GEN_KEY_PLAIN;
        } else {
            state[i] = GEN_KEY_SEALED;
            if (a->verbose) {
                fprintf(stderr, "sealed: %s\n", d->key);
            }
        }
        /* A member is asked of the tables there are, when it is read. */
        if (!open && !has && (d->flags & CF_REQUIRED) != 0 &&
            strpbrk(d->key, "*<") == NULL) {
            char   names[128] = "none"; /* all eight take 74 */
            char   text[CF_MESSAGE_MAX];
            size_t n = 0;

            for (k = 0; k < BUILD_RANKS; ++k) {
                if (a->runtime[k]) {
                    n = cf_fmt_append(names, sizeof names, n, "%s%s",
                                      (n == 0) ? "" : ", ", build_ranks[k].name);
                }
            }
            (void)cf_fmt(text, sizeof text,
                         "'%s' is required, no source gives it and no source of the "
                         "run (%s) may: it can never be set",
                         d->key, names);
            build_refuse(a, CF_E_REQUIRED, d->key, text);
            ++wrong;
        }
    }
    return wrong;
}

cf_bool gen_is_secret(const cf_config* c, const cf_entry* e) {
    const cf_def* d = cf_defset_find(cf_defs(c), e->key, e->keylen);

    if (d != NULL) {
        return (d->flags & CF_SENSITIVE) != 0;
    }
    return e->chain != NULL && (e->chain->flags & CF_CAND_SECRET_LIKE) != 0;
}

/* The secrets the output would hold: refused, or with `--include secrets`
   warned of. Returns how many were refused. */
static int build_check_secrets(const build_args* a, const cf_config* c) {
    const cf_keyspace* ks      = cf_keys(c);
    int                refused = 0;
    size_t             i;

    for (i = 0; i < cf_ks_count(ks); ++i) {
        const cf_entry* e = cf_ks_at(ks, i);

        /* A key nothing won is written only with its candidates. */
        if (e->selected == NULL) {
            if (!a->provenance || e->chain == NULL) {
                continue;
            }
        } else if (!a->defaults && e->selected->source == CF_RANK_DEFAULT) {
            continue;
        }
        if (!gen_is_secret(c, e)) {
            continue;
        }
        if (a->secrets) {
            fprintf(stderr, "gen: warning: '%s' is sensitive and is in the output\n",
                    e->key);
        } else {
            char text[CF_MESSAGE_MAX];

            (void)cf_fmt(text, sizeof text,
                         "'%s' is sensitive and would be written to the output; pass "
                         "--include secrets to write it",
                         e->key);
            build_refuse(a, CF_E_POLICY, e->key, text);
            ++refused;
        }
    }
    return refused;
}

/* ------------------------------------------------------------------ *
 * The output
 * ------------------------------------------------------------------ */

/* The target's bytes, measured or written as each of the three is. */
static size_t build_render(const build_args* a, const cf_config* c, const char* title,
                           const char* manifest, size_t nmanifest, char* buf,
                           size_t cap, cf_error* err) {
    if (strcmp(a->target, "image") == 0) {
        cf_image_options o;
        size_t           n;

        cf_image_options_init(&o);
        o.manifest     = manifest;
        o.manifest_len = nmanifest;
        if (!a->defaults) {
            o.flags |= (unsigned)CF_IMAGE_CONFIGURED;
        }
        if (a->provenance) {
            o.flags |= (unsigned)CF_IMAGE_PROVENANCE;
        }
        n = cf_image_write_with(cf_keys(c), cf_sources(c), &o, buf, cap);
        if (n == 0) {
            (void)cf_error_set(err, CF_E_CAPABILITY, NULL, "image",
                               "this build was compiled without CF_WITH_IMAGE");
        }
        return n;
    }
    if (strcmp(a->target, "report") == 0) {
        cf_report_info info = CF_REPORT_INFO_INIT;
        size_t         n;

        info.predicted   = CF_TRUE;
        info.application = title;
        info.profile     = a->profile;
        n                = cf_report(c, &info, buf, cap);
        if (n == 0) {
            (void)cf_error_set(err, CF_E_CAPABILITY, NULL, "report",
                               "cannot make the report");
        }
        return n;
    }
    return cf_emit(c, a->target, a->defaults ? CF_EMIT_ALL : CF_EMIT_CONFIGURED, 0, buf,
                   cap, err);
}

/* Why there is no output, to whoever reads it: the list as well. */
static void build_failed(const build_args* a, const cf_error* err) {
    fprintf(stderr, "gen: %s\n", err->message);
    if (a->list != NULL) {
        gen_diagnostics_take(err, (int)CF_LOG_ERROR, a->list);
    }
}

/* One file of a C target, as build_make makes the others. */
static char* build_make_c(const build_args* a, const cf_config* c, gen_c_part part,
                          size_t* n) {
    cf_error      err = CF_ERROR_INIT;
    gen_c_options o;
    char*         buf;

    o.symbol   = (a->symbol != NULL) ? a->symbol
                                     : ((part == GEN_C_BAKED) ? "baked_config" : "app");
    o.schema   = a->schema;
    o.header   = a->out;
    o.int64    = a->int64;
    o.defaults = a->defaults;
    buf        = gen_c_make(c, &o, part, n, &err);
    if (buf == NULL) {
        build_failed(a, &err);
    }
    return buf;
}

/* The whole output of one file in a block the caller frees, or NULL with the
   reason said. */
static char* build_make(const build_args* a, const cf_config* c, const char* title,
                        const char* manifest, size_t nmanifest, size_t* n) {
    cf_error err = CF_ERROR_INIT;
    char*    buf;

    if (build_is_baked(a)) {
        return build_make_c(a, c, GEN_C_BAKED, n);
    }
    *n = build_render(a, c, title, manifest, nmanifest, NULL, 0, &err);
    /* No bytes are a document too: a TOML file with no key in it. */
    if (err.code != CF_OK) {
        build_failed(a, &err);
        return NULL;
    }
    buf = (char*)malloc(*n + 1u);
    if (buf == NULL ||
        build_render(a, c, title, manifest, nmanifest, buf, *n + 1u, &err) != *n) {
        free(buf);
        fputs("gen: cannot make the output\n", stderr);
        return NULL;
    }
    return buf;
}

static cf_bool build_to_stdout(const build_args* a) {
    return (a->out == NULL || strcmp(a->out, "-") == 0) ? CF_TRUE : CF_FALSE;
}

/* Whether `path`, one of the files written, is none of the `n` at `other`. */
static cf_bool build_apart(const char* path, const char* const* other, size_t n) {
    size_t i;

    for (i = 0; i < n; ++i) {
        if (out_file_collide(path, other[i])) {
            fprintf(stderr,
                    "gen: '%s' would be written over '%s', another file of this "
                    "build\n",
                    path, other[i]);
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

cf_bool build_outputs_apart(const build_args* a, build_outputs* taken,
                            cf_arena* arena) {
    const char* input[BUILD_SOURCES + 1];
    char*       output[3];
    size_t      ninput  = 0;
    size_t      noutput = 0;
    size_t      i;
    int         k;

    input[ninput++] = build_path(a, a->schema, arena);
    for (k = 0; k < a->nsource; ++k) {
        input[ninput++] = build_path(a, a->source[k].path, arena);
    }
    if (!build_to_stdout(a)) {
        output[noutput++] = build_path(a, a->out, arena);
        if (build_is_plain(a)) {
            output[noutput] = build_path(a, a->out, arena);
            if (output[noutput] != NULL) {
                output[noutput][strlen(output[noutput]) - 1u] = 'c'; /* from .h */
            }
            ++noutput;
        }
    }
    if (a->manifest != NULL) {
        output[noutput++] = build_path(a, a->manifest, arena);
    }
    for (i = 0; i < ninput + noutput; ++i) {
        if (((i < ninput) ? input[i] : output[i - ninput]) == NULL) {
            fputs("gen: cannot start\n", stderr);
            return CF_FALSE;
        }
    }
    for (i = 0; i < noutput; ++i) {
        if (!build_apart(output[i], input, ninput) ||
            !build_apart(output[i], taken->path, taken->n)) {
            return CF_FALSE;
        }
        if (taken->n < sizeof taken->path / sizeof taken->path[0]) {
            taken->path[taken->n++] = output[i];
        }
    }
    return CF_TRUE;
}

/* The files the source `s` read besides its own path, by an include or an
   import: how many, and in `*list` where they are. */
static size_t build_included(const cf_source* s, const char* const** list) {
    *list = NULL;
    return (s->vt != NULL && s->vt->size >= sizeof(cf_source_vtable) &&
            s->vt->extra_paths != NULL)
               ? s->vt->extra_paths(s, list)
               : 0;
}

/* Whether no file the sources included is one this run writes. The targets of
   a build file have the same sources, so the first asks for all of them. */
static cf_bool build_includes_apart(const build_args* a, const cf_config* c) {
    const cf_source_view* v = cf_sources(c);
    size_t                i;
    size_t                k;

    for (i = 0; i < v->count; ++i) {
        const char* const* list;
        const size_t       n = build_included(v->items[i], &list);

        for (k = a->outputs->nread; n != 0 && k < a->outputs->n; ++k) {
            if (!build_apart(a->outputs->path[k], list, n)) {
                return CF_FALSE;
            }
        }
    }
    return CF_TRUE;
}

/* Whether a name that an include watches is a file it read: it can be one that was
   not there, or the directory of a `*` (D-287). */
static cf_bool build_is_file(const char* path) {
    char     one[1][CF_PLATFORM_NAME_MAX];
    cf_error e = CF_ERROR_INIT;
    cf_stamp st;

    return (cf_platform_stamp(path, &st) != CF_FALSE &&
            cf_platform_dir_list(path, one, 1, &e) == -1)
               ? CF_TRUE
               : CF_FALSE;
}

/* The inputs the manifest names: the sources, as they were given, and after
   them the files those included, without the build file's directory. */
static gen_input* build_inputs(const build_args* a, const cf_config* c, cf_arena* arena,
                               size_t* count) {
    const cf_source_view* v = cf_sources(c);
    const char* const*    list;
    gen_input*            input;
    size_t                n = (size_t)a->nsource;
    size_t                i;
    size_t                k;

    for (i = 0; i < v->count; ++i) {
        n += build_included(v->items[i], &list);
    }
    input = (gen_input*)cf_arena_calloc(arena, (n + 1u) * sizeof *input);
    if (input == NULL) {
        return NULL;
    }
    n = (size_t)a->nsource;
    for (i = 0; i < n; ++i) {
        input[i].path = a->source[i].path;
        input[i].file = build_path(a, a->source[i].path, arena);
        input[i].rank = a->source[i].rank->name;
    }
    for (i = 0; i < v->count; ++i) {
        const size_t more = build_included(v->items[i], &list);

        for (k = 0; k < more; ++k) {
            const char* path = list[k];

            if (!build_is_file(path)) {
                continue;
            }
            input[n].file = path;
            if (a->dir != NULL && strncmp(path, a->dir, a->ndir) == 0) {
                path += a->ndir;
            }
            input[n].path = path;
            input[n].rank = v->items[i]->name; /* build_create named it so */
            ++n;
        }
    }
    *count = n;
    return input;
}

/* The path of plain C's source, from its header's; NULL for no room. */
static char* build_beside(const char* header, cf_arena* arena) {
    const size_t n    = strlen(header);
    char*        path = cf_arena_dup(arena, header, n);

    if (path != NULL) {
        path[n - 1u] = 'c'; /* build_c_sound saw the .h */
    }
    return path;
}

/* The manifest of `output`, or NULL with the reason on stderr. */
static char* build_manifest(const build_args* a, const cf_config* c,
                            const unsigned char* state, const gen_output* output,
                            cf_arena* arena, size_t* n) {
    gen_manifest m;

    m.input = build_inputs(a, c, arena, &m.ninput);
    if (m.input == NULL) {
        fputs("gen: no room for the manifest\n", stderr);
        return NULL;
    }
    m.profile = a->profile;
    m.schema  = a->schema;
    m.file    = build_path(a, a->schema, arena);
    m.defs    = cf_defs(c);
    m.state   = a->runtime_given ? state : NULL;
    m.target  = a->target;
    m.out     = build_to_stdout(a) ? NULL : a->out;
    m.beside  = NULL;
    if (output->beside != NULL) {
        m.beside = build_beside(a->out, arena);
        if (m.beside == NULL) {
            fputs("gen: no room for the manifest\n", stderr);
            return NULL;
        }
    }
    return gen_manifest_make(&m, output, n);
}

static int build_put(const char* path, const char* buf, size_t n) {
    cf_error err = CF_ERROR_INIT;

    if (path != NULL) {
        if (out_file_write(path, buf, n, &err) != 0) {
            fprintf(stderr, "gen: %s\n", err.message);
            return 2;
        }
        return 0;
    }
#ifdef _WIN32
    (void)_setmode(_fileno(stdout), _O_BINARY);
#endif
    if (fwrite(buf, 1, n, stdout) != n || fflush(stdout) != 0) {
        fputs("gen: cannot write standard output\n", stderr);
        return 2;
    }
    return 0;
}

/* The output, and for plain C the source in `beside`: its header is what
   `--out` names. The source has the values, so it is made first and says why
   there is none. */
static cf_bool build_output(const build_args* a, const cf_config* c, const char* title,
                            const char* manifest, size_t nmanifest, gen_output* o) {
    if (build_is_plain(a)) {
        o->beside = build_make_c(a, c, GEN_C_SOURCE, &o->nbeside);
        o->text = (o->beside != NULL) ? build_make_c(a, c, GEN_C_HEADER, &o->n) : NULL;
    } else {
        free(o->text);
        o->text = build_make(a, c, title, manifest, nmanifest, &o->n);
    }
    return (o->text != NULL) ? CF_TRUE : CF_FALSE;
}

/* Everything is made before anything is written. The manifest's digest is
   that of the output without the manifest: an image that carries one is
   written again with it (D-213). */
static int build_write(const build_args* a, const cf_config* c, const char* title,
                       const unsigned char* state, cf_arena* arena) {
    const char* out = build_to_stdout(a) ? NULL : build_path(a, a->out, arena);
    const char* beside =
        (a->manifest != NULL) ? build_path(a, a->manifest, arena) : NULL;
    const char* source    = NULL;
    size_t      nmanifest = 0;
    char*       manifest  = NULL;
    gen_output  o         = {NULL, 0, NULL, 0};
    cf_bool     ok;
    int         rc = 2;

    if (out != NULL && build_is_plain(a)) {
        source = build_beside(out, arena);
    }
    if ((out == NULL && !build_to_stdout(a)) ||
        (beside == NULL && a->manifest != NULL) ||
        (source == NULL && build_is_plain(a))) {
        fputs("gen: cannot start\n", stderr);
        return 2;
    }
    ok = build_output(a, c, title, NULL, 0, &o);
    if (ok && (a->manifest != NULL || a->manifest_in_image)) {
        manifest = build_manifest(a, c, state, &o, arena, &nmanifest);
        ok       = (manifest != NULL) ? CF_TRUE : CF_FALSE;
        if (ok && a->manifest_in_image) {
            ok = build_output(a, c, title, manifest, nmanifest, &o);
        }
    }
    if (ok) {
        rc = build_put(out, o.text, o.n);
    }
    if (rc == 0 && o.beside != NULL) {
        rc = build_put(source, o.beside, o.nbeside);
    }
    if (rc == 0 && a->manifest != NULL) {
        rc = build_put(beside, manifest, nmanifest);
    }
    free(manifest);
    free(o.beside);
    free(o.text);
    return rc;
}

/* The configuration the sources make, or NULL with `*rc` the exit code: what
   the contract refuses is 1 and on stdout, what cannot be read 2. */
static cf_config* build_create(const build_args* a, cf_arena* arena, const char** title,
                               int* rc) {
    cf_error    err = CF_ERROR_INIT;
    const char* at  = build_path(a, a->schema, arena);
    cf_builder* b =
        (at != NULL) ? gen_builder(at, arena, title, a->unknown, &err) : NULL;
    cf_config* c;
    int        i;

    if (b == NULL) {
        if (a->list != NULL && at != NULL) {
            gen_diagnostics_take(&err, (int)CF_LOG_ERROR, a->list);
        }
        fprintf(stderr, "gen: %s\n", (at != NULL) ? err.message : "cannot start");
        *rc = 2;
        return NULL;
    }
    if (a->runtime_given) {
        cfi_builder_open_run(b);
    } else {
        fputs("gen: no --runtime given; open keys not checked\n", stderr);
    }
    for (i = 0; i < a->nsource; ++i) {
        const build_rank* r = a->source[i].rank;

        at = build_path(a, a->source[i].path, arena);
        cf_builder_file(b, r->name, r->rank, at, NULL, 0);
    }
    if (a->list != NULL) {
        (void)gen_diagnostics_ask(a->list, b);
    }
    c = cf_builder_create(b, &err);
    if (c != NULL) {
        return c;
    }
    if (a->list != NULL) {
        *rc = a->list->unusable ? 2 : 1;
        return NULL; /* the list says it */
    }
    if ((err.code == CF_E_SOURCE && err.where.line == 0) || err.code == CF_E_MEMORY ||
        err.code == CF_E_CAPABILITY || a->nsource == BUILD_SOURCES) {
        fprintf(stderr, "gen: %s\n", err.message);
        *rc = 2;
    } else {
        gen_error_print(&err);
        *rc = 1;
    }
    return NULL;
}

int build_run(const build_args* a) {
    cf_arena*   arena = cf_arena_new(NULL, 0);
    cf_config*  c     = NULL;
    const char* title = NULL;
    int         rc    = 2;

    if (arena == NULL) {
        fputs("gen: cannot start\n", stderr);
    } else {
        c = build_create(a, arena, &title, &rc);
    }
    if (c != NULL) {
        unsigned char* state =
            (unsigned char*)cf_arena_calloc(arena, cf_defset_count(cf_defs(c)) + 1u);

        if (state == NULL) {
            fputs("gen: cannot start\n", stderr);
        } else if (build_includes_apart(a, c)) {
            int wrong = 0;

            if (a->runtime_given) {
                wrong = build_check_open(a, c, state);
            }
            /* A blind report holds no secret's value. */
            if (strcmp(a->target, "report") != 0) {
                wrong += build_check_secrets(a, c);
            }
            rc = (wrong != 0) ? 1 : build_write(a, c, title, state, arena);
        }
        cf_config_free(c);
    }
    if (a->list != NULL) {
        int said = gen_diagnostics_print(a->list, CF_TRUE);

        rc = (said > rc) ? said : rc;
    }
    cf_arena_free(arena);
    return rc;
}

int gen_build(int argc, char** argv) {
    build_args      a;
    gen_diagnostics list;
    int             rc = 2;
    int             i;

    memset(&list, 0, sizeof list);
    memset(&a, 0, sizeof a);
    for (i = 0; i < argc; ++i) {
        if (strcmp(argv[i], "--file") == 0) {
            /* The file is the whole description: no option is beside it. */
            return (argc == 2 && i == 0) ? build_file(argv[1]) : build_usage();
        }
    }
    if (build_parse(&a, &list, argc, argv)) {
        cf_arena*      arena = cf_arena_new(NULL, 0);
        build_outputs* taken =
            (arena != NULL) ? (build_outputs*)cf_arena_calloc(arena, sizeof *taken)
                            : NULL;
        cf_bool apart = CF_FALSE;

        if (taken == NULL) {
            fputs("gen: cannot start\n", stderr);
        } else {
            apart = build_outputs_apart(&a, taken, arena);
        }
        if (apart) {
            a.outputs = taken;
            if (a.list != NULL) {
                list.arena = cf_arena_new(NULL, 0);
            }
            rc = build_run(&a);
            cf_arena_free(list.arena);
        }
        cf_arena_free(arena);
    }
    return rc;
}
