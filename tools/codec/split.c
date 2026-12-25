/*
 * split.c - `configforge split`: a document taken apart into files of their
 * own, each in its format, and nothing of it lost (C-42, D-257). C89.
 */

#include "codec.h"
#include "edit_out.h"
#include "edit_tree.h"
#include "embed.h"
#include "../out_file.h"
#include "../say.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char sp_cmd[] = "split";

typedef struct sp_part {
    const char* path; /* in the document; NULL for the rest */
    cv_node*    node;
    cv_tree     tree;
} sp_part;

typedef struct sp_args {
    const char*  in;
    const char*  as;
    sp_part*     part; /* the rest, when it is asked for, is one of them */
    eo_file*     out;  /* one for each */
    size_t       n;
    em_set       em;
    codec_schema by;
    cf_bool      dry_run;
    cf_bool      overwrite;
} sp_args;

/* `--part /path=file` or, with `rest`, `--rest file`. */
static cf_bool sp_add(sp_args* a, char* what, cf_bool rest) {
    sp_part* p   = &a->part[a->n];
    eo_file* out = &a->out[a->n];

    if (rest) {
        size_t i;

        for (i = 0; i < a->n; ++i) {
            if (a->part[i].path == NULL) {
                return CF_FALSE;
            }
        }
        out->path = what;
    } else {
        char* eq = strrchr(what, '=');

        if (eq == NULL) {
            return CF_FALSE;
        }
        *eq       = '\0';
        p->path   = what;
        out->path = eq + 1;
    }
    ++a->n;
    return (out->path[0] != '\0' && strcmp(out->path, "-") != 0) ? CF_TRUE : CF_FALSE;
}

/* `--to` is of the part or the rest before it. */
static cf_bool sp_parse(int argc, char** argv, sp_args* a, cf_arena* ar) {
    cf_bool options = CF_TRUE;
    int     i;

    for (i = 0; i < argc && argv[i] != NULL; ++i) {
        const char* arg   = argv[i];
        char*       value = (i + 1 < argc) ? argv[i + 1] : NULL;
        cf_bool     ok    = (value != NULL) ? CF_TRUE : CF_FALSE;

        if (!options || strncmp(arg, "--", 2) != 0) {
            if (a->in != NULL) {
                return CF_FALSE;
            }
            a->in = argv[i];
            continue;
        }
        if (arg[2] == '\0') {
            options = CF_FALSE;
            continue;
        }
        if (strcmp(arg, "--dry-run") == 0) {
            a->dry_run = CF_TRUE;
            continue;
        }
        if (strcmp(arg, "--overwrite") == 0) {
            a->overwrite = CF_TRUE;
            continue;
        }
        if (codec_schema_flag(&a->by, arg)) {
            continue;
        }
        if (strcmp(arg, "--part") == 0 || strcmp(arg, "--rest") == 0) {
            ok = (ok && sp_add(a, value, (arg[2] == 'r') ? CF_TRUE : CF_FALSE))
                     ? CF_TRUE
                     : CF_FALSE;
        } else if (strcmp(arg, "--to") == 0) {
            ok =
                (ok && a->n != 0u && a->out[a->n - 1u].to == NULL) ? CF_TRUE : CF_FALSE;
            if (ok) {
                a->out[a->n - 1u].to = value;
            }
        } else if (strcmp(arg, "--as") == 0) {
            ok    = (ok && a->as == NULL) ? CF_TRUE : CF_FALSE;
            a->as = value;
        } else {
            ok = (em_option(&a->em, ar, arg, value) == 1 ||
                  codec_schema_option(&a->by, arg, value) == 1)
                     ? CF_TRUE
                     : CF_FALSE;
        }
        if (!ok) {
            return CF_FALSE;
        }
        ++i;
    }
    return (a->in != NULL && a->n != 0u && codec_schema_whole(&a->by, a->as))
               ? CF_TRUE
               : CF_FALSE;
}

/* The destinations: each may be written, and no two, nor one and the input, are
   one file. */
static int sp_places(const sp_args* a, const cf_codec* from) {
    size_t i;
    size_t j;

    for (i = 0; i < a->n; ++i) {
        eo_file* f  = &a->out[i];
        int      rc = eo_format(f, sp_cmd, from);

        if (rc == 0 && out_file_collide(a->in, f->path)) {
            fprintf(stderr, "split: %s is the document itself\n", f->path);
            rc = 2;
        }
        for (j = 0; rc == 0 && j < i; ++j) {
            if (out_file_collide(a->out[j].path, f->path)) {
                fprintf(stderr, "split: %s and %s are one file\n", a->out[j].path,
                        f->path);
                rc = 2;
            }
        }
        if (rc == 0) {
            rc = eo_may(f, sp_cmd, a->overwrite);
        }
        if (rc != 0) {
            return rc;
        }
    }
    return 0;
}

/* Every part found, and none in another. */
static int sp_find(sp_args* a, const cv_tree* t) {
    static cf_error err = CF_ERROR_INIT; /* the frames stay under 2 KB */
    size_t          i;
    size_t          j;

    for (i = 0; i < a->n; ++i) {
        sp_part* p = &a->part[i];

        if (p->path == NULL) {
            continue;
        }
        if (et_find(t, p->path, &p->node, &err) != 0) {
            fputs("split: ", stderr);
            tool_line(stderr, err.message);
            return 2;
        }
        for (j = 0; j < i; ++j) {
            if (a->part[j].path != NULL && et_overlap(a->part[j].node, p->node)) {
                fprintf(stderr, "split: %s and %s overlap\n", a->part[j].path, p->path);
                return 2;
            }
        }
    }
    return 0;
}

/* Each part moved to its own document: what is left is the rest's. */
static int sp_apart(sp_args* a, cv_tree* t) {
    const cv_node* left;
    size_t         count;
    size_t         i;
    cf_bool        rest = CF_FALSE;

    for (i = 0; i < a->n; ++i) {
        sp_part* p = &a->part[i];

        if (p->path == NULL) {
            rest = CF_TRUE;
        } else if (!et_take(&p->tree, t, p->node)) {
            fputs("split: out of memory\n", stderr);
            return 2;
        } else if (!em_follow(&a->em, &p->tree, p->path)) {
            return 2;
        } else {
            /* moved */
        }
    }
    left = et_left(t, &count);
    if (!rest && left != NULL) {
        const char* path = et_pointer(t->ar, left);

        fprintf(stderr,
                "split: %lu name(s) of %s are in no part, the first %s; --rest <file> "
                "takes them\n",
                (unsigned long)count, a->in, (path != NULL) ? path : "");
        return 1;
    }
    return 0;
}

static int sp_split(sp_args* a, cf_arena* ar) {
    static cf_error err = CF_ERROR_INIT; /* the frames stay under 2 KB */
    cf_blob         blob;
    const cf_codec* from   = NULL;
    const char*     method = NULL;
    cf_detect       how;
    cv_tree         t;
    size_t          i;
    int             rc =
        codec_read(a->in, a->as, CODEC_UNPACK, ar, &blob, &from, &how, &method, &a->by);

    if (rc == 0) {
        rc = sp_places(a, from);
    }
    if (rc != 0) {
        return rc;
    }
    rc = em_ready(&a->em);
    if (rc != 0) {
        return rc;
    }
    for (i = 0; i < a->n; ++i) {
        size_t j = 0;

        while (j < i && a->out[j].codec != a->out[i].codec) {
            ++j;
        }
        if (j == i) { /* once for each format written */
            codec_notes(sp_cmd, a->out[i].codec, from, a->in);
        }
    }
    rc = cv_read(ar, &blob, from, &t, &err);
    if (rc != 0) {
        fputs("split: ", stderr);
        tool_line(stderr, err.message);
        return rc;
    }
    rc = em_into(&a->em, &t, CF_FALSE);
    if (rc == 0) {
        em_promoted(&a->em, a->out[0].codec);
        rc = sp_find(a, &t);
    }
    if (rc == 0) {
        rc = sp_apart(a, &t);
    }
    for (i = 0; rc == 0 && i < a->n; ++i) {
        rc = em_close(&a->em, &t,
                      (a->part[i].path != NULL) ? a->part[i].tree.root : t.root);
    }
    for (i = 0; rc == 0 && i < a->n; ++i) {
        rc = eo_make(&a->out[i], sp_cmd,
                     (a->part[i].path != NULL) ? &a->part[i].tree : &t);
    }
    if (rc != 0) {
        return rc;
    }
    em_say(&a->em);
    if (!a->dry_run) {
        return eo_publish(a->out, a->n, sp_cmd, ar);
    }
    for (i = 0; i < a->n; ++i) {
        printf("%s as %s to %s\n",
               (a->part[i].path != NULL) ? a->part[i].path : "the rest",
               a->out[i].codec->name, a->out[i].path);
    }
    fputs("nothing written\n", stdout);
    return 0;
}

int codec_split(int argc, char** argv) {
    cf_arena*    ar = cf_arena_new(NULL, 0);
    const size_t n  = (size_t)argc + 1u;
    sp_args      a;
    int          rc = 2;

    memset(&a, 0, sizeof a);
    em_init(&a.em, sp_cmd);
    if (ar != NULL) {
        a.part = (sp_part*)cf_arena_calloc(ar, n * sizeof *a.part);
        a.out  = (eo_file*)cf_arena_calloc(ar, n * sizeof *a.out);
    }
    if (a.part == NULL || a.out == NULL) {
        fputs("split: out of memory\n", stderr);
    } else if (!sp_parse(argc, argv, &a, ar)) {
        fputs("codec: split <file> --part </path>=<file> [--to <format>]... "
              "[--rest <file> [--to <format>]] [--as <format>] [--overwrite] "
              "[--dry-run] " EM_USAGE " " SCHEMA_USAGE "\n",
              stderr);
    } else {
        rc = sp_split(&a, ar);
    }
    cf_arena_free(ar);
    return rc;
}
