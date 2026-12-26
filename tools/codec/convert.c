/*
 * convert.c - `configforge codec convert` and `configforge codec format`
 * (D-94): a document read through one codec and written through the
 * encoder of another, as the codecs' events.
 *
 * The command line, the notes, the printing of what the target cannot
 * hold and the exit codes are here; the tree, the passes and the writing
 * are convert_core.c's, which a test runs without a process (D-109). C89.
 */

#include "codec.h"
#include "convert_core.h"
#include "convert_tree.h"
#include "embed.h"

#include <stdio.h>
#include <string.h>

#include "codec_output.h"
#include "../say.h"

/* The words a message is made of. */
typedef struct cv_say {
    const char*     cmd; /* "codec convert" or "codec format" */
    const cf_codec* target;
} cv_say;

typedef struct cv_args {
    const char*  in;
    const char*  to;
    const char*  as;
    const char*  out;
    const char*  rows;     /* --rows: the name of the list a table is */
    const char*  compress; /* --compress: a method's name */
    em_set       em;       /* with none of its options nothing of embed.c runs */
    codec_schema by;
    cf_bool      strict;
    cf_bool      compact;
} cv_args;

/* The input once, `--to` once and only for `convert`, `--as`, `--out` and
   `--compress` once, `--strict` and `--compact` as flags; anything else is the usage.
 */
static cf_bool cv_parse(int argc, char** argv, cf_bool same, cv_args* a, cf_arena* ar) {
    int i;

    memset(a, 0, sizeof *a);
    em_init(&a->em, same ? "codec format" : "codec convert");
    for (i = 0; i < argc; ++i) {
        const char** slot = NULL;

        if (strcmp(argv[i], "--to") == 0 && !same) {
            slot = &a->to;
        } else if (strcmp(argv[i], "--as") == 0) {
            slot = &a->as;
        } else if (strcmp(argv[i], "--out") == 0) {
            slot = &a->out;
        } else if (strcmp(argv[i], "--compress") == 0) {
            slot = &a->compress;
        } else if (strcmp(argv[i], "--rows") == 0 && !same) {
            slot = &a->rows;
        } else if (strcmp(argv[i], "--strict") == 0) {
            a->strict = CF_TRUE;
        } else if (strcmp(argv[i], "--compact") == 0) {
            a->compact = CF_TRUE;
        } else if (!same && codec_schema_flag(&a->by, argv[i])) {
            continue;
        } else if (!same &&
                   (em_option(&a->em, ar, argv[i],
                              (i + 1 < argc) ? argv[i + 1] : NULL) == 1 ||
                    codec_schema_option(&a->by, argv[i],
                                        (i + 1 < argc) ? argv[i + 1] : NULL) == 1)) {
            ++i;
        } else if (strncmp(argv[i], "--", 2) == 0 || a->in != NULL) {
            return CF_FALSE;
        } else {
            a->in = argv[i];
        }
        if (slot != NULL) {
            if (*slot != NULL || i + 1 >= argc) {
                return CF_FALSE;
            }
            *slot = argv[++i];
        }
    }
    return a->in != NULL && (same || a->to != NULL) &&
           codec_schema_whole(&a->by, a->as);
}

/* The formats whose files can hold comments, which no reader keeps. */
static cf_bool cv_has_comments(const char* name) {
    static const char* const formats[] = {"ini",   "toml",       "yaml",
                                          "json5", "properties", "xml"};
    size_t                   i;

    for (i = 0; i < sizeof formats / sizeof formats[0]; ++i) {
        if (strcmp(formats[i], name) == 0) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* D-243: --compact for a target that has no compact form is a usage error. */
static int cv_compact_ok(const cv_say* k, const cv_args* a) {
    if (a->compact && (k->target->caps & CF_CODEC_COMPACT) == 0u) {
        fprintf(stderr, "%s: %s has no compact form\n", k->cmd, k->target->name);
        return 2;
    }
    return 0;
}

void codec_notes(const char* cmd, const cf_codec* target, const cf_codec* from,
                 const char* in) {
    if (cv_has_comments(from->name)) {
        fprintf(stderr,
                "%s: note: %s can hold comments, and no reader keeps them: any in %s "
                "are not in the output\n",
                cmd, from->name, in);
    }
    if ((from->caps & CF_CODEC_TYPED) == 0u && (target->caps & CF_CODEC_TYPED) != 0u) {
        fprintf(stderr,
                "%s: note: %s carries no types, so its values are written to %s as "
                "text\n",
                cmd, from->name, target->name);
    }
}

/* What a finding says of the node: the words after its path. */
static const char* cv_what(cv_kind kind) {
    switch (kind) {
    case CV_NAME:
        return "a name it would write unquoted";
    case CV_EMPTY_NAME:
        return "an empty name";
    case CV_ARRAY:
        return "an array";
    case CV_EMPTY_ARRAY:
        return "an empty array";
    case CV_TABLE_ARRAY:
        return "an array of tables";
    case CV_NESTED_ARRAY:
        return "an array of arrays";
    case CV_EMPTY_TABLE:
        return "an empty table";
    case CV_LONG_PATH:
        return "a table path too long";
    case CV_LONG_NAME:
        return "a name too long";
    case CV_NULL:
        return "a null";
    case CV_LINE_BREAK:
        return "text with a line break";
    case CV_NUL:
        return "text with a NUL byte";
    case CV_DEEP:
        return "a table or array nested too deep";
    case CV_NONE:
    case CV_OTHER:
        break;
    }
    return "a value of this kind";
}

/* `<cmd>: <path>: <what>, which <format> cannot hold; left out`. */
static void cv_print(const cv_say* k, const cv_finding* f) {
    fprintf(stderr, "%s: %s: %s", k->cmd, f->path, cv_what(f->kind));
    if (f->kind == CV_LONG_PATH) {
        fprintf(stderr, " (the path above it and its name pass %u bytes)",
                (unsigned)(CF_KEY_MAX - 2));
    }
    if (f->kind == CV_NAME) {
        fprintf(stderr, " ('%s')", f->name);
    }
    fprintf(stderr, ", which %s cannot hold; left out\n", k->target->name);
}

/* The target must write, and its state must fit. */
int codec_writes(const cf_codec* c) {
    if ((c->caps & CF_CODEC_WRITE) == 0u || c->encoder == NULL) {
        fprintf(stderr, "codec: format '%s' can be read but not written\n", c->name);
        return 2;
    }
    if (c->encoder_state_size > CF_ENCODER_STATE_MAX) {
        fprintf(stderr, "codec: no room for the '%s' encoder\n", c->name);
        return 2;
    }
    return 0;
}

size_t codec_losses(const char* cmd, const cf_codec* target, const cv_result* res) {
    size_t findings = res->nfindings;
    size_t i;
    cv_say k;

    k.cmd    = cmd;
    k.target = target;
    for (i = 0; i < res->nfindings; ++i) {
        cv_print(&k, &res->findings[i]);
    }
    if (res->as_text > 0) {
        fprintf(stderr,
                "%s: %s carries no types: %lu value(s) that were numbers, booleans or "
                "nulls are written as their text\n",
                cmd, target->name, (unsigned long)res->as_text);
        ++findings;
    }
    if (res->rounded > 0) {
        fprintf(stderr,
                "%s: %s does not hold every digit: %lu long number(s) are written as "
                "the nearest real number\n",
                cmd, target->name, (unsigned long)res->rounded);
        ++findings;
    }
    return findings;
}

/* The core's answer said: its notes and findings, and the exit code for
   a refusal. 0 when the bytes are to be written. */
static int cv_report(const cv_say* k, const cv_args* a, const cf_codec* from, int rc,
                     const cv_result* res, const cf_error* err) {
    size_t findings;

    if (rc == 1) {
        fputs("codec: ", stderr);
        tool_line(stderr, err->message);
        return 1;
    }
    if (rc == 2) {
        if (err->code == CF_E_MEMORY) {
            fprintf(stderr, "codec: out of memory\n");
        } else {
            fprintf(stderr, "codec: %s ", a->in);
            tool_line(stderr, err->message);
        }
        return 2;
    }
    codec_notes(k->cmd, k->target, from, a->in);
    findings = codec_losses(k->cmd, k->target, res);
    if (rc == 3) {
        fprintf(stderr, "%s: ", k->cmd);
        tool_line(stderr, err->message);
        return 3;
    }
    if (a->strict && findings > 0) {
        fprintf(stderr, "%s: %lu finding(s); nothing written (--strict)\n", k->cmd,
                (unsigned long)findings);
        return 1;
    }
    return 0;
}

/* cv_convert with the texts that were named opened: those to stay tables are tables of
   the target. `*said`: the reason of a refusal is printed already. */
static CF_NOINLINE int cv_opened(cv_args* a, cf_arena* ar, const cf_blob* in,
                                 const cf_codec* from, const cf_codec* to,
                                 cv_result* res, cf_error* err, cf_bool* said) {
    const unsigned flags = a->compact ? CF_ENCODE_COMPACT : 0u;
    cv_tree        t;
    int            rc;

    if (a->rows != NULL && cv_is_table(from) == cv_is_table(to)) {
        fprintf(stderr,
                "codec convert: --rows names the list between csv or tsv and another "
                "format, and %s to %s is not that\n",
                from->name, to->name);
        *said = CF_TRUE;
        return 2;
    }
    if (a->em.rules == NULL && a->em.depth == NULL) {
        rc = cv_read(ar, in, from, &t, err);
        if (rc == 0 && a->rows != NULL) {
            rc = cv_rows(&t, a->rows, from, to, err);
        }
        return (rc != 0) ? rc : cv_write(&t, to, res, flags, err);
    }
    rc    = em_ready(&a->em);
    *said = (rc != 0) ? CF_TRUE : CF_FALSE;
    if (rc == 0) {
        rc = cv_read(ar, in, from, &t, err);
    }
    if (rc == 0 && a->rows != NULL) {
        rc = cv_rows(&t, a->rows, from, to, err);
    }
    if (rc != 0) {
        return rc;
    }
    rc = em_into(&a->em, &t, CF_FALSE);
    if (rc == 0) {
        em_promoted(&a->em, to);
        rc = em_close(&a->em, &t, t.root);
    }
    if (rc != 0) {
        *said = CF_TRUE;
        return rc;
    }
    em_say(&a->em);
    return cv_write(&t, to, res, flags, err);
}

int codec_convert(int argc, char** argv, cf_bool same_format) {
    cv_args         a;
    cv_say          k;
    cv_result       res;
    cf_error        err = CF_ERROR_INIT;
    cf_arena*       ar;
    cf_blob         blob;
    const cf_codec* from = NULL;
    cf_detect       how;
    const char*     method = NULL;
    const char*     bytes  = NULL;
    cf_bool         said   = CF_FALSE;
    int             rc;

    memset(&res, 0, sizeof res);
    k.cmd = same_format ? "codec format" : "codec convert";
    ar    = cf_arena_new(NULL, 0);
    if (ar == NULL) {
        fprintf(stderr, "codec: out of memory\n");
        return 2;
    }
    if (!cv_parse(argc, argv, same_format, &a, ar)) {
        cf_arena_free(ar);
        if (same_format) {
            fprintf(stderr, "codec: format <file> [--as <format>] [--out <file>] "
                            "[--strict] [--compact] [--compress gzip|zstd]\n");
        } else {
            fprintf(
                stderr,
                "codec: convert <file> --to <format> [--as <format>] [--out <file>] "
                "[--strict] [--compact] [--compress gzip|zstd] [--rows <key>] " EM_USAGE
                " " SCHEMA_USAGE "\n");
        }
        return 2;
    }
    k.target = NULL;
    if (!same_format) {
        rc = codec_named(a.to, &k.target);
        if (rc == 0) {
            rc = codec_writes(k.target);
        }
        if (rc == 0) {
            rc = cv_compact_ok(&k, &a);
        }
        if (rc != 0) {
            cf_arena_free(ar);
            return rc;
        }
    }
    rc = codec_read(a.in, a.as, CODEC_UNPACK, ar, &blob, &from, &how, &method, &a.by);
    if (rc == 0 && same_format) {
        k.target = from;
        rc       = codec_writes(from);
        if (rc == 0) {
            rc = cv_compact_ok(&k, &a);
        }
    }
    if (rc == 0) {
        rc = cv_opened(&a, ar, &blob, from, k.target, &res, &err, &said);
        rc = said ? rc : cv_report(&k, &a, from, rc, &res, &err);
    }
    if (rc == 0) {
        rc = codec_pack_method(a.compress, a.out, &method);
    }
    if (rc == 0) {
        bytes = res.out.p;
        rc    = codec_pack(method, ar, &bytes, &res.out.n);
    }
    if (rc == 0) {
        rc = codec_write_bytes(a.out, bytes, res.out.n);
    }
    cf_arena_free(ar);
    return rc;
}
