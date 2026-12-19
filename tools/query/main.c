/*
 * main.c - configforge-query (Y-43, D-246): one read-only SQL statement
 * over documents and SQLite tables.
 *
 *     configforge query <sql-or-file> --source <entry>[,<entry>...]
 *                       [--source ...] [--format table|json|csv]
 *
 * Each source is staged into an in-memory SQLite, the coordinator, as a
 * table; the statement runs there under an authorizer that allows reading
 * and a short list of functions only. Every limit is finite. Rows are
 * printed only once the statement has finished within its limits; an
 * error prints nothing on standard output. Exit 0 with rows or without,
 * 2 for any error.
 */

#include "source.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#endif

#define Q_ERR 768

/* ------------------------------------------------------------------ *
 * The authorizer and the deadline
 * ------------------------------------------------------------------ */

typedef struct q_guard {
    int    denied;
    time_t start;
    int    late;
} q_guard;

static const char* const q_functions[] = {"count", "sum",      "min",    "max",
                                          "avg",   "coalesce", "length", "lower",
                                          "upper", "abs",      NULL};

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
    if (!g->late && difftime(time(NULL), g->start) > (double)Q_DEADLINE_SECONDS) {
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

typedef struct q_cell {
    int type; /* SQLITE_INTEGER, SQLITE_FLOAT, SQLITE_TEXT, SQLITE_BLOB, SQLITE_NULL */
    char*  text;
    size_t n;
} q_cell;

typedef struct q_result {
    int     cols;
    q_cell* names; /* the columns' names, one per column */
    q_cell* cells; /* rows * cols */
    long    rows;
    long    cap;
    size_t  bytes;
} q_result;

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
        if (r->rows >= Q_RESULT_ROWS) {
            (void)cf_fmt(err, cap, "the result has more than %d rows, the limit",
                         (int)Q_RESULT_ROWS);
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

            row[j].type = sqlite3_column_type(st, j);
            t = (row[j].type == SQLITE_BLOB) ? sqlite3_column_blob(st, j)
                                             : (const void*)sqlite3_column_text(st, j);
            n = sqlite3_column_bytes(st, j);
            empty_blob = (row[j].type == SQLITE_BLOB && n == 0 &&
                          sqlite3_errcode(db) != SQLITE_NOMEM);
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
    if (step != SQLITE_DONE) {
        if (g->late) {
            (void)cf_fmt(err, cap, "the statement ran past %d seconds, the limit",
                         (int)Q_DEADLINE_SECONDS);
        } else {
            (void)cf_fmt(err, cap, "%s", sqlite3_errmsg(db));
        }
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

static void json_text(const char* p, size_t n) {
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
            json_text(r->names[j].text, r->names[j].n);
            fputs(": ", stdout);
            if (c->type == SQLITE_INTEGER || c->type == SQLITE_FLOAT) {
                /* A number JSON cannot spell (inf, nan) is written null. */
                fputs(json_number(c->text) ? c->text : "null", stdout);
            } else if (c->type == SQLITE_NULL) {
                fputs("null", stdout);
            } else if (c->type == SQLITE_BLOB) {
                print_blob(c, CF_TRUE);
            } else {
                json_text(c->text, c->n);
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

static int usage(void) {
    fputs("ConfigForge query: one read-only SQL statement over documents and "
          "SQLite tables\n\n",
          stderr);
    fputs("  configforge query <sql-or-file> --source <entry>[,<entry>...] "
          "[--source ...]\n",
          stderr);
    fputs("                    [--format table|json|csv]\n\n", stderr);
    fputs("An entry is [name=|schema.name=]<file>[#<selector>] or "
          "[name=|schema.name=]sqlite:<db>/<table>.\n",
          stderr);
    fputs("Exit codes: 0 done, with rows or without; 2 any error.\n", stderr);
    return 2;
}

/* The statement: a file's text when a file of that name exists, else the
   argument itself. */
static char* statement_of(const char* arg, char* err, size_t cap) {
    FILE*  f = fopen(arg, "rb");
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
    return text;
}

/* SQLite's own parser skips comments and empty statements. A prepared
   second statement is never stepped, and the same authorizer is active. */
static cf_bool no_second_statement(sqlite3* db, const char* tail) {
    sqlite3_stmt* next = NULL;
    cf_bool       ok   = CF_TRUE;

    if (tail != NULL && *tail != '\0') {
        ok =
            (sqlite3_prepare_v2(db, tail, -1, &next, NULL) == SQLITE_OK && next == NULL)
                ? CF_TRUE
                : CF_FALSE;
        (void)sqlite3_finalize(next);
    }
    return ok;
}

typedef enum q_format { Q_FORMAT_TABLE, Q_FORMAT_JSON, Q_FORMAT_CSV } q_format;

static int run(const char* sql, const q_entries* list, q_format format, char* err,
               size_t cap) {
    sqlite3*      db   = NULL;
    sqlite3_stmt* st   = NULL;
    const char*   tail = NULL;
    q_guard       g;
    q_budget      b;
    q_result      r;
    size_t        i;
    int           rc = 0;

    memset(&g, 0, sizeof g);
    memset(&b, 0, sizeof b);
    memset(&r, 0, sizeof r);
    g.start = time(NULL);
    b.start = g.start;
#if SQLITE_VERSION_NUMBER >= 3031000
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
    for (i = 0; i < list->count && rc == 0; ++i) {
        rc = q_stage(db, &list->e[i], &b, err, cap);
        if (rc == 0 && q_late(&g)) {
            (void)cf_fmt(err, cap, "staging ran past %d seconds, the limit",
                         (int)Q_DEADLINE_SECONDS);
            rc = 2;
        }
    }
    if (rc == 0) {
        /* From here on the statement may only read. */
        (void)sqlite3_set_authorizer(db, q_authorize, &g);
        sqlite3_progress_handler(db, 1000, q_progress, &g);
        if (sqlite3_prepare_v2(db, sql, -1, &st, &tail) != SQLITE_OK || st == NULL) {
            (void)cf_fmt(err, cap, "%s",
                         g.denied ? "not allowed: the statement only reads"
                         : (st == NULL && sqlite3_errcode(db) == SQLITE_OK)
                             ? "no statement"
                             : sqlite3_errmsg(db));
            rc = 2;
        } else if (!no_second_statement(db, tail)) {
            (void)cf_fmt(err, cap, "one statement only: '%s' follows it", tail);
            rc = 2;
        } else if (!sqlite3_stmt_readonly(st)) {
            (void)cf_fmt(err, cap, "not allowed: the statement only reads");
            rc = 2;
        }
    }
    if (rc == 0) {
        rc = collect(db, st, &r, &g, err, cap);
    }
    (void)sqlite3_finalize(st);
    (void)sqlite3_close(db);
    if (rc == 0) {
        if (format == Q_FORMAT_JSON) {
            print_json(&r);
        } else if (format == Q_FORMAT_CSV) {
            print_csv(&r);
        } else {
            print_table(&r);
        }
        if (fflush(stdout) != 0) {
            (void)cf_fmt(err, cap, "cannot write the result");
            rc = 2;
        }
    }
    result_free(&r);
    return rc;
}

int main(int argc, char** argv) {
    static q_entries list;
    const char*      what   = NULL;
    q_format         format = Q_FORMAT_TABLE;
    char             err[Q_ERR];
    char*            sql;
    int              i, rc = 0;

#if defined(_WIN32)
    /* "\n" on every platform. */
    (void)_setmode(_fileno(stdout), _O_BINARY);
#endif
    err[0] = '\0';
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        printf("ConfigForge query %s\n", cf_version());
        return 0;
    }
    for (i = 1; i < argc && rc == 0; ++i) {
        if (strcmp(argv[i], "--source") == 0 && i + 1 < argc) {
            rc = q_entries_add(&list, argv[++i], err, sizeof err);
        } else if (strcmp(argv[i], "--format") == 0 && i + 1 < argc) {
            ++i;
            if (strcmp(argv[i], "table") == 0) {
                format = Q_FORMAT_TABLE;
            } else if (strcmp(argv[i], "json") == 0) {
                format = Q_FORMAT_JSON;
            } else if (strcmp(argv[i], "csv") == 0) {
                format = Q_FORMAT_CSV;
            } else {
                q_entries_free(&list);
                return usage();
            }
        } else if (strncmp(argv[i], "--", 2) == 0 || what != NULL) {
            q_entries_free(&list);
            return usage();
        } else {
            what = argv[i];
        }
    }
    if (rc == 0 && (what == NULL || list.count == 0)) {
        q_entries_free(&list);
        return usage();
    }
    if (rc == 0) {
        rc = q_entries_check(&list, err, sizeof err);
    }
    if (rc == 0) {
        sql = statement_of(what, err, sizeof err);
        rc  = (sql == NULL) ? 2 : run(sql, &list, format, err, sizeof err);
        free(sql);
    }
    q_entries_free(&list);
    if (rc != 0) {
        fprintf(stderr, "query: %s\n", err);
    }
    return rc;
}
