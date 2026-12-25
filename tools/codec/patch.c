/*
 * patch.c - `configforge patch`: values of a document set, removed and moved by a
 * list of operations, all of them or none (C-44, D-260); and two commands that are a
 * list of others: `configforge select` keeps the values that are named and no other
 * (C-46), `configforge redact` makes a copy to give away (C-47, D-267). C89.
 */

#include "codec.h"
#include "edit_out.h"
#include "edit_tree.h"
#include "embed.h"
#include "../out_file.h"
#include "../say.h"

#include <stdio.h>
#include <string.h>

typedef enum pt_kind {
    PT_SET,
    PT_SET_TEXT,
    PT_SET_JSON,
    PT_MOVE,
    PT_REMOVE,
    PT_MASK,
    PT_KEEP
} pt_kind;

static const char* const pt_options[] = {
    "--set", "--set-text", "--set-json", "--move", "--remove", "--mask", "--keep"};

/* The commands: each has the operations from `first` to `last`. */
typedef struct pt_verb {
    const char* cmd;
    pt_kind     first;
    pt_kind     last;
    cf_bool     copies; /* what it reads stays as it is, whatever is asked */
} pt_verb;

static const pt_verb pt_patches = {"patch", PT_SET, PT_REMOVE, CF_FALSE};
static const pt_verb pt_redacts = {"redact", PT_REMOVE, PT_MASK, CF_TRUE};
static const pt_verb pt_selects = {"select", PT_KEEP, PT_KEEP, CF_TRUE};

static const char pt_masked[] = "REDACTED";

typedef struct pt_op {
    pt_kind        kind;
    const char*    path;
    const char*    arg; /* the value, or the path it goes to */
    const cv_node* was; /* what was there, or went */
    const cv_node* now; /* what is set */
    unsigned long  n;   /* the values that were masked */
} pt_op;

typedef struct pt_args {
    const pt_verb* verb;
    const char*    in;
    const char*    as;
    pt_op*         op;
    size_t         n;
    eo_file        out;
    em_set         em;
    codec_schema   by;
    cf_bool        in_place;
    cf_bool        overwrite;
    cf_bool        dry_run;
} pt_args;

/* An operation from `what`, "/path" or "/path=value". The first '=' divides them: a
   value may hold one, and a name that does is reached through its table. */
static cf_bool pt_add(pt_args* a, pt_kind kind, char* what) {
    pt_op* op = &a->op[a->n];

    op->kind = kind;
    op->path = what;
    if (kind <= PT_MOVE || kind == PT_MASK) {
        char* eq = strchr(what, '=');

        if (eq != NULL) {
            *eq     = '\0';
            op->arg = eq + 1;
        } else if (kind == PT_MASK) {
            op->arg = pt_masked;
        } else {
            return CF_FALSE;
        }
    }
    ++a->n;
    return CF_TRUE;
}

static cf_bool pt_flag(const char* arg, pt_args* a) {
    if (strcmp(arg, "--in-place") == 0 && !a->verb->copies) {
        a->in_place = CF_TRUE;
    } else if (strcmp(arg, "--overwrite") == 0) {
        a->overwrite = CF_TRUE;
    } else if (strcmp(arg, "--dry-run") == 0) {
        a->dry_run = CF_TRUE;
    } else {
        return codec_schema_flag(&a->by, arg);
    }
    return CF_TRUE;
}

/* The option `arg` with its value. */
static cf_bool pt_option(const char* arg, char* value, pt_args* a, cf_arena* ar) {
    const char** slot = NULL;
    size_t       i;

    for (i = (size_t)a->verb->first; i <= (size_t)a->verb->last; ++i) {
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
        return (em_option(&a->em, ar, arg, value) == 1 ||
                codec_schema_option(&a->by, arg, value) == 1)
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (*slot != NULL) {
        return CF_FALSE;
    }
    *slot = value;
    return CF_TRUE;
}

static cf_bool pt_parse(int argc, char** argv, pt_args* a, cf_arena* ar) {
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
            if (i + 1 >= argc || !pt_option(argv[i], argv[i + 1], a, ar)) {
                return CF_FALSE;
            }
            ++i;
        } else {
            /* a flag */
        }
    }
    if (a->in == NULL || a->n == 0u || (a->in_place && a->out.path != NULL) ||
        !codec_schema_whole(&a->by, a->as)) {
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
    const char* d  = (*s == '-') ? s + 1 : s;

    if (strcmp(as, "text") == 0 && *d != '\0' && d[strspn(d, "0123456789")] == '\0' &&
        *d != '0') {
        as = "int"; /* one that 64 bits do not hold, which is then said */
    }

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

static int pt_set(const em_set* em, cv_tree* t, pt_op* op, cf_error* err) {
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
            type = pt_type(em_codec(em, et_toward(t, op->path), t->file->codec), now,
                           op->arg);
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

/* Every value in `n` a text, `mask`: how many they were. */
static unsigned long pt_mask(cv_node* n, const char* mask) {
    unsigned long k = 0;
    cv_node*      c;

    if (n->kind == CVN_VALUE) {
        cf_value_text(&n->value, mask, strlen(mask));
        n->digits  = NULL;
        n->textual = CF_FALSE;
        return 1;
    }
    for (c = n->first; c != NULL; c = c->next) {
        k += c->left_out ? 0u : pt_mask(c, mask);
    }
    return k;
}

/* What is in `n` and neither kept, nor in what is, nor on the way to it, left out. */
static void pt_prune(const pt_args* a, cv_node* n) {
    cv_node* c;

    for (c = n->first; c != NULL; c = c->next) {
        cf_bool whole = CF_FALSE;
        cf_bool part  = CF_FALSE;
        size_t  i;

        for (i = 0; i < a->n; ++i) {
            const cv_node* up = a->op[i].was;

            whole = (whole || up == c) ? CF_TRUE : CF_FALSE;
            while (up != NULL && up != c) {
                up = up->parent;
            }
            part = (part || up == c) ? CF_TRUE : CF_FALSE;
        }
        if (!part) {
            c->left_out = CF_TRUE;
        } else if (!whole) {
            pt_prune(a, c);
        } else {
            /* kept with all it holds */
        }
    }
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
        } else if (op->kind == PT_MASK || op->kind == PT_KEEP) {
            cv_node* n = NULL;

            rc      = et_find(t, op->path, &n, &err);
            op->was = n;
            if (rc == 0 && op->kind == PT_MASK) {
                op->n = pt_mask(n, op->arg);
            }
        } else {
            rc = pt_set(&a->em, t, op, &err);
        }
        if (rc != 0) {
            fprintf(stderr, "%s: operation %lu, %s %s: ", a->verb->cmd,
                    (unsigned long)(i + 1u), pt_options[op->kind], op->path);
            tool_line(stderr, err.message);
            return rc;
        }
    }
    if (a->verb->last == PT_KEEP) {
        pt_prune(a, t->root);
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
        } else if (op->kind == PT_MASK) {
            printf("mask %s: %lu value(s)\n", op->path, op->n);
        } else if (op->kind == PT_KEEP) {
            printf("keep %s: %s\n", op->path, et_kind(op->was));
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
        rc = eo_format(&a->out, a->verb->cmd, from);
        if (rc == 0 && a->verb->copies && a->out.path != NULL &&
            out_file_collide(a->in, a->out.path)) {
            fprintf(stderr, "%s: %s is the document itself\n", a->verb->cmd,
                    a->out.path);
            rc = 2;
        }
        return (rc != 0) ? rc : eo_may(&a->out, a->verb->cmd, a->overwrite);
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
    int             rc =
        codec_read(a->in, a->as, CODEC_UNPACK, ar, &blob, &from, &how, &method, &a->by);

    if (rc == 0) {
        rc = pt_target(a, from, method);
    }
    if (rc != 0) {
        return rc;
    }
    rc = em_ready(&a->em);
    if (rc != 0) {
        return rc;
    }
    codec_notes(a->verb->cmd, a->out.codec, from, a->in);
    rc = cv_read(ar, &blob, from, &t, &err);
    if (rc != 0) {
        em_refused(&a->em, &err, a->in, from);
        return rc;
    }
    rc = em_into(&a->em, &t, CF_FALSE);
    if (rc == 0) {
        em_promoted(&a->em, a->out.codec);
        rc = pt_apply(a, &t);
    }
    if (rc == 0) {
        rc = em_close(&a->em, &t, t.root);
    }
    if (rc == 0) {
        rc = eo_make(&a->out, a->verb->cmd, &t);
    }
    if (rc != 0) {
        return rc;
    }
    em_say(&a->em);
    if (a->dry_run) {
        pt_say(a);
        return 0;
    }
    return eo_publish(&a->out, 1u, a->verb->cmd, ar);
}

/* The command `verb`, whose usage is `usage` and then what each has. */
static int pt_run(const pt_verb* verb, const char* usage, int argc, char** argv) {
    cf_arena* ar = cf_arena_new(NULL, 0);
    pt_args   a;
    int       rc = 2;

    memset(&a, 0, sizeof a);
    a.verb = verb;
    em_init(&a.em, verb->cmd);
    /* A copy to give away has no text of the document's that was not looked into: what
       a reader passes over in one, a name that is there twice, is not known to be
       masked, nor is it one that was named to be kept. */
    a.em.anew  = verb->copies;
    a.em.quiet = verb->copies;
    if (ar != NULL) {
        a.op = (pt_op*)cf_arena_calloc(ar, ((size_t)argc + 1u) * sizeof *a.op);
    }
    if (a.op == NULL) {
        fprintf(stderr, "%s: out of memory\n", verb->cmd);
    } else if (!pt_parse(argc, argv, &a, ar)) {
        fprintf(stderr,
                "codec: %s <file> %s [--to <format>] [--as <format>] [--overwrite] "
                "[--dry-run] " EM_USAGE " " SCHEMA_USAGE "\n",
                verb->cmd, usage);
    } else {
        rc = pt_patch(&a, ar);
    }
    cf_arena_free(ar);
    return rc;
}

int codec_patch(int argc, char** argv) {
    return pt_run(&pt_patches,
                  "[--set </path>=<value>] [--set-text </path>=<text>] "
                  "[--set-json </path>=<json>] [--remove </path>] "
                  "[--move </path>=</path>]... [--out <file> | --in-place]",
                  argc, argv);
}

int codec_redact(int argc, char** argv) {
    return pt_run(&pt_redacts,
                  "[--mask </path>[=<text>]] [--remove </path>]... [--out <file>]",
                  argc, argv);
}

int codec_select(int argc, char** argv) {
    return pt_run(&pt_selects, "--keep </path>... [--out <file>]", argc, argv);
}
