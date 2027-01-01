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
#include "sql_out.h"

#include "configforge/cf_dom.h"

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
    const char*  dialect;  /* of --to sql, as the next two */
    const char*  shape;
    const char*  table;
    sq_records   records; /* --key and --ref */
    cf_bool      copy;    /* COPY for INSERT, for psql */
    em_set       em;      /* with none of its options nothing of embed.c runs */
    codec_schema by;
    cf_bool      strict;
    cf_bool      compact;
} cv_args;

/* One more --key or --ref, of which there are no more than arguments. */
static cf_bool cv_more(cv_args* a, cf_arena* ar, size_t most, cf_bool key,
                       const char* value) {
    const char*** list  = key ? &a->records.keys : &a->records.refs;
    size_t*       count = key ? &a->records.nkeys : &a->records.nrefs;

    if (*list == NULL) {
        *list = (const char**)cf_arena_alloc(ar, most * sizeof **list);
    }
    if (*list == NULL || value == NULL) {
        return CF_FALSE;
    }
    (*list)[(*count)++] = value;
    return CF_TRUE;
}

/* --to names a format that a schema describes: --schema is the target's. */
static cf_bool cv_by_schema(const cv_args* a) {
    return (a->to != NULL && codec_schema_kind(a->to)) ? CF_TRUE : CF_FALSE;
}

/* --to names a format that is written from the whole document alone, as Avro, which
   makes its schema of it. */
static cf_bool cv_by_tree(const cv_args* a) {
    const cf_codec* const c = (a->to != NULL) ? cf_codec_by_name(a->to) : NULL;

    return (c != NULL && (c->caps & CF_CODEC_WRITE) != 0u && c->encoder == NULL)
               ? CF_TRUE
               : CF_FALSE;
}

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
        } else if (strcmp(argv[i], "--dialect") == 0 && !same) {
            slot = &a->dialect;
        } else if (strcmp(argv[i], "--shape") == 0 && !same) {
            slot = &a->shape;
        } else if (strcmp(argv[i], "--table") == 0 && !same) {
            slot = &a->table;
        } else if ((strcmp(argv[i], "--key") == 0 || strcmp(argv[i], "--ref") == 0) &&
                   !same) {
            if (!cv_more(a, ar, (size_t)argc, strcmp(argv[i], "--key") == 0,
                         (i + 1 < argc) ? argv[i + 1] : NULL)) {
                return CF_FALSE;
            }
            ++i;
        } else if (strcmp(argv[i], "--copy") == 0 && !same) {
            a->copy = CF_TRUE;
        } else if (strcmp(argv[i], "--strict") == 0) {
            a->strict = CF_TRUE;
        } else if (strcmp(argv[i], "--compact") == 0) {
            a->compact = CF_TRUE;
        } else if (strcmp(argv[i], "--max-write-depth") == 0) {
            if (codec_depth(argv[i], (i + 1 < argc) ? argv[i + 1] : NULL,
                            &a->by.write_depth) != 1) {
                return CF_FALSE;
            }
            ++i;
        } else if (same && strcmp(argv[i], "--max-depth") == 0) {
            if (codec_schema_option(&a->by, argv[i],
                                    (i + 1 < argc) ? argv[i + 1] : NULL) != 1) {
                return CF_FALSE;
            }
            ++i;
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
           codec_schema_whole(&a->by, cv_by_schema(a) ? a->to : a->as);
}

/* The formats whose files can hold comments, which no reader keeps. */
static cf_bool cv_has_comments(const char* name) {
    static const char* const formats[] = {"ini", "toml", "yaml",  "json5", "properties",
                                          "xml", "kdl",  "hocon", "hcl"};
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

/* `<cmd>: <path>: <what>, which <format> cannot hold; left out`. */
static void cv_print(const cv_say* k, const cv_finding* f) {
    fprintf(stderr, "%s: %s: %s", k->cmd, f->path, cv_words(f->kind));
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
    if ((c->caps & CF_CODEC_WRITE) != 0u && c->encoder == NULL) {
        fprintf(stderr, "codec: format '%s' is written by codec convert --to alone\n",
                c->name);
        return 2;
    }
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

/* The encoder is given room for the deepest the tree may be, which --max-depth
   said, and for what --max-write-depth allows. */
static void cv_depths(cv_tree* t, const cv_args* a) {
    t->write_depth =
        (a->by.write_depth > a->by.depth) ? a->by.write_depth : a->by.depth;
}

/* cv_convert with the texts that were named opened: those to stay tables are tables of
   the target. `*said`: the reason of a refusal is printed already. */
static CF_NOINLINE int cv_opened(cv_args* a, cf_arena* ar, const cf_blob* in,
                                 const cf_codec* from, const cf_codec* to,
                                 cv_result* res, cf_error* err, cf_bool* said) {
    const unsigned flags = a->compact ? CF_ENCODE_COMPACT : 0u;
    cv_tree        t;
    int            rc;

    if (a->rows != NULL && cv_is_rows(from) == cv_is_rows(to)) {
        fprintf(stderr,
                "codec convert: --rows names the list between csv, tsv or jsonl and "
                "another format, and %s to %s is not that\n",
                from->name, to->name);
        *said = CF_TRUE;
        return 2;
    }
    if (a->em.rules == NULL && a->em.depth == NULL) {
        rc = cv_read_within(ar, in, from, &t, a->by.depth, err);
        cv_depths(&t, a);
        if (rc == 0 && a->rows != NULL) {
            rc = cv_rows(&t, a->rows, from, to, err);
        }
        return (rc != 0) ? rc : cv_write(&t, to, res, flags, err);
    }
    rc    = em_ready(&a->em);
    *said = (rc != 0) ? CF_TRUE : CF_FALSE;
    if (rc == 0) {
        rc = cv_read_within(ar, in, from, &t, a->by.depth, err);
        cv_depths(&t, a);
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

/* ------------------------------------------------------------------ *
 * To a script of SQL (sql_out.c, D-315): a target of convert, and no codec
 * ------------------------------------------------------------------ */

/* What the notes say of the target: a script has types and no comments. */
static const cf_codec* cv_sql_target(void) {
    static cf_codec sql;

    sql.name = "sql";
    sql.caps = CF_CODEC_WRITE | CF_CODEC_TYPED;
    return &sql;
}

static cf_bool cv_by_nodes(const cv_args* a) {
    return (a->shape != NULL && strcmp(a->shape, "nodes") == 0) ? CF_TRUE : CF_FALSE;
}

/* The words after --dialect and --shape, and what does not go with a script: 0, or 2
   with the reason printed. */
static int cv_sql_ready(const cv_args* a, sq_dialect* dialect) {
    const char* why = NULL;

    *dialect = SQ_SQLITE;
    if (a->dialect != NULL && strcmp(a->dialect, "postgres") == 0) {
        *dialect = SQ_POSTGRES;
    } else if (a->dialect != NULL && strcmp(a->dialect, "duckdb") == 0) {
        *dialect = SQ_DUCKDB;
    } else if (a->dialect != NULL && strcmp(a->dialect, "sqlite") != 0) {
        why = "--dialect is sqlite, postgres or duckdb";
    } else {
        /* sqlite */
    }
    if (a->shape != NULL && strcmp(a->shape, "nodes") != 0 &&
        strcmp(a->shape, "records") != 0) {
        why = "--shape is records or nodes";
    }
    if (cv_by_nodes(a) && (a->records.nkeys != 0u || a->records.nrefs != 0u)) {
        why = "--key and --ref are for --shape records";
    }
    if (a->copy && *dialect != SQ_POSTGRES) {
        why = "--copy is for --dialect postgres, whose psql reads it";
    }
    if (a->compact) {
        why = "sql has no compact form";
    }
    if (a->rows != NULL) {
        why = "--rows names the list of a csv, tsv or jsonl, and sql has --table";
    }
    if (why != NULL) {
        fprintf(stderr, "codec convert: %s\n", why);
        return 2;
    }
    return 0;
}

/* `path`'s name without its directories and its last extension; NULL for standard
   input or without memory. */
static const char* cv_stem(cf_arena* ar, const char* path) {
    const char* base = path;
    const char* p;
    const char* dot;
    char*       made;
    size_t      n;

    for (p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    dot  = strrchr(base, '.');
    n    = (dot != NULL && dot != base) ? (size_t)(dot - base) : strlen(base);
    made = (strcmp(path, "-") == 0) ? NULL : (char*)cf_arena_alloc(ar, n + 1u);
    if (made != NULL) {
        memcpy(made, base, n);
        made[n] = '\0';
    }
    return made;
}

/* The script made of `t` and written where `a` says. The exit code. */
static int cv_sql_write(const cv_args* a, cv_tree* t, cf_arena* ar, const char* table,
                        sq_dialect dialect, const char* method) {
    cf_error err   = CF_ERROR_INIT;
    FILE*    stage = NULL;
    sq_out   o;
    int      rc = 2;

    /* Bytes to be packed are kept, and those for a file wait in another. */
    if (method == NULL) {
        stage = (a->out != NULL) ? out_file_stage(0) : stdout;
        if (stage == NULL) {
            fprintf(stderr, "codec: cannot write %s\n", a->out);
            return 2;
        }
#ifdef _WIN32
        (void)_setmode(_fileno(stage), _O_BINARY);
#endif
    }
    if (sq_open(&o, stage, dialect)) {
        sq_records how = a->records;

        o.copy = a->copy;
        sq_kept(t);
        how.table = table;
        rc        = cv_by_nodes(a) ? sq_nodes(&o, t, table, &err)
                                   : sq_tables(&o, t, &how, &err);
    }
    if (rc == 1) {
        fputs("codec convert: ", stderr);
        tool_line(stderr, err.message);
    } else if (rc == 2) {
        fprintf(stderr, "codec: out of memory\n");
    } else if (!sq_flush(&o) || (stage == stdout && fflush(stage) != 0)) {
        fprintf(stderr, "codec: cannot write %s\n",
                (a->out != NULL) ? a->out : "standard output");
        rc = 2;
    } else if (method != NULL) {
        const char* bytes = o.p;
        size_t      n     = o.n;

        rc = codec_pack(method, ar, &bytes, &n);
        rc = (rc == 0) ? codec_write_bytes(a->out, bytes, n) : rc;
    } else {
        /* written */
    }
    if (rc == 0 && dialect == SQ_DUCKDB && a->records.nrefs != 0u) {
        fputs("codec convert: --ref holds in the document and is no foreign key of the "
              "script: DuckDB adds none to a table that is there\n",
              stderr);
    }
    sq_close(&o);
    if (stage != NULL && stage != stdout) {
        if (rc != 0) {
            (void)fclose(stage);
        } else if (out_file_commit(stage, a->out, &err) != 0) {
            fprintf(stderr, "codec: cannot write %s\n", a->out);
            rc = 2;
        } else {
            /* the file is there, whole */
        }
    }
    return rc;
}

static CF_NOINLINE int cv_to_sql(cv_args* a, cf_arena* ar) {
    const cf_codec* from   = NULL;
    const char*     method = NULL;
    const char*     table  = a->table;
    cf_error        err    = CF_ERROR_INIT;
    sq_dialect      dialect;
    cf_detect       how;
    cf_blob         blob;
    cv_tree         t;
    cv_result       res;
    cv_say          k;
    int             rc = cv_sql_ready(a, &dialect);

    memset(&res, 0, sizeof res);
    k.cmd    = "codec convert";
    k.target = cv_sql_target();
    if (rc == 0) {
        rc = codec_read(a->in, a->as, CODEC_UNPACK, ar, &blob, &from, &how, &method,
                        &a->by);
    }
    if (rc != 0) {
        return rc;
    }
    /* The nodes are one table; of a csv the list has no name of its own either. */
    if (table == NULL && (cv_by_nodes(a) || cv_is_rows(from))) {
        table = cv_stem(ar, a->in);
        table = (table != NULL) ? table : "";
    }
    if (a->em.rules != NULL || a->em.depth != NULL) {
        rc = em_ready(&a->em);
        if (rc != 0) {
            return rc;
        }
    }
    rc = cv_read_within(ar, &blob, from, &t, a->by.depth, &err);
    if (rc == 0 && table != NULL) {
        rc = sq_table_ok(table, strlen(table), dialect, &err);
        if (rc != 0) {
            fputs("codec convert: ", stderr);
            tool_line(stderr, err.message);
            return 2;
        }
    }
    if (rc == 0 && (a->em.rules != NULL || a->em.depth != NULL)) {
        rc = em_into(&a->em, &t, CF_FALSE);
        if (rc == 0) {
            em_promoted(&a->em, k.target);
            rc = em_close(&a->em, &t, t.root);
        }
        if (rc != 0) {
            return rc;
        }
        em_say(&a->em);
    }
    rc = cv_report(&k, a, from, rc, &res, &err);
    if (rc == 0) {
        rc = codec_pack_method(a->compress, a->out, &method);
    }
    return (rc == 0) ? cv_sql_write(a, &t, ar, table, dialect, method) : rc;
}

/* The levels of what is to be written: --max-write-depth, or what was said of reading
   (D-330). 0, or 1 with the reason said. */
static CF_NOINLINE int cv_written_depth(const cv_say* k, const cv_args* a,
                                        const cv_result* res) {
    const size_t most = (a->by.write_depth != 0u) ? a->by.write_depth : a->by.depth;
    cf_error     err  = CF_ERROR_INIT;
    cf_blob      made;

    cf_blob_mem(&made, res->out.p, res->out.n, "the output");
    if (codec_within(most, k->target, &made, &err)) {
        return 0;
    }
    fprintf(stderr, "%s: ", k->cmd);
    tool_line(stderr, err.message);
    codec_report(&err);
    return 1;
}

/* `t` written by `target`, packed by --compress, to --out. */
static int cv_schema_write(const cv_args* a, const cf_dom* t, const cf_codec* target,
                           cf_arena* ar, const char* method, cf_error* err) {
    const size_t most = (a->by.write_depth != 0u) ? a->by.write_depth : a->by.depth;
    cf_sink      out;
    const char*  bytes = NULL;
    size_t       n     = 0u;
    int          rc;

    cf_sink_init(&out, NULL, 0u);
    if (!cf_dom_write_within(t, target, most, &out, err)) {
        return 1;
    }
    n = out.len;
    if (n != 0u) {
        char* const buf = (char*)cf_arena_alloc(ar, n + 1u);

        if (buf == NULL) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "out of memory");
            return 1;
        }
        cf_sink_init(&out, buf, n + 1u);
        if (!cf_dom_write_within(t, target, most, &out, err)) {
            return 1;
        }
        bytes = buf;
    }
    rc = codec_pack_method(a->compress, a->out, &method);
    rc = (rc == 0) ? codec_pack(method, ar, &bytes, &n) : rc;
    rc = (rc == 0) ? codec_write_bytes(a->out, (bytes != NULL) ? bytes : "", n) : rc;
    return (rc == 0) ? 0 : 2;
}

/* A target with a schema, which says itself what each name's type is: nothing is left
   out or spelt another way, and what the schema does not have is refused (D-339). The
   input is read by the same schema only when it is of the same format. Avro makes its
   own (D-340), so there --schema is the input's. */
static CF_NOINLINE int cv_to_schema(cv_args* a, cf_arena* ar) {
    const cf_bool   given  = cv_by_schema(a);
    const cf_bool   both   = (!given || (a->as != NULL && strcmp(a->as, a->to) == 0));
    const cf_codec* from   = NULL;
    const cf_codec* target = NULL;
    const char*     method = NULL;
    codec_schema    own    = a->by; /* the codec of it is the target's */
    cf_error        err    = CF_ERROR_INIT;
    cf_detect       how;
    cf_blob         blob;
    cf_dom*         t;
    int             rc;

    if (given && a->by.path == NULL) {
        fprintf(stderr, "codec convert: --to %s is by --schema and --message\n", a->to);
        return 2;
    }
    if (!both && a->as != NULL && codec_schema_kind(a->as)) {
        fprintf(stderr,
                "codec convert: one schema is read at a time; convert %s to json "
                "first\n",
                a->as);
        return 2;
    }
    if (a->compact || a->rows != NULL || a->em.rules != NULL || a->em.depth != NULL) {
        fprintf(stderr,
                "codec convert: --compact, --rows and the options of embedded "
                "documents are not for --to %s\n",
                a->to);
        return 2;
    }
    rc = given ? codec_schema_open(&own, a->to, ar, &target)
               : codec_named(a->to, &target);
    if (rc == 0 && (target->caps & CF_CODEC_WRITE) == 0u) {
        rc = codec_writes(target);
    }
    if (rc != 0) {
        return rc;
    }
    if (!both) {
        a->by.path = NULL;
    }
    rc =
        codec_read(a->in, a->as, CODEC_UNPACK, ar, &blob, &from, &how, &method, &a->by);
    if (rc != 0) {
        return rc;
    }
    t  = cf_dom_read_within(from, &blob, a->by.depth, NULL, &err);
    rc = (t != NULL) ? cv_schema_write(a, t, target, ar, method, &err) : 1;
    cf_dom_free(t);
    if (rc == 1) {
        fputs("codec convert: ", stderr);
        tool_line(stderr, err.message);
        codec_report(&err);
    }
    return rc;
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
                            "[--strict] [--compact] [--compress gzip|zstd] "
                            "[--max-depth <n>] [--max-write-depth <n>]\n");
        } else {
            fprintf(
                stderr,
                "codec: convert <file> --to <format> [--as <format>] [--out <file>] "
                "[--strict] [--compact] [--compress gzip|zstd] [--rows <key>] " EM_USAGE
                "\n                [--dialect sqlite|postgres|duckdb] [--shape "
                "records|nodes] "
                "[--table <name>] [--copy]\n                [--key "
                "<table>=<column>]... "
                "[--ref <table>.<column>=<table>.<column>]..."
                "\n");
            fputs("                [--max-write-depth <n>] " SCHEMA_USAGE "\n", stderr);
        }
        return 2;
    }
    if (!same_format && strcmp(a.to, "sql") == 0) {
        rc = cv_to_sql(&a, ar);
        cf_arena_free(ar);
        return rc;
    }
    if (a.dialect != NULL || a.shape != NULL || a.table != NULL ||
        a.records.nkeys != 0u || a.records.nrefs != 0u || a.copy) {
        fprintf(stderr, "codec convert: --dialect, --shape, --table, --key, "
                        "--ref and --copy are for --to sql\n");
        cf_arena_free(ar);
        return 2;
    }
    if (!same_format && (cv_by_schema(&a) || cv_by_tree(&a))) {
        rc = cv_to_schema(&a, ar);
        cf_arena_free(ar);
        return rc;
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
        rc = cv_written_depth(&k, &a, &res);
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
