/*
 * result_doc.c - the rows of a statement as a list of tables in any format that is
 * written (Q-1, D-314): given straight to the format's encoder, once to count the bytes
 * and once for them, with no document in between.
 */

#include "result.h"

#include "configforge/cf_error.h"
#include "configforge/cf_text.h"

#include <sqlite3.h>
#include <stdlib.h>
#include <string.h>

/* The formats whose document is a table: a list needs a name in it. */
static const char* const top_is_table[] = {"toml", "xml", "bson"};

/* Whether the format's text begins with the names of the columns. */
static int is_table_text(const char* name) {
    return strcmp(name, "tsv") == 0;
}

/* Whether the format is the rows and nothing else, which it has under "rows". */
static int is_rows_text(const char* name) {
    return is_table_text(name) || strcmp(name, "jsonl") == 0;
}

const cf_codec* q_result_codec(const char* format, const char* name, char* err,
                               size_t cap) {
    const cf_codec* c     = cf_codec_by_name(format);
    cf_u32          holds = 0u;
    size_t          i;

    if (c == NULL || c->encoder == NULL || (c->caps & CF_CODEC_WRITE) == 0u) {
        cf_sink s;

        cf_sink_init(&s, err, cap);
        cf_sink_puts(&s, "'");
        cf_sink_puts(&s, format);
        cf_sink_puts(&s, "' is no format that is written; these are: table json csv");
        for (i = 0; i < cf_codec_count(); ++i) {
            c = cf_codec_at(i);
            if (c->encoder != NULL && cf_format_holds(c->name, &holds) &&
                (holds & CF_HOLDS_TABLE_ARRAYS) != 0u && strcmp(c->name, "json") != 0 &&
                strcmp(c->name, "csv") != 0) {
                cf_sink_puts(&s, " ");
                cf_sink_puts(&s, c->name);
            }
        }
        cf_sink_terminate(&s);
        return NULL;
    }
    if (!cf_format_holds(c->name, &holds) || (holds & CF_HOLDS_TABLE_ARRAYS) == 0u) {
        (void)cf_fmt(err, cap, "%s has no list of tables, which the rows are", c->name);
        return NULL;
    }
    if (is_rows_text(c->name)) {
        if (name != NULL) {
            (void)cf_fmt(err, cap, "--name: a %s file has no name for its rows",
                         c->name);
            return NULL;
        }
        return c;
    }
    for (i = 0; i < sizeof top_is_table / sizeof top_is_table[0] && name == NULL; ++i) {
        if (strcmp(top_is_table[i], c->name) == 0) {
            (void)cf_fmt(err, cap,
                         "%s has no list at its top: give its key with --name",
                         c->name);
            return NULL;
        }
    }
    return c;
}

static int is_utf8(const q_cell* c) {
    return c->n == 0u || cf_text_utf8_valid(c->text, c->n) == c->n;
}

/* What no document of `c` can hold, by the row and the column. */
static int check_cells(const q_result* r, const cf_codec* c, char* err, size_t cap) {
    const int nulls = is_table_text(c->name);
    cf_u32    holds = 0u;
    long      i;
    int       j, k;

    for (j = 0; j < r->cols; ++j) {
        if (!is_utf8(&r->names[j])) {
            (void)cf_fmt(err, cap, "the name of column %d is not UTF-8", j + 1);
            return 2;
        }
        for (k = 0; k < j; ++k) {
            if (r->names[j].n == r->names[k].n &&
                memcmp(r->names[j].text, r->names[k].text, r->names[j].n) == 0) {
                (void)cf_fmt(
                    err, cap,
                    "two columns are named '%s', which %s cannot hold: give one "
                    "another name with AS",
                    r->names[j].text, c->name);
                return 2;
            }
        }
    }
    (void)cf_format_holds(c->name, &holds);
    for (i = 0; i < r->rows; ++i) {
        for (j = 0; j < r->cols; ++j) {
            const q_cell* cell = &r->cells[(size_t)i * (size_t)r->cols + (size_t)j];
            const int     type = cell->type;

            if (type == SQLITE_TEXT && !is_utf8(cell)) {
                (void)cf_fmt(err, cap, "row %zu, column '%s' is text that is not UTF-8",
                             (size_t)i + 1u, r->names[j].text);
                return 2;
            }

            if (type == SQLITE_BLOB ||
                (type == SQLITE_NULL && !nulls && (holds & CF_HOLDS_NULL) == 0u)) {
                (void)cf_fmt(err, cap,
                             "row %zu, column '%s' is %s, which %s cannot hold",
                             (size_t)i + 1u, r->names[j].text,
                             (type == SQLITE_BLOB) ? "a BLOB" : "NULL", c->name);
                return 2;
            }
        }
    }
    return 0;
}

static cf_bool put_cell(const cf_doc_sink* to, const q_cell* name, const q_cell* c) {
    static const cf_loc at = {"", 0, 0};
    cf_value            v;

    memset(&v, 0, sizeof v);
    if (c->type == SQLITE_INTEGER) {
        v.type = CF_TYPE_INT;
        v.u.i  = c->i;
#if CF_WITH_REAL
    } else if (c->type == SQLITE_FLOAT) {
        v.type = CF_TYPE_REAL;
        v.u.r  = c->r;
#endif
    } else if (c->type == SQLITE_NULL) {
        v.type = CF_TYPE_NULL;
    } else {
        cf_value_text(&v, c->text, c->n);
    }
    return to->scalar(to->ctx, (name != NULL) ? name->text : NULL,
                      (name != NULL) ? name->n : 0u, &v, CF_FALSE, &at);
}

/* The document into `out`. 0, or 2 with what the encoder would not take. */
static int put_rows(const q_result* r, const cf_codec* c, const char* name,
                    cf_sink* out, char* err, size_t cap) {
    cf_doc_sink to;
    const char* key   = is_rows_text(c->name) ? "rows" : name;
    long        i     = -1;
    int         j     = 0;
    cf_bool     ok    = CF_TRUE;
    cf_bool     inner = CF_FALSE;
    union {
        cf_i64 align;
        char   b[CF_ENCODER_STATE_MAX];
    } state;

    memset(&to, 0, sizeof to);
    if (c->encoder_state_size > sizeof state.b || !c->encoder(out, state.b, &to)) {
        (void)cf_fmt(err, cap, "no room for the %s writer", c->name);
        return 2;
    }
    if (key != NULL) {
        ok = to.begin_table(to.ctx, NULL, 0);
    }
    ok = ok && to.begin_array(to.ctx, key, (key != NULL) ? strlen(key) : 0u);
    if (ok && is_table_text(c->name)) { /* the columns first (csv_internal.h) */
        ok = to.begin_array(to.ctx, NULL, 0);
        for (j = 0; j < r->cols && ok; ++j) {
            q_cell n = r->names[j];

            n.type = SQLITE_TEXT;
            ok     = put_cell(&to, NULL, &n);
        }
        ok = ok && to.end(to.ctx);
    }
    if (!ok) {
        (void)cf_fmt(err, cap, "%s cannot hold a list named '%s'", c->name,
                     (key != NULL) ? key : "");
        return 2;
    }
    for (i = 0; i < r->rows && ok; ++i) {
        ok = to.begin_table(to.ctx, NULL, 0);
        for (j = 0; j < r->cols && ok; ++j) {
            ok    = put_cell(&to, &r->names[j],
                             &r->cells[(size_t)i * (size_t)r->cols + (size_t)j]);
            inner = ok ? CF_FALSE : CF_TRUE;
        }
        ok = ok && to.end(to.ctx);
    }
    if (!ok) {
        if (inner) {
            (void)cf_fmt(err, cap, "row %zu, column '%s' is what %s cannot hold",
                         (size_t)i, r->names[j - 1].text, c->name);
        } else {
            (void)cf_fmt(err, cap, "row %zu is what %s cannot hold", (size_t)i,
                         c->name);
        }
        return 2;
    }
    if (!to.end(to.ctx) || (key != NULL && !to.end(to.ctx))) {
        (void)cf_fmt(err, cap, "%s cannot hold a list of %zu", c->name,
                     (size_t)r->rows);
        return 2;
    }
    return 0;
}

int q_result_document(const q_result* r, const cf_codec* c, const char* name,
                      char** out, size_t* n, char* err, size_t cap) {
    cf_sink s;
    char*   buf;
    int     rc = check_cells(r, c, err, cap);

    if (rc != 0) {
        return rc;
    }
    cf_sink_init(&s, NULL, 0);
    rc = put_rows(r, c, name, &s, err, cap);
    if (rc != 0) {
        return rc;
    }
    buf = (char*)malloc(s.len + 1u);
    if (buf == NULL) {
        (void)cf_fmt(err, cap, "no room for the result");
        return 2;
    }
    cf_sink_init(&s, buf, s.len + 1u);
    rc = put_rows(r, c, name, &s, err, cap);
    if (rc != 0) {
        free(buf);
        return rc;
    }
    *out = buf;
    *n   = s.len;
    return 0;
}
