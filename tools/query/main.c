/*
 * main.c - configforge-query (Y-43, Y-44, Y-45, D-246): one SQL statement that
 * reads documents and tables of SQLite and PostgreSQL, or changes one of them
 * (D-320, D-325).
 *
 *     configforge query <sql-or-file> --source <entry>[,<entry>...]
 *                       [--source ...] [--format table|json|csv|<format>] [--name
 * <key>]
 *                       [--emit-sql standard] [--max-rows <n>]
 *                       [--max-input-bytes <n>] [--timeout-ms <n>]
 *                       [--pushdown on|off] [--explain] [--stats]
 *     configforge query --document --source <what> --format <format>
 *                       [--nest <table>.<column>]... and the three limits
 *
 * The statement is read by the parser of the portable subset (subset.c).
 * Each source is staged into an in-memory SQLite, the coordinator, as a
 * table, and source() is a virtual table of it; the plan is bound to them,
 * written again as SQL and run there under an authorizer that allows
 * reading and a short list of functions only, or written for another
 * engine. Every limit is finite. Rows are printed only once the statement
 * has finished within its limits; an error prints nothing on standard
 * output. Exit 0 with rows or without, 2 for any error.
 */

#include "../args.h"
#include "configforge/cf_numeric.h"
#include "provider.h"
#include "result.h"
#include "stats.h"
#include "update.h"
#include "whole.h"

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#endif

#define Q_ERR 768
#define Q_MAX_NEST 256

/* ------------------------------------------------------------------ *
 * The authorizer and the deadline
 * ------------------------------------------------------------------ */

typedef struct q_guard {
    int             denied;
    int             late;
    const q_limits* lim;
} q_guard;

/* A second guard only: the parser has already refused what is outside the
   subset, and the coordinator sees the plan written again. */
static const char* const q_functions[] = {
    "count", "sum",  "min",    "max",     "avg",    "like", "upper",
    "lower", "trim", "length", "replace", "substr", NULL};

static int q_authorize(void* ctx, int action, const char* a, const char* b,
                       const char* db, const char* trigger) {
    q_guard* g = (q_guard*)ctx;
    size_t   i;

    (void)a;
    (void)db;
    (void)trigger;
    if (action == SQLITE_SELECT || action == SQLITE_READ) {
        return SQLITE_OK;
    }
    if (action == SQLITE_FUNCTION && b != NULL) {
        for (i = 0; q_functions[i] != NULL; ++i) {
            if (sqlite3_stricmp(b, q_functions[i]) == 0) {
                return SQLITE_OK;
            }
        }
    }
    g->denied = 1;
    return SQLITE_DENY;
}

static cf_bool q_late(q_guard* g) {
    if (!g->late && q_expired(g->lim)) {
        g->late = 1;
    }
    return g->late ? CF_TRUE : CF_FALSE;
}

static int q_progress(void* ctx) {
    return q_late((q_guard*)ctx) ? 1 : 0;
}

/* ------------------------------------------------------------------ *
 * The result, held until the statement has finished
 * ------------------------------------------------------------------ */

static void result_free(q_result* r) {
    long i;
    int  j;

    for (i = 0; i < r->rows; ++i) {
        for (j = 0; j < r->cols; ++j) {
            free(r->cells[(size_t)i * (size_t)r->cols + (size_t)j].text);
        }
    }
    for (j = 0; j < r->cols && r->names != NULL; ++j) {
        free(r->names[j].text);
    }
    free(r->names);
    free(r->cells);
    memset(r, 0, sizeof *r);
}

static char* dup_bytes(const void* p, size_t n) {
    char* s = (char*)malloc(n + 1u);
    if (s != NULL) {
        if (n != 0) {
            memcpy(s, p, n);
        }
        s[n] = '\0';
    }
    return s;
}

/* A real JSON cannot write (an infinity, not a number) is null. */
static cf_bool json_number(const char* t) {
    size_t i;

    for (i = 0; t[i] != '\0'; ++i) {
        if (!((t[i] >= '0' && t[i] <= '9') || t[i] == '-' || t[i] == '+' ||
              t[i] == '.' || t[i] == 'e' || t[i] == 'E')) {
            return CF_FALSE;
        }
    }
    return i != 0;
}

/* The statement's rows into `r`, within the result limits. */
static int collect(sqlite3* db, sqlite3_stmt* st, q_result* r, q_guard* g, char* err,
                   size_t cap) {
    int step, j;

    r->cols  = sqlite3_column_count(st);
    r->names = (q_cell*)calloc((size_t)r->cols + 1u, sizeof *r->names);
    if (r->names == NULL) {
        (void)cf_fmt(err, cap, "no room for the result");
        return 2;
    }
    for (j = 0; j < r->cols; ++j) {
        const char* name = sqlite3_column_name(st, j);
        r->names[j].n    = (name != NULL) ? strlen(name) : 0u;
        r->names[j].text = dup_bytes((name != NULL) ? name : "", r->names[j].n);
        if (r->names[j].text == NULL) {
            (void)cf_fmt(err, cap, "no room for the result");
            return 2;
        }
    }
    while ((step = sqlite3_step(st)) == SQLITE_ROW) {
        q_cell* row;
        if (r->rows >= g->lim->rows) {
            (void)cf_fmt(err, cap, "the result has more than %zu rows, the limit",
                         (size_t)g->lim->rows);
            return 2;
        }
        if (r->rows == r->cap) {
            long    ncap = (r->cap == 0) ? 64 : r->cap * 2;
            q_cell* grow = (q_cell*)realloc(
                r->cells, (size_t)ncap * ((size_t)r->cols + 1u) * sizeof *grow);
            if (grow == NULL) {
                (void)cf_fmt(err, cap, "no room for the result");
                return 2;
            }
            r->cells = grow;
            r->cap   = ncap;
        }
        row = r->cells + (size_t)r->rows * (size_t)r->cols;
        for (j = 0; j < r->cols; ++j) {
            const void* t;
            int         n;
            cf_bool     empty_blob;
            cf_value    real;
            char        digits[CF_VALUE_TEXT_MAX];

            row[j].type = sqlite3_column_type(st, j);
            t = (row[j].type == SQLITE_BLOB) ? sqlite3_column_blob(st, j)
                                             : (const void*)sqlite3_column_text(st, j);
            n = sqlite3_column_bytes(st, j);
            empty_blob = (row[j].type == SQLITE_BLOB && n == 0 &&
                          sqlite3_errcode(db) != SQLITE_NOMEM);
            row[j].i   = sqlite3_column_int64(st, j);
            row[j].r   = sqlite3_column_double(st, j);
            /* SQLite writes 15 digits of a real, which are not always the number. */
            if (row[j].type == SQLITE_FLOAT && t != NULL &&
                json_number((const char*)t)) {
                cf_value_real(&real, row[j].r);
                n = (int)cf_value_to_text(&real, digits, sizeof digits);
                t = digits;
            }
            /* No text for a value that is not NULL is SQLite out of memory;
               the length then describes nothing that can be copied. */
            if (t == NULL || n < 0) {
                n = 0;
            }
            row[j].text = (t == NULL && row[j].type != SQLITE_NULL && !empty_blob)
                              ? NULL
                              : dup_bytes((t != NULL) ? t : "", (size_t)n);
            row[j].n    = (size_t)n;
            if (row[j].text == NULL) {
                int k;
                for (k = 0; k < j; ++k) {
                    free(row[k].text);
                }
                (void)cf_fmt(err, cap, "no room for the result");
                return 2;
            }
            r->bytes += (size_t)n + 8u;
        }
        ++r->rows;
        if (r->bytes > Q_RESULT_BYTES) {
            (void)cf_fmt(err, cap, "the result has more than %zu bytes, the limit",
                         Q_RESULT_BYTES);
            return 2;
        }
    }
    /* A statement that finished late has not finished within its time. */
    if (q_late(g)) {
        (void)cf_fmt(err, cap, "the statement ran past %zu ms, the limit",
                     (size_t)g->lim->timeout_ms);
        return 2;
    }
    if (step != SQLITE_DONE) {
        (void)cf_fmt(err, cap, "%s", sqlite3_errmsg(db));
        return 2;
    }
    return 0;
}

/* ------------------------------------------------------------------ *
 * Output
 * ------------------------------------------------------------------ */

static const char* shown(const q_cell* c) {
    return (c->type == SQLITE_NULL) ? "NULL" : c->text;
}

static size_t shown_len(const q_cell* c) {
    if (c->type == SQLITE_BLOB) {
        return 3u + 2u * c->n; /* x'…' */
    }
    return (c->type == SQLITE_NULL) ? 4u : c->n;
}

static void print_blob(const q_cell* c, cf_bool json) {
    static const char hex[] = "0123456789abcdef";
    size_t            i;

    fputs(json ? "{\"$blob\": \"" : "x'", stdout);
    for (i = 0; i < c->n; ++i) {
        unsigned char byte = (unsigned char)c->text[i];
        putchar(hex[byte >> 4]);
        putchar(hex[byte & 15u]);
    }
    fputs(json ? "\"}" : "'", stdout);
}

static void pad(size_t n) {
    size_t k;

    for (k = 0; k < n; ++k) {
        putchar(' ');
    }
}

/* Each column padded to its widest cell, a header line first. */
static void print_table(const q_result* r) {
    size_t* width = (size_t*)calloc((size_t)r->cols + 1u, sizeof *width);
    long    i;
    int     j;

    if (width == NULL) {
        return;
    }
    for (j = 0; j < r->cols; ++j) {
        width[j] = r->names[j].n;
    }
    for (i = 0; i < r->rows; ++i) {
        for (j = 0; j < r->cols; ++j) {
            size_t n = shown_len(&r->cells[(size_t)i * (size_t)r->cols + (size_t)j]);
            width[j] = (n > width[j]) ? n : width[j];
        }
    }
    for (j = 0; j < r->cols; ++j) {
        fputs(r->names[j].text, stdout);
        if (j + 1 < r->cols) {
            pad(width[j] - r->names[j].n + 2u);
        }
    }
    putchar('\n');
    for (i = 0; i < r->rows; ++i) {
        for (j = 0; j < r->cols; ++j) {
            const q_cell* c = &r->cells[(size_t)i * (size_t)r->cols + (size_t)j];
            if (c->type == SQLITE_BLOB) {
                print_blob(c, CF_FALSE);
            } else {
                (void)fwrite(shown(c), 1, shown_len(c), stdout);
            }
            if (j + 1 < r->cols) {
                pad(width[j] - shown_len(c) + 2u);
            }
        }
        putchar('\n');
    }
    free(width);
}

void q_print_text(const char* p, size_t n) {
    static const char hex[] = "0123456789abcdef";
    size_t            i;

    putchar('"');
    for (i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)p[i];
        if (c == '"' || c == '\\') {
            putchar('\\');
            putchar((int)c);
        } else if (c < 0x20u) {
            fputs("\\u00", stdout);
            putchar(hex[c >> 4]);
            putchar(hex[c & 15u]);
        } else {
            putchar((int)c);
        }
    }
    putchar('"');
}

/* An array of objects, each value in its own JSON type. */
static void print_json(const q_result* r) {
    long i;
    int  j;

    putchar('[');
    for (i = 0; i < r->rows; ++i) {
        fputs((i == 0) ? "\n  {" : ",\n  {", stdout);
        for (j = 0; j < r->cols; ++j) {
            const q_cell* c = &r->cells[(size_t)i * (size_t)r->cols + (size_t)j];
            fputs((j == 0) ? "" : ", ", stdout);
            q_print_text(r->names[j].text, r->names[j].n);
            fputs(": ", stdout);
            if (c->type == SQLITE_INTEGER || c->type == SQLITE_FLOAT) {
                /* A number JSON cannot spell (inf, nan) is written null. */
                fputs(json_number(c->text) ? c->text : "null", stdout);
            } else if (c->type == SQLITE_NULL) {
                fputs("null", stdout);
            } else if (c->type == SQLITE_BLOB) {
                print_blob(c, CF_TRUE);
            } else {
                q_print_text(c->text, c->n);
            }
        }
        putchar('}');
    }
    fputs((r->rows == 0) ? "]\n" : "\n]\n", stdout);
}

/* RFC 4180: a field quoted when it holds a comma, a quote or a line end,
   a quote doubled, each record ended by CRLF. */
static void csv_field(const char* p, size_t n) {
    size_t at = 0;

    if (memchr(p, ',', n) == NULL && memchr(p, '"', n) == NULL &&
        memchr(p, '\n', n) == NULL && memchr(p, '\r', n) == NULL) {
        (void)fwrite(p, 1, n, stdout);
        return;
    }
    putchar('"');
    /* Each run up to and with a quote, then the quote again. */
    while (at < n) {
        const char* q   = (const char*)memchr(p + at, '"', n - at);
        size_t      len = (q == NULL) ? n - at : (size_t)(q - (p + at)) + 1u;
        (void)fwrite(p + at, 1, len, stdout);
        if (q != NULL) {
            putchar('"');
        }
        at += len;
    }
    putchar('"');
}

static void print_csv(const q_result* r) {
    long i;
    int  j;

    for (j = 0; j < r->cols; ++j) {
        fputs((j == 0) ? "" : ",", stdout);
        csv_field(r->names[j].text, r->names[j].n);
    }
    fputs("\r\n", stdout);
    for (i = 0; i < r->rows; ++i) {
        for (j = 0; j < r->cols; ++j) {
            const q_cell* c = &r->cells[(size_t)i * (size_t)r->cols + (size_t)j];
            fputs((j == 0) ? "" : ",", stdout);
            if (c->type == SQLITE_BLOB) {
                print_blob(c, CF_FALSE);
            } else if (c->type != SQLITE_NULL) {
                csv_field(c->text, c->n);
            }
        }
        fputs("\r\n", stdout);
    }
}

/* ------------------------------------------------------------------ *
 * The run
 * ------------------------------------------------------------------ */

static void help(FILE* to) {
    fputs("ConfigForge query: one SQL statement over documents and "
          "database tables\n\n",
          to);
    fputs("  configforge query <sql-or-file> --source <entry>[,<entry>...] "
          "[--source ...]\n",
          to);
    fputs("                    [--format table|json|csv|<format>] [--name <key>]\n"
          "                    [--emit-sql standard] [--emit-c <name>]\n",
          to);
    fputs("                    [--max-rows <n>] [--max-input-bytes <n>] "
          "[--timeout-ms <n>]\n",
          to);
    fputs("                    [--pushdown on|off] [--explain] [--stats]\n\n", to);
    fputs("  configforge query \"UPDATE <name> SET <column> = <value>[, ...] "
          "[WHERE ...]\"\n                    --source <entry> [--write]\n\n",
          to);
    fputs("  configforge query --document --source <what> --format <format>\n"
          "                    [--nest <table>.<column>]... [--max-rows <n>]\n"
          "                    [--max-input-bytes <n>] [--timeout-ms <n>]\n\n",
          to);
    fputs("An entry is [name=|schema.name=]<file>[#<selector>] or "
          "[name=|schema.name=]sqlite:<db>/<table>\n"
          "or [name=|schema.name=]postgres:<profile>/<schema>.<table>.\n",
          to);
    fputs("source('<file>[#<selector>]') reads a document inside this directory.\n",
          to);
    fputs("With --document, <what> is sqlite:<db>, sql:<file>, "
          "postgres:<profile>/<schema> or\nentries that are tables.\n",
          to);
    fputs("Exit codes: 0 done, with rows or without; 1 an UPDATE without "
          "--write that would change something; 2 any error.\n",
          to);
}

static int usage(void) {
    help(stderr);
    return 2;
}

/* The statement: a file's text when a file of that name exists, else the
   argument itself. */
static char* statement_of(const char* arg, char* err, size_t cap) {
    FILE*  f = (FILE*)cf_platform_fopen(arg, "rb");
    char*  text;
    long   size;
    size_t got;

    if (f == NULL) {
        return dup_bytes(arg, strlen(arg));
    }
    size = (fseek(f, 0, SEEK_END) == 0) ? ftell(f) : -1L;
    if (size < 0 || (unsigned long)size > (unsigned long)Q_MAX_SOURCE_BYTES ||
        fseek(f, 0, SEEK_SET) != 0) {
        (void)fclose(f);
        (void)cf_fmt(err, cap, "cannot read the statement in '%s'", arg);
        return NULL;
    }
    text = (char*)malloc((size_t)size + 1u);
    if (text == NULL) {
        (void)fclose(f);
        (void)cf_fmt(err, cap, "no room for the statement in '%s'", arg);
        return NULL;
    }
    got = fread(text, 1, (size_t)size, f);
    (void)fclose(f);
    if (got != (size_t)size) {
        free(text);
        (void)cf_fmt(err, cap, "cannot read the statement in '%s'", arg);
        return NULL;
    }
    text[got] = '\0';
    /* The parser reads to the first NUL: nothing may hide behind one. */
    if (strlen(text) != got) {
        free(text);
        (void)cf_fmt(err, cap, "the statement in '%s' holds a NUL byte", arg);
        return NULL;
    }
    return text;
}

typedef enum q_format {
    Q_FORMAT_TABLE,
    Q_FORMAT_JSON,
    Q_FORMAT_CSV,
    Q_FORMAT_DOC
} q_format;

/* What the command line asked for. */
typedef struct q_options {
    q_format        format;
    const char*     document; /* --format, any other name */
    const char*     name;     /* --name */
    const cf_codec* codec;
    int             emit;   /* --emit-sql standard, or --emit-c */
    const char*     emit_c; /* its name */
    cf_bool         write;  /* --write, of an UPDATE */
    cf_bool         whole;  /* --pushdown off */
    cf_bool         explain;
    cf_bool         stats;
    /* --document (whole.c, D-317) */
    cf_bool     whole_doc;
    cf_bool     statement; /* a flag that only a statement has */
    w_kind      kind;
    const char* rest; /* of the source, when it is no entry */
    const char* nest[Q_MAX_NEST];
    size_t      nnest;
    q_limits    lim;
} q_options;

/* The sources as the binder sees them: each one's columns as the
   coordinator holds them. */
typedef struct q_catalog {
    q_table        table[Q_MAX_SOURCES];
    q_table        view[Q_PLAN_RELATIONS];
    q_entry        view_entry[Q_PLAN_RELATIONS];
    const q_table* views[Q_PLAN_RELATIONS];
} q_catalog;

/* The reader's name and the mapping: "yaml-records", "yaml-nodes". */
static const char* adapter_of(cf_arena* ar, const char* locator, const char* view) {
    const cf_codec* codec = cf_codec_by_path(locator);
    const char*     name  = (codec != NULL) ? codec->name : "";
    size_t          n     = strlen(name) + strlen(view) + 2u;
    char*           s     = (char*)cf_arena_alloc(ar, n);

    if (s != NULL) {
        (void)cf_fmt(s, n, "%s-%s", name, view);
    }
    return s;
}

static const char* kept(cf_arena* ar, const char* s) {
    size_t n = strlen(s) + 1u;
    char*  d = (char*)cf_arena_alloc(ar, n);

    if (d != NULL) {
        memcpy(d, s, n);
    }
    return d;
}

static void table_info_sql(cf_sink* out, const q_table* t) {
    const char* s;
    int         i;

    cf_sink_puts(out, "PRAGMA ");
    for (i = 0; i < 2; ++i) {
        cf_sink_puts(out, (i == 0) ? "\"" : ".table_info(\"");
        for (s = (i == 0) ? t->schema : t->name; *s != '\0'; ++s) {
            if (*s == '"') {
                cf_sink_putc(out, '"');
            }
            cf_sink_putc(out, *s);
        }
        cf_sink_puts(out, (i == 0) ? "\"" : "\")");
    }
}

/* The columns of the staged table `t`, asked of the coordinator before the
   authorizer is set. */
static int columns_of(sqlite3* db, cf_arena* ar, q_table* t, char* err, size_t cap) {
    sqlite3_stmt* st = NULL;
    cf_sink       s;
    char*         sql;
    size_t        room = 0;
    int           step = SQLITE_ERROR;

    cf_sink_init(&s, NULL, 0);
    table_info_sql(&s, t);
    sql = (char*)cf_arena_alloc(ar, s.len + 1u);
    if (sql == NULL) {
        (void)cf_fmt(err, cap, "no room for the columns");
        return 2;
    }
    cf_sink_init(&s, sql, s.len + 1u);
    table_info_sql(&s, t);
    cf_sink_terminate(&s);
    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) {
        (void)cf_fmt(err, cap, "%s", sqlite3_errmsg(db));
        return 2;
    }
    while ((step = sqlite3_step(st)) == SQLITE_ROW) {
        const char* name = (const char*)sqlite3_column_text(st, 1);
        const char* type = (const char*)sqlite3_column_text(st, 2);

        if (t->ncols == room) {
            const char** more;
            room = (room == 0) ? 16u : room * 2u;
            more = (const char**)cf_arena_alloc(ar, 2u * room * sizeof *more);
            if (more == NULL) {
                break;
            }
            if (t->ncols != 0) {
                memcpy((void*)more, (const void*)t->column, t->ncols * sizeof *more);
                memcpy((void*)(more + room), (const void*)t->type,
                       t->ncols * sizeof *more);
            }
            t->column = more;
            t->type   = more + room;
        }
        t->column[t->ncols] = kept(ar, (name != NULL) ? name : "");
        t->type[t->ncols]   = kept(ar, (type != NULL) ? type : "");
        if (t->column[t->ncols] == NULL || t->type[t->ncols] == NULL) {
            break;
        }
        ++t->ncols;
    }
    (void)sqlite3_finalize(st);
    if (step != SQLITE_DONE) {
        (void)cf_fmt(err, cap, "no room for the columns");
        return 2;
    }
    return 0;
}

/* The bound sources' tables. */
static int catalog_sources(sqlite3* db, cf_arena* ar, const q_entries* list,
                           q_catalog* c, char* err, size_t cap) {
    size_t i;
    int    rc = 0;

    for (i = 0; i < list->count && rc == 0; ++i) {
        const q_entry* e = &list->e[i];
        q_table*       t = &c->table[i];

        t->schema   = (e->schema != NULL) ? e->schema : "main";
        t->name     = e->name;
        t->locator  = e->locator;
        t->selector = (e->kind == Q_E_SQLITE) ? e->table : e->selector;
        t->profile  = e->profile;
        t->file     = e->file;
        t->files    = e->files;
        t->adapter  = (e->kind == Q_E_SQLITE) ? "sqlite"
                      : (e->kind == Q_E_POSTGRES)
                          ? "postgres"
                          : adapter_of(ar, e->locator,
                                       (e->selector != NULL) ? "records" : "nodes");
        if (t->adapter == NULL) {
            (void)cf_fmt(err, cap, "no room for the columns");
            return 2;
        }
        rc = columns_of(db, ar, t, err, cap);
    }
    return rc;
}

/* source()'s four columns, whatever the document. */
static const char* view_columns[] = {"path", "type", "value", "present"};
static const char* view_types[]   = {"TEXT", "TEXT", "", "INTEGER"};

/* Every source() of the plan opened, and its table. */
static int open_views(q_sources* s, cf_arena* ar, const q_plan* plan, q_catalog* c,
                      q_guard* g, char* err, size_t cap) {
    size_t i;

    for (i = 0; i < plan->nrel; ++i) {
        const char* locator = plan->rel[i].locator;
        q_table*    t       = &c->view[i];
        q_entry*    e       = &c->view_entry[i];

        if (locator == NULL) {
            continue;
        }
        if (q_source_open(s, locator, err, cap) != 0 ||
            q_source_locator(locator, e, err, cap) != 0) {
            return 2;
        }
        if (q_late(g)) {
            (void)cf_fmt(err, cap, "staging ran past %zu ms, the limit",
                         (size_t)g->lim->timeout_ms);
            return 2;
        }
        t->schema   = "main";
        t->name     = "";
        t->locator  = e->locator;
        t->selector = e->selector;
        t->adapter  = adapter_of(ar, e->locator, "nodes");
        t->ncols    = 4u;
        t->column   = view_columns;
        t->type     = view_types;
        c->views[i] = t;
        if (t->adapter == NULL) {
            (void)cf_fmt(err, cap, "no room for the columns");
            return 2;
        }
    }
    return 0;
}

/* LIKE compares case, as the standard's does: SQLite's does not until it is
   told, and a build that will not be told does not run. */
static int standard_like(sqlite3* db, char* err, size_t cap) {
    sqlite3_stmt* st = NULL;
    int           ok;

    ok = sqlite3_exec(db, "PRAGMA case_sensitive_like = ON", NULL, NULL, NULL) ==
             SQLITE_OK &&
         sqlite3_prepare_v2(db, "SELECT 'a' LIKE 'A'", -1, &st, NULL) == SQLITE_OK &&
         sqlite3_step(st) == SQLITE_ROW && sqlite3_column_int(st, 0) == 0;
    (void)sqlite3_finalize(st);
    if (!ok) {
        (void)cf_fmt(err, cap, "this SQLite cannot compare case in LIKE");
        return 2;
    }
    return 0;
}

/* The plan written for the coordinator, run, its rows kept in `r`. */
static int execute(sqlite3* db, const q_plan* plan, q_result* r, q_guard* g, char* err,
                   size_t cap) {
    sqlite3_stmt* st = NULL;
    cf_sink       s;
    char*         sql;
    int           rc = standard_like(db, err, cap);

    if (rc != 0) {
        return rc;
    }
    cf_sink_init(&s, NULL, 0);
    q_plan_sql(&s, plan, Q_SQL_COORDINATOR);
    sql = (char*)malloc(s.len + 1u);
    if (sql == NULL) {
        (void)cf_fmt(err, cap, "no room for a statement");
        return 2;
    }
    cf_sink_init(&s, sql, s.len + 1u);
    q_plan_sql(&s, plan, Q_SQL_COORDINATOR);
    cf_sink_terminate(&s);
    /* From here on the statement may only read. */
    (void)sqlite3_set_authorizer(db, q_authorize, g);
    sqlite3_progress_handler(db, 1000, q_progress, g);
    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK || st == NULL ||
        !sqlite3_stmt_readonly(st)) {
        (void)cf_fmt(err, cap, "%s",
                     g->denied ? "not allowed: the statement only reads"
                               : sqlite3_errmsg(db));
        rc = 2;
    }
    free(sql);
    if (rc == 0) {
        rc = collect(db, st, r, g, err, cap);
    }
    (void)sqlite3_finalize(st);
    return rc;
}

/* The rows of the sources whose scan waited for the statement. */
static int fill_rest(sqlite3* db, cf_arena* ar, const q_plan* plan, const q_catalog* c,
                     q_staged* staged, const q_options* opt, q_budget* b, char* err,
                     size_t cap) {
    q_scan want;
    size_t i;
    int    rc = 0;

    for (i = 0; i < Q_MAX_SOURCES && rc == 0; ++i) {
        if (staged[i].p == NULL || !staged[i].p->pushes) {
            continue; /* or its rows are there */
        }
        memset(&want, 0, sizeof want);
        want.explain = opt->explain;
        rc = q_push_plan(ar, plan, &c->table[i], &staged[i].d, !opt->whole, &want, err,
                         cap);
        if (rc == 0 && b->use != Q_READS) {
            /* What the rows are found by, and what they have now. */
            const q_set* set;
            size_t       k;

            for (k = 0; k < staged[i].d.nkey; ++k) {
                want.want[staged[i].d.key[k]] = 1u;
            }
            for (set = plan->set; set != NULL; set = set->next) {
                want.want[set->to->col] = 1u;
            }
        }
        if (rc == 0) {
            rc = q_fill(db, &staged[i], &want, b, err, cap);
        }
        if (b->use == Q_READS) {
            q_staged_free(&staged[i]);
        }
    }
    return rc;
}

static int run(cf_arena* ar, q_plan* plan, const q_entries* list, const q_options* opt,
               char* err, size_t cap) {
    static q_catalog c;
    static q_staged  staged[Q_MAX_SOURCES];
    q_scan           want;
    sqlite3*         db      = NULL;
    q_sources*       sources = NULL;
    char*            text    = NULL;
    size_t           len     = 0;
    q_guard          g;
    q_budget         b;
    q_result         r;
    q_stats          st;
    q_update         u;
    size_t           i;
    int              rc = 0;

    memset(&g, 0, sizeof g);
    memset(&b, 0, sizeof b);
    memset(&r, 0, sizeof r);
    memset(&st, 0, sizeof st);
    memset(&u, 0, sizeof u);
    st.on = opt->stats;
    g.lim = &opt->lim;
    b.lim = &opt->lim;
#ifdef Q_HARD_HEAP
    (void)sqlite3_hard_heap_limit64((sqlite3_int64)Q_HEAP_LIMIT);
#else
    (void)sqlite3_soft_heap_limit64((sqlite3_int64)Q_HEAP_LIMIT);
#endif
    if (sqlite3_open(":memory:", &db) != SQLITE_OK) {
        (void)cf_fmt(err, cap, "cannot open the coordinator: %s",
                     (db != NULL) ? sqlite3_errmsg(db) : "no room");
        (void)sqlite3_close(db);
        return 2;
    }
    if (plan->set != NULL) {
        rc = q_update_open(&u, list, err, cap);
        if (u.table) {
            b.use = opt->write ? Q_CHANGES : Q_LOOKS;
        }
    }
    for (i = 0; i < list->count && rc == 0; ++i) {
        q_stats_begin(&st);
        rc = q_relate(db, &list->e[i], &b, &staged[i], err, cap);
        q_stats_end(&st, Q_DECODE);
        if (rc == 0 && !staged[i].p->pushes) {
            /* Its rows do not depend on the statement. */
            memset(&want, 0, sizeof want);
            q_stats_begin(&st);
            rc = q_fill(db, &staged[i], &want, &b, err, cap);
            q_stats_end(&st, Q_STAGING);
            if (b.use == Q_READS) {
                q_staged_free(&staged[i]);
            }
        }
        if (rc == 0 && q_late(&g)) {
            (void)cf_fmt(err, cap, "staging ran past %zu ms, the limit",
                         (size_t)opt->lim.timeout_ms);
            rc = 2;
        }
    }
    if (rc == 0) {
        rc = catalog_sources(db, ar, list, &c, err, cap);
    }
    if (rc == 0) {
        sources = q_sources_new(db, &b, err, cap);
        rc = (sources == NULL) ? 2 : open_views(sources, ar, plan, &c, &g, err, cap);
    }
    if (rc == 0) {
        rc = q_bind(ar, plan, c.table, list->count, c.views, err, cap);
    }
    if (rc == 0 && plan->set != NULL) {
        rc = q_update_row(plan, err, cap);
    }
    if (rc == 0 && opt->emit) {
        text = (opt->emit_c != NULL) ? q_emit_c(plan, opt->emit_c, err, cap)
                                     : q_emit(plan, err, cap);
        rc   = (text == NULL) ? 2 : 0;
    } else if (rc == 0) {
        q_stats_begin(&st);
        rc = fill_rest(db, ar, plan, &c, staged, opt, &b, err, cap);
        q_stats_end(&st, Q_STAGING);
        if (rc == 0) {
            q_stats_begin(&st);
            rc = execute(db, plan, &r, &g, err, cap);
            q_stats_end(&st, Q_OPERATORS);
        }
    }
    if (rc == 0 && u.table) {
        rc = q_update_table(db, &u, &staged[0], plan, &r, &opt->lim, opt->write, err,
                            cap);
    }
    for (i = 0; i < Q_MAX_SOURCES; ++i) {
        q_staged_free(&staged[i]);
    }
    (void)sqlite3_close(db);
    q_sources_free(sources);
    for (i = 0; i < Q_PLAN_RELATIONS; ++i) {
        q_entry_free(&c.view_entry[i]);
    }
    if (rc == 0 && !opt->emit && opt->format == Q_FORMAT_DOC) {
        rc = q_result_document(&r, opt->codec, opt->name, &text, &len, err, cap);
    }
    if (plan->set != NULL) {
        if (rc == 0 && !u.table) {
            rc = q_update_make(&u, plan, &r, &opt->lim, opt->write, err, cap);
        }
        q_update_close(&u);
    } else if (rc == 0) {
        if (opt->emit) {
            fputs(text, stdout);
        } else if (opt->format == Q_FORMAT_DOC) {
            (void)fwrite(text, 1, len, stdout);
        } else if (opt->format == Q_FORMAT_JSON) {
            print_json(&r);
        } else if (opt->format == Q_FORMAT_CSV) {
            print_csv(&r);
        } else {
            print_table(&r);
        }
        /* A write that failed is not asked of the flush, which may have nothing left.
         */
        if (fflush(stdout) != 0 || ferror(stdout) != 0) {
            (void)cf_fmt(err, cap, "cannot write the result");
            rc = 2;
        } else {
            q_stats_print(&st, &b, (size_t)r.rows);
        }
    }
    free(text);
    result_free(&r);
    return rc;
}

/* A budget flag's value: digits only, from 0 to `most`, the internal limit
   it lowers. */
static int budget(const char* flag, const char* text, unsigned long most,
                  unsigned long* out, char* err, size_t cap) {
    cf_u64 v = 0u;

    if (!cf_text_to_u64(text, strlen(text), &v, NULL) || v > most) {
        (void)cf_fmt(err, cap, "%s: '%s' is not a number from 0 to %zu, the limit",
                     flag, text, (size_t)most);
        return 2;
    }
    *out = (unsigned long)v;
    return 0;
}

/* A --source of --document: one that is whole, or entries that are tables. */
static int whole_source(q_options* opt, q_entries* list, const char* value, char* err,
                        size_t cap) {
    const char*  rest = NULL;
    const w_kind kind = w_source(value, &rest);
    size_t       i;
    int          rc = 0;

    if (opt->rest != NULL || (kind != W_ENTRIES && list->count != 0u)) {
        (void)cf_fmt(err, cap,
                     "--document reads one source, or entries that are tables");
        return 2;
    }
    if (kind != W_ENTRIES) {
        opt->kind = kind;
        opt->rest = rest;
        return 0;
    }
    rc = q_entries_add(list, value, err, cap);
    for (i = 0; i < list->count && rc == 0; ++i) {
        if (list->e[i].kind == Q_E_DOCUMENT) {
            (void)cf_fmt(err, cap,
                         "--document: '%s' is no table of a database; `configforge "
                         "convert` writes a document as another",
                         list->e[i].locator);
            rc = 2;
        }
    }
    return rc;
}

/* One flag and its value: 0, 2 with the reason, or -1 for no such flag. */
static int option(const char* flag, const char* value, q_options* opt, q_entries* list,
                  char* err, size_t cap) {
    unsigned long n = 0;
    int           rc;

    if (strcmp(flag, "--source") == 0) {
        return opt->whole_doc ? whole_source(opt, list, value, err, cap)
                              : q_entries_add(list, value, err, cap);
    }
    if (strcmp(flag, "--nest") == 0) {
        if (!opt->whole_doc) {
            return -1;
        }
        if (opt->nnest == Q_MAX_NEST) {
            (void)cf_fmt(err, cap, "more than %d --nest", Q_MAX_NEST);
            return 2;
        }
        opt->nest[opt->nnest++] = value;
        return 0;
    }
    if (strcmp(flag, "--format") == 0) {
        if (strcmp(value, "table") == 0) {
            opt->format = Q_FORMAT_TABLE;
        } else if (strcmp(value, "json") == 0) {
            opt->format = Q_FORMAT_JSON;
        } else if (strcmp(value, "csv") == 0) {
            opt->format = Q_FORMAT_CSV;
        } else {
            opt->format   = Q_FORMAT_DOC;
            opt->document = value;
        }
        return 0;
    }
    if (strcmp(flag, "--name") == 0) {
        opt->name = value;
        return 0;
    }
    if (strcmp(flag, "--emit-sql") == 0) {
        opt->emit      = 1;
        opt->statement = CF_TRUE;
        return (strcmp(value, "standard") == 0) ? 0 : -1;
    }
    if (strcmp(flag, "--emit-c") == 0) {
        opt->emit      = 1;
        opt->emit_c    = value;
        opt->statement = CF_TRUE;
        return 0;
    }
    if (strcmp(flag, "--pushdown") == 0) {
        opt->whole     = (strcmp(value, "off") == 0) ? CF_TRUE : CF_FALSE;
        opt->statement = CF_TRUE;
        return (opt->whole || strcmp(value, "on") == 0) ? 0 : -1;
    }
    if (strcmp(flag, "--max-rows") == 0) {
        rc = budget(flag, value,
                    (unsigned long)(opt->whole_doc ? W_ROWS : Q_RESULT_ROWS), &n, err,
                    cap);
        if (rc == 0) {
            opt->lim.rows = (long)n;
            if (opt->whole_doc) {
                opt->lim.source_rows = (long)n;
            }
        }
        return rc;
    }
    if (strcmp(flag, "--max-input-bytes") == 0) {
        rc = budget(flag, value,
                    (unsigned long)(opt->whole_doc ? W_BYTES : Q_MAX_SOURCE_BYTES), &n,
                    err, cap);
        if (rc == 0) {
            opt->lim.doc_bytes   = (size_t)n;
            opt->lim.table_bytes = (size_t)n;
        }
        return rc;
    }
    if (strcmp(flag, "--timeout-ms") == 0) {
        rc = budget(flag, value, opt->whole_doc ? W_DEADLINE_MS : Q_DEADLINE_MS, &n,
                    err, cap);
        if (rc == 0) {
            opt->lim.timeout_ms = n;
        }
        return rc;
    }
    return -1;
}

/* --format and --name together. */
static int format_ready(q_options* opt, char* err, size_t cap) {
    if (opt->name != NULL && opt->format == Q_FORMAT_JSON) {
        opt->format   = Q_FORMAT_DOC;
        opt->document = "json";
    }
    if (opt->format == Q_FORMAT_DOC) {
        opt->codec = q_result_codec(opt->document, opt->name, err, cap);
        return (opt->codec != NULL) ? 0 : 2;
    }
    if (opt->name != NULL) {
        (void)cf_fmt(err, cap, "--name: a %s has no name for its rows",
                     (opt->format == Q_FORMAT_CSV) ? "csv file" : "table");
        return 2;
    }
    return 0;
}

/* Whether the plan reads source(). */
static int uses_source(const q_plan* p) {
    size_t i;

    for (i = 0; i < p->nrel; ++i) {
        if (p->rel[i].locator != NULL) {
            return 1;
        }
    }
    return 0;
}

/* The statement read into its plan, and the plan run or exported. */
static int answer(const char* what, const q_entries* list, const q_options* opt,
                  int* no_source, char* err, size_t cap) {
    cf_arena* ar   = NULL;
    q_plan*   plan = NULL;
    char*     sql  = statement_of(what, err, cap);
    int       rc   = 2;

    if (sql != NULL) {
        ar = cf_arena_new(NULL, 0);
        if (ar == NULL) {
            (void)cf_fmt(err, cap, "no room for the statement's plan");
        } else {
            plan = q_parse(ar, sql, err, cap);
        }
    }
    if (plan != NULL && plan->set != NULL &&
        (opt->emit || opt->explain || opt->format != Q_FORMAT_TABLE)) {
        (void)cf_fmt(err, cap,
                     "UPDATE prints its changes: --format, --emit-sql and --explain "
                     "are a SELECT's");
    } else if (plan != NULL && plan->set == NULL && opt->write) {
        (void)cf_fmt(err, cap, "--write is for an UPDATE");
    } else if (plan != NULL) {
        /* A statement needs a source: --source, or source() in it. */
        *no_source = list->count == 0 && !uses_source(plan);
        /* source()'s locators are held to their policy before any file of
           this run is touched. */
        if (!*no_source && q_bind_locators(plan, err, cap) == 0) {
            rc = run(ar, plan, list, opt, err, cap);
        }
    }
    cf_arena_free(ar);
    free(sql);
    return rc;
}

/* The options of --document together: its format is written by its codec. */
static int whole_ready(q_options* opt, const q_entries* list, char* err, size_t cap) {
    const char* format = (opt->format == Q_FORMAT_JSON)  ? "json"
                         : (opt->format == Q_FORMAT_CSV) ? "csv"
                                                         : opt->document;

    if (opt->statement || (opt->rest == NULL && list->count == 0u) || format == NULL) {
        return -1;
    }
    opt->codec = cf_codec_by_name(format);
    if (opt->codec == NULL || opt->codec->encoder == NULL ||
        (opt->codec->caps & CF_CODEC_WRITE) == 0u ||
        opt->codec->encoder_state_size > CF_ENCODER_STATE_MAX) {
        (void)cf_fmt(err, cap, "'%s' is no format that is written", format);
        return 2;
    }
    if (cv_is_rows(opt->codec)) {
        (void)cf_fmt(err, cap,
                     "--document: %s holds one table, and no document of them", format);
        return 2;
    }
    if (opt->name != NULL) {
        (void)cf_fmt(err, cap, "--name: a document's lists have their tables' names");
        return 2;
    }
    return 0;
}

/* The document written: 0, or 2 with the reason and nothing on standard output. */
static CF_NOINLINE int whole_write(cv_tree* t, const cf_codec* to, char* err,
                                   size_t cap) {
    cv_result res;
    cf_error  e  = CF_ERROR_INIT;
    int       rc = cv_write(t, to, &res, 0u, &e);

    if (res.nfindings != 0u) {
        (void)cf_fmt(err, cap, "%s: %s, which %s cannot hold", res.findings[0].path,
                     cv_words(res.findings[0].kind), to->name);
        return 2;
    }
    if (rc != 0) {
        (void)cf_fmt(err, cap, "%s", e.message);
        return 2;
    }
    if (res.as_text != 0u) {
        fprintf(
            stderr,
            "query: %s carries no types: %lu value(s) that were numbers, booleans or "
            "nulls are written as their text\n",
            to->name, (unsigned long)res.as_text);
    }
    if (res.rounded != 0u) {
        fprintf(
            stderr,
            "query: %s does not hold every digit: %lu long number(s) are written as "
            "the nearest real number\n",
            to->name, (unsigned long)res.rounded);
    }
    if (fwrite(res.out.p, 1, res.out.n, stdout) != res.out.n || fflush(stdout) != 0) {
        (void)cf_fmt(err, cap, "cannot write the result");
        return 2;
    }
    return 0;
}

static CF_NOINLINE int whole(const q_entries* list, const q_options* opt, char* err,
                             size_t cap) {
    w_db    w;
    cv_tree t;
    int     rc;

    memset(&w, 0, sizeof w);
    w.lim = &opt->lim;
    w.ar  = cf_arena_new(NULL, 0);
    if (w.ar == NULL) {
        return w_no_room(err, cap);
    }
    rc = w_open(&w, opt->kind, opt->rest, list, err, cap);
    if (rc == 0) {
        rc = w_tree(&w, opt->nest, opt->nnest, &t, err, cap);
    }
    w_close(&w);
    if (rc == 0) {
        rc = whole_write(&t, opt->codec, err, cap);
    }
    if (rc == 0 && (w.views != 0u || w.triggers != 0u)) {
        fprintf(stderr, "query: not in the document: %lu views, %lu triggers\n",
                (unsigned long)w.views, (unsigned long)w.triggers);
    }
    cf_arena_free(w.ar);
    return rc;
}

/* The limits of --document in the place of a statement's. */
static void whole_limits(q_limits* lim) {
    lim->rows        = W_ROWS;
    lim->source_rows = W_ROWS;
    lim->heap        = W_HEAP;
    lim->staging     = W_BYTES;
    lim->doc_bytes   = W_BYTES;
    lim->table_bytes = W_BYTES;
    lim->timeout_ms  = W_DEADLINE_MS;
}

int tool_main(int argc, char** argv) {
    static q_entries list;
    static q_options opt;
    const char*      what      = NULL;
    int              no_source = 0;
    char             err[Q_ERR];
    int              i, rc = 0;

#if defined(_WIN32)
    /* "\n" on every platform. */
    (void)_setmode(_fileno(stdout), _O_BINARY);
#endif
    err[0] = '\0';
    if (argc == 2 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        help(stdout);
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        printf("ConfigForge query %s\n", cf_version());
        return 0;
    }
    q_limits_init(&opt.lim);
    /* It says what the other flags mean, wherever it stands. */
    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--document") == 0) {
            opt.whole_doc = CF_TRUE;
            whole_limits(&opt.lim);
        }
    }
    for (i = 1; i < argc && rc == 0; ++i) {
        if (strcmp(argv[i], "--document") == 0) {
            continue;
        }
        if (strcmp(argv[i], "--explain") == 0) {
            opt.explain   = CF_TRUE;
            opt.statement = CF_TRUE;
        } else if (strcmp(argv[i], "--write") == 0) {
            opt.write     = CF_TRUE;
            opt.statement = CF_TRUE;
        } else if (strcmp(argv[i], "--stats") == 0) {
            opt.stats     = CF_TRUE;
            opt.statement = CF_TRUE;
        } else if (strncmp(argv[i], "--", 2) == 0) {
            rc = (i + 1 < argc)
                     ? option(argv[i], argv[i + 1], &opt, &list, err, sizeof err)
                     : -1;
            ++i;
        } else if (what != NULL) {
            rc = -1;
        } else {
            what = argv[i];
        }
    }
    if (rc == 0 && (what == NULL) != (opt.whole_doc != CF_FALSE)) {
        rc = -1;
    }
    if (rc == 0) {
        rc = opt.whole_doc ? whole_ready(&opt, &list, err, sizeof err)
                           : format_ready(&opt, err, sizeof err);
    }
    if (rc == 0) {
        rc = q_entries_check(&list, err, sizeof err);
    }
    if (rc == 0) {
        rc = opt.whole_doc ? whole(&list, &opt, err, sizeof err)
                           : answer(what, &list, &opt, &no_source, err, sizeof err);
    }
    q_entries_free(&list);
    if (rc == -1 || no_source) {
        return usage();
    }
    if (rc != 0 && err[0] != '\0') {
        fprintf(stderr, "query: %s\n", err);
    }
    return rc;
}
