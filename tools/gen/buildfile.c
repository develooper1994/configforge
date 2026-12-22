/*
 * buildfile.c - `gen build --file`: the sources, the ranks and the targets of
 * a build, read from a file (D-212).
 *
 * The file is a configuration like any other, read by the library under the
 * contract below, so it may be in any format the library reads and a mistake
 * in it is told with its key and its place. A definition cannot describe an
 * array of tables, so each element has definitions of its own.
 */

#include "build.h"

#include <configforge/cf_iterate.h>

#include <stdio.h>
#include <string.h>

/* The most targets of one file: each has its own definitions. */

static const char* const file_unknown[] = {"warn", "reject", NULL};
static const char* const file_include[] = {"defaults", "secrets", "provenance", NULL};

/* `head`.`i`.`tail`, or `head` alone. */
static const char* file_key(char* buf, size_t cap, const char* head, size_t i,
                            const char* tail) {
    cf_fmt(buf, cap, "%s.%u.%s", head, (unsigned)i, tail);
    return buf;
}

static void file_define(cf_builder* b, const char* key, cf_type type, cf_bool list,
                        const char* const* allowed) {
    cf_def d;

    cf_def_init(&d, type, key);
    d.allowed   = allowed;
    d.list_mode = list ? CF_LIST_REPLACE : CF_LIST_NONE;
    cf_builder_define(b, &d);
}

/* The contract of a build file. */
static void file_contract(cf_builder* b, const char* const* ranks) {
    char   key[64];
    size_t i;

    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    file_define(b, "schema", CF_TYPE_TEXT, CF_FALSE, NULL);
    file_define(b, "profile", CF_TYPE_TEXT, CF_FALSE, NULL);
    file_define(b, "unknown", CF_TYPE_TEXT, CF_FALSE, file_unknown);
    file_define(b, "runtime", CF_TYPE_TEXT, CF_TRUE, ranks);
    /* How many elements each array has, which the reader records. */
    file_define(b, "source.count", CF_TYPE_INT, CF_FALSE, NULL);
    file_define(b, "target.count", CF_TYPE_INT, CF_FALSE, NULL);
    for (i = 0; i + 1 < BUILD_SOURCES; ++i) {
        file_define(b, file_key(key, sizeof key, "source", i, "path"), CF_TYPE_TEXT,
                    CF_FALSE, NULL);
        file_define(b, file_key(key, sizeof key, "source", i, "rank"), CF_TYPE_TEXT,
                    CF_FALSE, ranks);
    }
    for (i = 0; i < BUILD_TARGETS; ++i) {
        file_define(b, file_key(key, sizeof key, "target", i, "name"), CF_TYPE_TEXT,
                    CF_FALSE, NULL);
        file_define(b, file_key(key, sizeof key, "target", i, "kind"), CF_TYPE_TEXT,
                    CF_FALSE, NULL);
        file_define(b, file_key(key, sizeof key, "target", i, "out"), CF_TYPE_TEXT,
                    CF_FALSE, NULL);
        file_define(b, file_key(key, sizeof key, "target", i, "include"), CF_TYPE_TEXT,
                    CF_TRUE, file_include);
        file_define(b, file_key(key, sizeof key, "target", i, "manifest"), CF_TYPE_TEXT,
                    CF_FALSE, NULL);
        file_define(b, file_key(key, sizeof key, "target", i, "manifest_in_image"),
                    CF_TYPE_BOOL, CF_FALSE, NULL);
        file_define(b, file_key(key, sizeof key, "target", i, "symbol"), CF_TYPE_TEXT,
                    CF_FALSE, NULL);
        file_define(b, file_key(key, sizeof key, "target", i, "int64"), CF_TYPE_BOOL,
                    CF_FALSE, NULL);
    }
}

/* A text the build cannot do without. */
static const char* file_need(const cf_config* c, const char* path, const char* key) {
    const char* v = cf_get_text(c, key, NULL);

    if (v == NULL || v[0] == '\0') {
        fprintf(stderr, "gen: %s: '%s' is required\n", path, key);
        return NULL;
    }
    return v;
}

/* What the targets share. */
static cf_bool file_common(const cf_config* c, const char* path, build_args* a) {
    char         key[64];
    const size_t nsource  = cf_array_count(c, "source");
    const size_t nruntime = cf_array_count(c, "runtime");
    size_t       i;

    memset(a, 0, sizeof *a);
    a->dir     = path;
    a->ndir    = strlen(path);
    a->schema  = file_need(c, path, "schema");
    a->profile = cf_get_text(c, "profile", NULL);
    a->unknown = (strcmp(cf_get_text(c, "unknown", "reject"), "warn") == 0)
                     ? CF_UNKNOWN_WARN
                     : CF_UNKNOWN_REJECT;
    while (a->ndir > 0 && path[a->ndir - 1] != '/'
#ifdef _WIN32
           && path[a->ndir - 1] != '\\' && path[a->ndir - 1] != ':'
#endif
    ) {
        --a->ndir;
    }
    if (a->schema == NULL) {
        return CF_FALSE;
    }
    a->runtime_given = cf_has(c, "runtime.count");
    for (i = 0; i < nruntime; ++i) {
        const char*       r;
        const build_rank* rank;

        (void)cf_array_key(key, sizeof key, "runtime", i);
        r    = cf_get_text(c, key, "");
        rank = build_rank_of(r, strlen(r));
        if (rank == NULL) {
            return CF_FALSE;
        }
        a->runtime[rank - build_ranks] = CF_TRUE;
    }
    if (nsource == 0) {
        fprintf(stderr, "gen: %s: a [[source]] is required\n", path);
        return CF_FALSE;
    }
    for (i = 0; i < nsource; ++i) {
        const char* from =
            file_need(c, path, file_key(key, sizeof key, "source", i, "path"));
        const char* r =
            (from != NULL)
                ? file_need(c, path, file_key(key, sizeof key, "source", i, "rank"))
                : NULL;

        if (r == NULL) {
            return CF_FALSE;
        }
        a->source[i].path = from;
        a->source[i].rank = build_rank_of(r, strlen(r));
        a->nsource += 1;
    }
    return CF_TRUE;
}

/* The i-th target, with what it shares already in `a`. */
static cf_bool file_target(const cf_config* c, const char* path, size_t i,
                           build_args* a) {
    char   key[64];
    char   item[80];
    size_t k, n;

    a->target = file_need(c, path, file_key(key, sizeof key, "target", i, "kind"));
    if (a->target == NULL) {
        return CF_FALSE;
    }
    a->out = cf_get_text(c, file_key(key, sizeof key, "target", i, "out"), NULL);
    a->manifest =
        cf_get_text(c, file_key(key, sizeof key, "target", i, "manifest"), NULL);
    a->manifest_in_image = cf_get_bool(
        c, file_key(key, sizeof key, "target", i, "manifest_in_image"), CF_FALSE);
    a->symbol = cf_get_text(c, file_key(key, sizeof key, "target", i, "symbol"), NULL);
    a->int64 =
        cf_get_bool(c, file_key(key, sizeof key, "target", i, "int64"), CF_FALSE);
    a->defaults = a->secrets = a->provenance = CF_FALSE;
    n = cf_array_count(c, file_key(key, sizeof key, "target", i, "include"));
    for (k = 0; k < n; ++k) {
        const char* v;

        (void)cf_array_key(item, sizeof item, key, k);
        v = cf_get_text(c, item, "");
        if (v[0] == 'd') {
            a->defaults = CF_TRUE;
        } else if (v[0] == 's') {
            a->secrets = CF_TRUE;
        } else if (v[0] == 'p') {
            a->provenance = CF_TRUE;
        }
    }
    return build_target_sound(a);
}

int build_file(const char* path) {
    const char*    ranks[BUILD_RANKS + 1];
    cf_error       err = CF_ERROR_INIT;
    cf_builder*    b   = cf_build(NULL);
    cf_config*     c;
    build_args     a;
    cf_arena*      arena = cf_arena_new(NULL, 0);
    build_outputs* taken =
        (arena != NULL) ? (build_outputs*)cf_arena_calloc(arena, sizeof *taken) : NULL;
    size_t i, n;
    int    pass;
    int    rc = 0;

    for (i = 0; i < BUILD_RANKS; ++i) {
        ranks[i] = build_ranks[i].name;
    }
    ranks[BUILD_RANKS] = NULL;
    file_contract(b, ranks);
    cf_builder_file(b, "build", CF_RANK_USER_FILE, path, NULL, 0);
    c = cf_builder_create(b, &err);
    if (c == NULL) {
        /* The place, unless the message starts with the file already. */
        if (err.source != NULL && err.source[0] != '\0' &&
            strstr(err.message, path) == NULL) {
            fprintf(stderr, "gen: %s: %s\n", err.source, err.message);
        } else {
            fprintf(stderr, "gen: %s\n", err.message);
        }
        cf_error_clear(&err);
        cf_arena_free(arena);
        return 2;
    }
    n = cf_array_count(c, "target");
    if (taken == NULL) {
        fputs("gen: cannot start\n", stderr);
        rc = 2;
    } else {
        taken->path[taken->n++] = path;
        taken->nread            = 1;
        rc                      = file_common(c, path, &a) ? 0 : 2;
        a.outputs               = taken;
    }
    if (rc == 0 && n == 0) {
        fprintf(stderr, "gen: %s: a [[target]] is required\n", path);
        rc = 2;
    }
    /* Every target is read before the first is made. */
    for (pass = 0; pass < 2 && rc == 0; ++pass) {
        for (i = 0; i < n && rc == 0; ++i) {
            char key[64];

            if (!file_target(c, path, i, &a) ||
                (pass == 0 && !build_outputs_apart(&a, taken, arena))) {
                rc = 2;
            } else if (pass != 0) {
                rc = build_run(&a);
            }
            if (rc != 0) {
                fprintf(stderr, "gen: %s: target %u, '%s', failed\n", path, (unsigned)i,
                        cf_get_text(c, file_key(key, sizeof key, "target", i, "name"),
                                    (a.target != NULL) ? a.target : ""));
            }
        }
    }
    cf_config_free(c);
    cf_arena_free(arena);
    return rc;
}
