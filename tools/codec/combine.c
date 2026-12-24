/*
 * combine.c - `configforge combine`: documents merged into one by their typed
 * values, in any of the formats (C-41, D-257). C89.
 */

#include "codec.h"
#include "edit_out.h"
#include "edit_tree.h"
#include "../say.h"

#include <stdio.h>
#include <string.h>

static const char cb_cmd[] = "combine";

typedef struct cb_args {
    int     inputs; /* the first arguments, moved to the front */
    eo_file out;
    et_rule rule;
    cf_bool dry_run;
    cf_bool overwrite;
} cb_args;

static cf_bool cb_rule(const char* s, et_rule* rule) {
    static const char* const names[] = {"error", "first", "last"};
    size_t                   i;

    for (i = 0; i < sizeof names / sizeof names[0]; ++i) {
        if (strcmp(s, names[i]) == 0) {
            *rule = (et_rule)i;
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* The inputs to the front of argv, the options wherever they stand. */
static cf_bool cb_parse(int argc, char** argv, cb_args* a) {
    cf_bool     options = CF_TRUE;
    const char* rule    = NULL;
    int         i;

    memset(a, 0, sizeof *a);
    for (i = 0; i < argc; ++i) {
        const char** slot = NULL;

        if (!options || strncmp(argv[i], "--", 2) != 0) {
            argv[a->inputs++] = argv[i];
        } else if (argv[i][2] == '\0') {
            options = CF_FALSE;
        } else if (strcmp(argv[i], "--out") == 0) {
            slot = &a->out.path;
        } else if (strcmp(argv[i], "--to") == 0) {
            slot = &a->out.to;
        } else if (strcmp(argv[i], "--on-conflict") == 0) {
            slot = &rule;
        } else if (strcmp(argv[i], "--dry-run") == 0) {
            a->dry_run = CF_TRUE;
        } else if (strcmp(argv[i], "--overwrite") == 0) {
            a->overwrite = CF_TRUE;
        } else {
            return CF_FALSE;
        }
        if (slot != NULL) {
            if (*slot != NULL || i + 1 >= argc) {
                return CF_FALSE;
            }
            *slot = argv[++i];
        }
    }
    if (a->out.path != NULL && strcmp(a->out.path, "-") == 0) {
        a->out.path = NULL;
    }
    return a->inputs >= 2 && (rule == NULL || cb_rule(rule, &a->rule));
}

/* One input's tree in `t`, beside `with` when there is one before it. */
static int cb_read(const char* path, const cf_codec* target, cf_arena* ar,
                   cv_tree* with, cv_tree* t) {
    static cf_error err = CF_ERROR_INIT; /* the frames stay under 2 KB */
    cf_blob         blob;
    const cf_codec* codec  = NULL;
    const char*     method = NULL;
    cf_detect       how;
    int rc = codec_read(path, NULL, CODEC_UNPACK, ar, &blob, &codec, &how, &method);

    if (rc != 0) {
        return rc;
    }
    codec_notes(cb_cmd, target, codec, path);
    rc = (with != NULL) ? cv_read_beside(with, &blob, codec, t, &err)
                        : cv_read(ar, &blob, codec, t, &err);
    if (rc != 0) {
        fprintf(stderr, "%s: ", cb_cmd);
        tool_line(stderr, err.message);
    }
    return rc;
}

/* A line for each conflict: where the two are and which was taken, and never
   what they hold. */
static void cb_conflicts(FILE* to, const et_merge* m) {
    const et_conflict* c;

    for (c = m->first; c != NULL; c = c->next) {
        fprintf(to, "%s: ", c->path);
        et_place(to, c->a);
        fputs(", ", to);
        et_place(to, c->b);
        if (m->rule != ET_ERROR) {
            fprintf(to, "; the %s is taken", (m->rule == ET_FIRST) ? "first" : "last");
        }
        fputc('\n', to);
    }
}

static int cb_merge(char** in, int n, cb_args* a, cf_arena* ar) {
    cv_tree  all;
    et_merge m;
    int      rc = cb_read(in[0], a->out.codec, ar, NULL, &all);
    int      i;

    if (rc != 0) {
        return rc;
    }
    et_merge_init(&m, &all, a->rule);
    for (i = 1; rc == 0 && i < n; ++i) {
        cv_tree next;

        rc = cb_read(in[i], a->out.codec, ar, &all, &next);
        if (rc == 0 && !et_merge_add(&m, &next)) {
            fputs("combine: out of memory\n", stderr);
            rc = 2;
        }
    }
    if (rc == 0 && m.n != 0u) {
        cb_conflicts((a->dry_run && a->rule != ET_ERROR) ? stdout : stderr, &m);
        if (a->rule == ET_ERROR) {
            fprintf(stderr, "combine: %lu conflict(s); nothing written; ",
                    (unsigned long)m.n);
            fputs("--on-conflict first or last takes one\n", stderr);
            rc = 1;
        }
    }
    if (rc == 0) {
        rc = eo_make(&a->out, cb_cmd, &all);
    }
    if (rc != 0) {
        return rc;
    }
    if (a->dry_run) {
        printf("%d documents, %lu conflict(s), as %s to %s; nothing written\n", n,
               (unsigned long)m.n, a->out.codec->name,
               (a->out.path != NULL) ? a->out.path : "standard output");
        return 0;
    }
    return eo_publish(&a->out, 1u, cb_cmd, ar);
}

int codec_combine(int argc, char** argv) {
    cb_args   a;
    cf_arena* ar;
    int       rc;

    if (!cb_parse(argc, argv, &a)) {
        fputs("codec: combine <file> <file>... [--out <file>] [--to <format>] "
              "[--on-conflict error|first|last] [--overwrite] [--dry-run]\n",
              stderr);
        return 2;
    }
    rc = eo_format(&a.out, cb_cmd, NULL);
    if (rc == 0) {
        rc = eo_may(&a.out, cb_cmd, a.overwrite);
    }
    if (rc != 0) {
        return rc;
    }
    ar = cf_arena_new(NULL, 0);
    if (ar == NULL) {
        fputs("combine: out of memory\n", stderr);
        return 2;
    }
    eo_depth(cb_cmd);
    rc = cb_merge(argv, a.inputs, &a, ar);
    cf_arena_free(ar);
    return rc;
}
