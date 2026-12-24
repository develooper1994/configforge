/*
 * patch.c - `configforge patch`: values of a document set, removed and moved by a
 * list of operations, all of them or none (C-44, D-260). C89.
 */

#include "codec.h"
#include "edit_out.h"
#include "edit_tree.h"
#include "../say.h"

#include <stdio.h>
#include <string.h>

static const char pt_cmd[] = "patch";

typedef enum pt_kind { PT_SET, PT_SET_TEXT, PT_SET_JSON, PT_REMOVE, PT_MOVE } pt_kind;

static const char* const pt_options[] = {"--set", "--set-text", "--set-json",
                                         "--remove", "--move"};

typedef struct pt_op {
    pt_kind        kind;
    const char*    path;
    const char*    arg; /* the value, or the path it goes to */
    const cv_node* was; /* what was there, or went */
    const cv_node* now; /* what is set */
} pt_op;

typedef struct pt_args {
    const char* in;
    const char* as;
    pt_op*      op;
    size_t      n;
    eo_file     out;
    cf_bool     in_place;
    cf_bool     overwrite;
    cf_bool     dry_run;
} pt_args;

/* An operation from `what`, "/path" or "/path=value". The first '=' divides them: a
   value may hold one, and a name that does is reached through its table. */
static cf_bool pt_add(pt_args* a, pt_kind kind, char* what) {
    pt_op* op = &a->op[a->n];

    op->kind = kind;
    op->path = what;
    if (kind != PT_REMOVE) {
        char* eq = strchr(what, '=');

        if (eq == NULL) {
            return CF_FALSE;
        }
        *eq     = '\0';
        op->arg = eq + 1;
    }
    ++a->n;
    return CF_TRUE;
}

static cf_bool pt_flag(const char* arg, pt_args* a) {
    if (strcmp(arg, "--in-place") == 0) {
        a->in_place = CF_TRUE;
    } else if (strcmp(arg, "--overwrite") == 0) {
        a->overwrite = CF_TRUE;
    } else if (strcmp(arg, "--dry-run") == 0) {
        a->dry_run = CF_TRUE;
    } else {
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* The option `arg` with its value. */
static cf_bool pt_option(const char* arg, char* value, pt_args* a) {
    const char** slot = NULL;
    size_t       i;

    for (i = 0; i < sizeof pt_options / sizeof pt_options[0]; ++i) {
        if (strcmp(arg, pt_options[i]) == 0) {
            return pt_add(a, (pt_kind)i, value);
        }
    }
    if (strcmp(arg, "--out") == 0) {
        slot = &a->out.path;
    } else if (strcmp(arg, "--to") == 0) {
        slot = &a->out.to;
    } else if (strcmp(arg, "--as") == 0) {
        slot = &a->as;
    } else {
        return CF_FALSE;
    }
    if (*slot != NULL) {
        return CF_FALSE;
    }
    *slot = value;
    return CF_TRUE;
}

static cf_bool pt_parse(int argc, char** argv, pt_args* a) {
    cf_bool options = CF_TRUE;
    int     i;

    for (i = 0; i < argc && argv[i] != NULL; ++i) {
        if (!options || strncmp(argv[i], "--", 2) != 0) {
            if (a->in != NULL) {
                return CF_FALSE;
            }
            a->in = argv[i];
        } else if (argv[i][2] == '\0') {
            options = CF_FALSE;
        } else if (!pt_flag(argv[i], a)) {
            if (i + 1 >= argc || !pt_option(argv[i], argv[i + 1], a)) {
                return CF_FALSE;
            }
            ++i;
        } else {
            /* a flag */
        }
    }
    if (a->in == NULL || a->n == 0u || (a->in_place && a->out.path != NULL)) {
        return CF_FALSE;
    }
    if (a->in_place && strcmp(a->in, "-") == 0) {
        return CF_FALSE;
    }
    if (a->out.path != NULL && strcmp(a->out.path, "-") == 0) {
        a->out.path = NULL;
    }
    return CF_TRUE;
}

/* The type --set gives: text where a text is, else what the argument reads as, as
   `codec set` has it, and always text in a format that has nothing else. YAML's
   reader gives every plain scalar as its text, so what that one reads as is asked. */
static const char* pt_type(const cf_codec* from, const cv_node* now, const char* s) {
    const char* as = codec_reads_as(s);

    if ((from->caps & CF_CODEC_TYPED) == 0u && strcmp(from->name, "yaml") != 0) {
        return "text";
    }
    if (now != NULL && now->kind == CVN_VALUE && now->value.type == CF_TYPE_TEXT &&
        (!now->textual || strcmp(codec_reads_as(now->value.u.t.p), "text") == 0)) {
        return "text";
    }
    /* Only `null` is one: an empty argument and `~` are text. */
    return (strcmp(as, "null") == 0 && strcmp(s, "null") != 0) ? "text" : as;
}

/* Whether `json` is no more than one value, whatever else is wrong with it: no comma
   and no closing bracket outside of all brackets, so that between those of a table it
   is one member's value. */
static cf_bool pt_is_one(const char* json) {
    unsigned long depth = 0;
    cf_bool       text  = CF_FALSE;

    for (; *json != '\0'; ++json) {
        if (text) {
            if (*json == '\\' && json[1] != '\0') {
                ++json;
            } else if (*json == '"') {
                text = CF_FALSE;
            }
        } else if (*json == '"') {
            text = CF_TRUE;
        } else if (*json == '{' || *json == '[') {
            ++depth;
        } else if (depth == 0u && (*json == '}' || *json == ']' || *json == ',')) {
            return CF_FALSE;
        } else if (*json == '}' || *json == ']') {
            --depth;
        }
    }
    return CF_TRUE;
}

/* `json`, one value, in no table; NULL with why in `err`. */
static cv_node* pt_json(cv_tree* t, const char* json, cf_error* err) {
    const cf_codec* c  = cf_codec_by_name("json");
    const size_t    n  = strlen(json);
    char*           in = (char*)cf_arena_alloc(t->ar, n + 7u);
    cv_tree         made;
    cf_blob         blob;

    if (c == NULL) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                           "--set-json needs a build with CF_WITH_JSON");
        return NULL;
    }
    if (in == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "out of memory");
        return NULL;
    }
    memcpy(in, "{\"v\":", 5u);
    memcpy(in + 5, json, n);
    in[n + 5u] = '}';
    in[n + 6u] = '\0';
    cf_blob_mem(&blob, in, n + 6u, "the value");
    /* A text may be a secret, so the reader's message is not passed on. */
    if (pt_is_one(json) && cv_read_beside(t, &blob, c, &made, err) == 0) {
        cv_node* v = made.root->first;

        if (v != NULL && v->next == NULL && v->nlen == 1u && v->name[0] == 'v') {
            return v;
        }
    }
    if (err->code != (int)CF_E_MEMORY) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "what follows the = is not one JSON value");
    }
    return NULL;
}

static int pt_set(cv_tree* t, pt_op* op, cf_error* err) {
    cv_node* n   = NULL;
    cv_node* now = NULL;
    cf_value v;

    if (op->kind == PT_SET_JSON) {
        n = pt_json(t, op->arg, err);
        if (n == NULL) {
            return 2;
        }
    } else {
        const char* type = "text";

        if (op->kind == PT_SET) {
            if (et_find(t, op->path, &now, err) != 0) {
                now = NULL; /* et_set says what is wrong with a path */
            }
            type = pt_type(t->file->codec, now, op->arg);
        }
        if (!codec_value_as(type, op->arg, &v)) {
            (void)cf_error_set(err, CF_E_CONVERT, NULL, NULL,
                               "what follows the = is no %s that is held; "
                               "--set-text gives it as text",
                               (strcmp(type, "int") == 0) ? "integer" : "real");
            return 2;
        }
        n = et_value(t, &v);
        if (n == NULL) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "out of memory");
            return 2;
        }
    }
    op->now = n;
    return et_set(t, op->path, n, &op->was, err);
}

/* Every operation, in order, on `t`. The first that cannot be done is named by its
   number and its path. */
static int pt_apply(pt_args* a, cv_tree* t) {
    static cf_error err = CF_ERROR_INIT; /* the frames stay under 2 KB */
    size_t          i;

    for (i = 0; i < a->n; ++i) {
        pt_op* op = &a->op[i];
        int    rc;

        cf_error_clear(&err);
        if (op->kind == PT_REMOVE) {
            rc = et_remove(t, op->path, &op->was, &err);
        } else if (op->kind == PT_MOVE) {
            rc = et_move(t, op->path, op->arg, &op->was, &err);
        } else {
            rc = pt_set(t, op, &err);
        }
        if (rc != 0) {
            fprintf(stderr, "patch: operation %lu, %s %s: ", (unsigned long)(i + 1u),
                    pt_options[op->kind], op->path);
            tool_line(stderr, err.message);
            return rc;
        }
    }
    return 0;
}

/* What each operation did, by paths and kinds and never by a value. */
static void pt_say(const pt_args* a) {
    size_t i;

    for (i = 0; i < a->n; ++i) {
        const pt_op* op = &a->op[i];

        if (op->kind == PT_REMOVE) {
            printf("remove %s: %s\n", op->path, et_kind(op->was));
        } else if (op->kind == PT_MOVE) {
            printf("move %s to %s: %s\n", op->path, op->arg, et_kind(op->was));
        } else if (op->was != NULL) {
            printf("set %s: %s in the place of %s\n", op->path, et_kind(op->now),
                   et_kind(op->was));
        } else {
            printf("set %s: %s, new\n", op->path, et_kind(op->now));
        }
    }
    printf("%lu operation(s), as %s to %s; nothing written\n", (unsigned long)a->n,
           a->out.codec->name, (a->out.path != NULL) ? a->out.path : "standard output");
}

/* Where the document goes and as what. In its own place it stays what it was, and
   packed as it was. */
static int pt_target(pt_args* a, const cf_codec* from, const char* method) {
    int rc;

    if (!a->in_place) {
        rc = eo_format(&a->out, pt_cmd, from);
        return (rc != 0) ? rc : eo_may(&a->out, pt_cmd, a->overwrite);
    }
    a->out.path  = a->in;
    a->out.codec = from;
    rc           = (a->out.to != NULL) ? codec_named(a->out.to, &a->out.codec) : 0;
    if (rc == 0) {
        rc = codec_writes(a->out.codec);
    }
    if (rc == 0 && method != NULL) {
        rc = codec_pack_method(method, NULL, &a->out.method);
    }
    return rc;
}

static int pt_patch(pt_args* a, cf_arena* ar) {
    static cf_error err = CF_ERROR_INIT; /* the frames stay under 2 KB */
    cf_blob         blob;
    const cf_codec* from   = NULL;
    const char*     method = NULL;
    cf_detect       how;
    cv_tree         t;
    int rc = codec_read(a->in, a->as, CODEC_UNPACK, ar, &blob, &from, &how, &method);

    if (rc == 0) {
        rc = pt_target(a, from, method);
    }
    if (rc != 0) {
        return rc;
    }
    eo_depth(pt_cmd);
    codec_notes(pt_cmd, a->out.codec, from, a->in);
    rc = cv_read(ar, &blob, from, &t, &err);
    if (rc != 0) {
        fputs("patch: ", stderr);
        tool_line(stderr, err.message);
        return rc;
    }
    rc = pt_apply(a, &t);
    if (rc == 0) {
        rc = eo_make(&a->out, pt_cmd, &t);
    }
    if (rc != 0) {
        return rc;
    }
    if (a->dry_run) {
        pt_say(a);
        return 0;
    }
    return eo_publish(&a->out, 1u, pt_cmd, ar);
}

int codec_patch(int argc, char** argv) {
    cf_arena* ar = cf_arena_new(NULL, 0);
    pt_args   a;
    int       rc = 2;

    memset(&a, 0, sizeof a);
    if (ar != NULL) {
        a.op = (pt_op*)cf_arena_calloc(ar, ((size_t)argc + 1u) * sizeof *a.op);
    }
    if (a.op == NULL) {
        fputs("patch: out of memory\n", stderr);
    } else if (!pt_parse(argc, argv, &a)) {
        fputs("codec: patch <file> [--set </path>=<value>] [--set-text </path>=<text>] "
              "[--set-json </path>=<json>] [--remove </path>] "
              "[--move </path>=</path>]... [--out <file> | --in-place] ",
              stderr);
        fputs("[--to <format>] [--as <format>] [--overwrite] [--dry-run]\n", stderr);
    } else {
        rc = pt_patch(&a, ar);
    }
    cf_arena_free(ar);
    return rc;
}
