/*
 * hover.c - `configforge gen hover` (Y-40-m, D-219): the contract's
 * schema written again, each key's hover text holding what the contract
 * says of it and, from a report, where its value came from.
 *
 *     configforge gen hover --schema <schema> --report <report> [--out <file>]
 *
 * No language server of ours: yaml-language-server and Taplo (Even Better
 * TOML) already show a schema's text on hover. They read different
 * members - yaml-language-server prefers "markdownDescription", Taplo
 * reads "description" as Markdown - so both are written: the description
 * as plain text, the Markdown beside it.
 *
 * Value-blind whatever the report's mode: nothing of a value in the
 * report is written, a refusal is named by its kind, and a sensitive
 * key shows only the source that set it. A default comes from the
 * contract, never the report, and a sensitive key's default is not
 * written, as cf_schema_write leaves it out.
 */

#include "../out_file.h"
#include "gen.h"

#include <configforge/cf_doctor.h>

#include <configforge/cf_platform.h>
#include <configforge/configforge.h>

#include <float.h>
#include <stdio.h>
#include <string.h>

static int hover_usage(void) {
    fputs("  configforge gen hover --schema <schema> --report <report> "
          "[--out <file>]\n",
          stderr);
    return 2;
}

/* Text from a schema or a report, in a code span when `md` (as many
   backticks around it as its longest run of them, plus one, so the span
   holds whatever it holds), and with a control character written as '?'
   either way: a source's name or a place is text from a report, and
   text in a span does nothing in the editor that shows it. */
static void hv_code(cf_sink* o, const char* p, size_t n, cf_bool md) {
    size_t run = 0, longest = 0, i;

    for (i = 0; i < n; ++i) {
        run     = (p[i] == '`') ? run + 1 : 0;
        longest = (run > longest) ? run : longest;
    }
    if (md) {
        for (i = 0; i <= longest; ++i) {
            cf_sink_putc(o, '`');
        }
        if (n > 0 && (p[0] == '`' || p[n - 1] == '`')) {
            cf_sink_putc(o, ' ');
        }
    }
    for (i = 0; i < n; ++i) {
        unsigned char c  = (unsigned char)p[i];
        char          ch = p[i];

        if (c < 0x20u || c == 0x7fu) {
            ch = '?';
        }
        cf_sink_putc(o, ch);
    }
    if (md) {
        if (n > 0 && (p[0] == '`' || p[n - 1] == '`')) {
            cf_sink_putc(o, ' ');
        }
        for (i = 0; i <= longest; ++i) {
            cf_sink_putc(o, '`');
        }
    }
}

static void hv_code_z(cf_sink* o, const char* z, cf_bool md) {
    hv_code(o, z, strlen(z), md);
}

static void hv_value(cf_sink* o, const cf_value* v, cf_bool md) {
    char buf[CF_VALUE_TEXT_MAX + 1];

    if (v->type == CF_TYPE_TEXT) {
        hv_code(o, v->u.t.p, v->u.t.n, md);
    } else if (cf_value_to_text(v, buf, sizeof buf) != 0) {
        hv_code_z(o, buf, md);
    }
}

/* A default as the contract declares it: a scalar's value, or a list's
   values in order. */
static void hv_default(cf_sink* o, const cf_def* d, cf_bool md) {
    size_t i;

    if (d->list_mode == CF_LIST_NONE) {
        hv_value(o, &d->default_value, md);
        return;
    }
    if (d->list_default_count == 0) {
        cf_sink_puts(o, "an empty list");
        return;
    }
    for (i = 0; i < d->list_default_count; ++i) {
        cf_sink_puts(o, (i == 0) ? "" : ", ");
        hv_value(o, &d->list_defaults[i], md);
    }
}

static cf_bool hv_default_shown(const cf_def* d) {
    return d->has_default && (d->flags & CF_SENSITIVE) == 0;
}

/* A place as the report wrote it, less its column: `site.toml:2`. */
static void hv_place(cf_sink* o, const char* at, cf_bool md) {
    size_t len;
    long   line, column;

    if (cf_doctor_place(at, &len, &line, &column) && column != 0 &&
        len < CF_PLATFORM_NAME_MAX) {
        size_t   k;
        cf_value v;
        char     num[CF_VALUE_TEXT_MAX + 1];
        char     buf[CF_PLATFORM_NAME_MAX + CF_VALUE_TEXT_MAX + 2];

        cf_value_int(&v, (cf_i64)line);
        k = cf_value_to_text(&v, num, sizeof num);
        memcpy(buf, at, len);
        buf[len] = ':';
        memcpy(buf + len + 1u, num, k);
        hv_code(o, buf, len + 1u + k, md);
        return;
    }
    hv_code_z(o, at, md);
}

/* "`site.toml` at `site.toml:2`", or the source alone when the candidate
   has no place. */
static void hv_who(cf_sink* o, const cf_doctor_value* c, cf_bool md) {
    hv_code_z(o, (c->source != NULL) ? c->source : "?", md);
    if (c->at != NULL) {
        cf_sink_puts(o, " at ");
        hv_place(o, c->at, md);
    }
}

/* A range by its ends; NULL for one nobody set. */
static void hv_range(cf_sink* o, const cf_value* lo, const cf_value* hi, cf_bool after,
                     cf_bool md) {
    cf_sink_puts(o, after ? " " : "");
    if (lo != NULL && hi != NULL) {
        cf_sink_puts(o, "From ");
        hv_value(o, lo, md);
        cf_sink_puts(o, " to ");
        hv_value(o, hi, md);
    } else if (lo != NULL) {
        cf_sink_puts(o, "At least ");
        hv_value(o, lo, md);
    } else if (hi != NULL) {
        cf_sink_puts(o, "At most ");
        hv_value(o, hi, md);
    } else {
        cf_sink_puts(o, "Any number");
    }
    cf_sink_puts(o, ".");
}

/* What the contract says: default, range or enum, length, sensitivity,
   deprecation; nothing when it says none of them. */
static void hv_contract(cf_sink* o, const cf_def* d, cf_bool md) {
    cf_bool any = CF_FALSE;

    if (hv_default_shown(d)) {
        cf_sink_puts(o, "Default: ");
        hv_default(o, d, md);
        cf_sink_puts(o, ".");
        any = CF_TRUE;
    }
    if (d->has_range && d->type == CF_TYPE_INT) {
        cf_value lo, hi;
        cf_value_int(&lo, d->imin);
        cf_value_int(&hi, d->imax);
        hv_range(o, (d->imin != CF_I64_MIN) ? &lo : NULL,
                 (d->imax != CF_I64_MAX) ? &hi : NULL, any, md);
        any = CF_TRUE;
    }
    if (d->step != 0) {
        cf_sink_fmt(o, "%sA multiple of %I.", any ? " " : "", d->step);
        any = CF_TRUE;
    }
#if CF_WITH_REAL
    if (d->has_range && d->type == CF_TYPE_REAL) {
        cf_value lo, hi;
        cf_value_real(&lo, d->rmin);
        cf_value_real(&hi, d->rmax);
        hv_range(o, (d->rmin > -DBL_MAX) ? &lo : NULL, (d->rmax < DBL_MAX) ? &hi : NULL,
                 any, md);
        any = CF_TRUE;
    }
#endif
    if (d->type == CF_TYPE_TEXT && d->allowed != NULL) {
        size_t i;
        cf_sink_puts(o, any ? " One of " : "One of ");
        for (i = 0; d->allowed[i] != NULL; ++i) {
            cf_sink_puts(o, (i == 0) ? "" : ", ");
            hv_code_z(o, d->allowed[i], md);
        }
        cf_sink_puts(o, ".");
        any = CF_TRUE;
    }
    if (d->format != CF_FORMAT_NONE) {
        cf_sink_puts(o, any ? " In the format " : "In the format ");
        hv_code_z(o, cf_text_format_name(d->format), md);
        cf_sink_puts(o, ".");
        any = CF_TRUE;
    }
    if (d->type == CF_TYPE_TEXT && d->max_len != 0) {
        cf_sink_fmt(o, "%sFrom %zu to %zu characters.", any ? " " : "", d->min_len,
                    d->max_len);
        any = CF_TRUE;
    }
    if ((d->flags & CF_UNIQUE) != 0) {
        cf_sink_puts(o, any ? " Each value once." : "Each value once.");
        any = CF_TRUE;
    }
    if ((d->flags & CF_FILE_RELATIVE) != 0) {
        cf_sink_puts(o, any ? " Relative to this file." : "Relative to this file.");
        any = CF_TRUE;
    }
    if ((d->flags & CF_SENSITIVE) != 0) {
        cf_sink_puts(o, any ? " Sensitive: its value is never shown."
                            : "Sensitive: its value is never shown.");
        any = CF_TRUE;
    }
    if ((d->flags & CF_DEPRECATED) != 0) {
        cf_sink_puts(o, any ? " Deprecated" : "Deprecated");
        if (d->replaced_by != NULL) {
            cf_sink_puts(o, "; use ");
            hv_code_z(o, d->replaced_by, md);
        }
        cf_sink_puts(o, ".");
    }
}

/* A key of the contract in the report: `r` is NULL for one that the report lacks. */
typedef struct hv_seen {
    const cf_doctor_report* r;
    cf_doctor_key           k;
} hv_seen;

/* What the report says of the key: which source set it and where, and
   what it was set over. Value-blind (the file's comment). */
static void hv_report(cf_sink* o, const cf_def* d, const hv_seen* k, cf_bool md) {
    const cf_bool secret =
        ((d->flags & CF_SENSITIVE) != 0 || (k->r != NULL && k->k.sensitive)) ? CF_TRUE
                                                                             : CF_FALSE;
    cf_doctor_value won, c;
    cf_bool         any = CF_FALSE;
    size_t          j;

    for (j = 0; !any && cf_doctor_report_value(k->r, &k->k, j, &won); ++j) {
        any = (won.outcome == NULL) ? CF_TRUE : CF_FALSE;
    }
    if (!any) {
        cf_sink_puts(o, "This key is not set by any source in this report.");
    } else if (won.is_default) {
        cf_sink_puts(o, "In this report it is the default: no source sets it.");
    } else if (secret) {
        /* Its source, and nothing that could narrow down its value. */
        cf_sink_puts(o, "In this report it is set by ");
        hv_code_z(o, (won.source != NULL) ? won.source : "?", md);
        cf_sink_puts(o, ".");
        return;
    } else {
        cf_bool over = CF_FALSE;

        cf_sink_puts(o, "In this report it is set by ");
        hv_who(o, &won, md);
        for (j = 0; cf_doctor_report_value(k->r, &k->k, j, &c); ++j) {
            if (c.outcome == NULL || strcmp(c.outcome, "shadowed") != 0) {
                continue;
            }
            cf_sink_puts(o, over ? ", and over " : ", over ");
            if (c.is_default) {
                cf_sink_puts(o, "the default");
                if (hv_default_shown(d)) {
                    cf_sink_puts(o, " ");
                    hv_default(o, d, md);
                }
            } else {
                hv_who(o, &c, md);
            }
            over = CF_TRUE;
        }
        cf_sink_puts(o, ".");
    }
    /* A sensitive key's refusals stay out with the rest of it. */
    if (secret) {
        return;
    }
    /* A refusal by its kind: the library's reason for a plain key can
       quote the value. */
    for (j = 0; cf_doctor_report_value(k->r, &k->k, j, &c); ++j) {
        if (c.outcome == NULL || strcmp(c.outcome, "rejected") != 0) {
            continue;
        }
        cf_sink_puts(o, " The value from ");
        hv_who(o, &c, md);
        cf_sink_puts(o, " was refused (");
        cf_sink_puts(o, (c.reason_kind != NULL) ? c.reason_kind : "invalid");
        cf_sink_puts(o, ").");
    }
}

/* A key's whole hover text into `o`: its description, the contract, the
   report, a blank line between them in Markdown and a space in text. */
static void hv_text(cf_sink* o, const cf_def* d, const hv_seen* k, cf_bool md) {
    const char* gap = md ? "\n\n" : " ";
    size_t      start;

    if (d->description != NULL && d->description[0] != '\0') {
        cf_sink_puts(o, d->description);
        cf_sink_puts(o, gap);
    }
    start = o->len;
    hv_contract(o, d, md);
    if (o->len != start) {
        cf_sink_puts(o, gap);
    }
    hv_report(o, d, k, md);
}

/* The report's entry for the key `d` declares. A list has none of its
   own name: the report keeps its elements as <key>.0, <key>.1, ... and
   its length as <key>.count, whose candidates are the sources that set
   the list (or its default), so the list's hover reads them from there. */
static void hv_key(const cf_doctor_report* r, const cf_def* d, hv_seen* out) {
    const size_t len = strlen(d->key);
    char         count[CF_KEY_MAX + 8];
    cf_bool      found = cf_doctor_report_find(r, d->key, len, &out->k);

    if (!found && d->list_mode != CF_LIST_NONE && len + 7u <= sizeof count) {
        memcpy(count, d->key, len);
        memcpy(count + len, ".count", 7u);
        found = cf_doctor_report_find(r, count, len + 6u, &out->k);
    }
    out->r = found ? r : NULL;
}

/* hv_text measured and then written into the arena; NULL when there is
   no room. */
static const char* hv_compose(cf_arena* ar, const cf_def* d, const hv_seen* k,
                              cf_bool md) {
    cf_sink o;
    char*   p;

    cf_sink_init(&o, NULL, 0);
    hv_text(&o, d, k, md);
    p = (char*)cf_arena_alloc(ar, o.len + 1u);
    if (p == NULL) {
        return NULL;
    }
    cf_sink_init(&o, p, o.len + 1u);
    hv_text(&o, d, k, md);
    cf_sink_terminate(&o);
    return p;
}

/* The schema written, whole or not at all, to `path`, or to standard
   output when it is NULL. 0, or 2. */
static int hv_write(const cf_contract* ct, const char* title, const char* const* md,
                    const char* path, cf_arena* ar, cf_error* err) {
    size_t need = cf_contract_write(ct, title, CF_TRUE, md, NULL, 0, err);
    char*  buf;

    if (need == 0) {
        fprintf(stderr, "gen: %s\n", err->message);
        return 2;
    }
    buf = (char*)cf_arena_alloc(ar, need + 1u);
    if (buf == NULL ||
        cf_contract_write(ct, title, CF_TRUE, md, buf, need + 1u, err) != need) {
        fprintf(stderr, "gen: %s\n", (buf == NULL) ? "cannot start" : err->message);
        return 2;
    }
    if (path == NULL) {
        if (fwrite(buf, 1, need, stdout) != need || fflush(stdout) != 0) {
            fputs("gen: cannot write the schema to standard output\n", stderr);
            return 2;
        }
        return 0;
    }
    if (out_file_write(path, buf, need, err) != 0) {
        fprintf(stderr, "gen: %s\n", err->message);
        return 2;
    }
    return 0;
}

int gen_hover(int argc, char** argv) {
    const char*       schema = NULL;
    const char*       rpath  = NULL;
    const char*       out    = NULL;
    const char*       title  = NULL;
    const char**      md;
    cf_arena*         ar;
    cf_contract*      ct;
    cf_doctor*        D;
    cf_doctor_report* r;
    cf_blob           blob;
    cf_error          err = CF_ERROR_INIT;
    size_t            i, n;
    int               rc;

    for (i = 0; i + 1 < (size_t)argc; i += 2) {
        if (strcmp(argv[i], "--schema") == 0 && schema == NULL) {
            schema = argv[i + 1];
        } else if (strcmp(argv[i], "--report") == 0 && rpath == NULL) {
            rpath = argv[i + 1];
        } else if (strcmp(argv[i], "--out") == 0 && out == NULL) {
            out = argv[i + 1];
        } else {
            return hover_usage();
        }
    }
    if (i != (size_t)argc || schema == NULL || rpath == NULL) {
        return hover_usage();
    }
    ar = cf_arena_new(NULL, 0);
    ct = cf_contract_new(NULL);
    if (ar == NULL || ct == NULL) {
        fprintf(stderr, "gen: cannot start\n");
        cf_contract_free(ct);
        cf_arena_free(ar);
        return 2;
    }
    /* The contract, and its title from the same bytes. */
    if (!cf_blob_file(&blob, ar, schema, &err) ||
        !cf_contract_schema(ct, blob.p, blob.n, schema, &err) ||
        !gen_schema_title(&blob, ar, &title, &err)) {
        fprintf(stderr, "gen: %s\n", err.message);
        cf_contract_free(ct);
        cf_arena_free(ar);
        return 2;
    }
    cf_contract_seal(ct);
    D = cf_doctor_new();
    if (D == NULL) {
        fprintf(stderr, "gen: cannot start\n");
        cf_contract_free(ct);
        cf_arena_free(ar);
        return 2;
    }
    /* No value of any key, so nothing below can show one. */
    cf_doctor_redact_all(D, CF_TRUE);
    r = cf_doctor_report_open(D, rpath, &err);
    if (r == NULL) {
        fprintf(stderr, "gen: %s\n", err.message);
        cf_doctor_free(D);
        cf_contract_free(ct);
        cf_arena_free(ar);
        return 2;
    }
    n  = cf_contract_count(ct);
    md = (const char**)cf_arena_calloc(ar, (n + 1u) * sizeof *md);
    rc = (md == NULL) ? 2 : 0;
    for (i = 0; rc == 0 && i < n; ++i) {
        const cf_def* d = cf_contract_at(ct, i);
        hv_seen       k;
        const char*   text;

        hv_key(r, d, &k);
        md[i] = hv_compose(ar, d, &k, CF_TRUE);
        text  = hv_compose(ar, d, &k, CF_FALSE);
        if (md[i] == NULL || text == NULL || !cf_contract_describe(ct, i, text)) {
            rc = 2;
        }
    }
    if (rc != 0) {
        fprintf(stderr, "gen: cannot start\n");
    } else {
        /* Reuse the operation's error storage even when hv_write is inlined. */
        rc = hv_write(ct, title, md, out, ar, &err);
    }
    cf_doctor_report_close(r);
    cf_doctor_free(D);
    cf_contract_free(ct);
    cf_arena_free(ar);
    return rc;
}
