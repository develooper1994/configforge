/*
 * lite.c - a SQLite table as a relation of configforge-query, read from its
 * database opened read-only (Y-43, D-246).
 */

#include "provider.h"

#include <stdlib.h>
#include <string.h>

typedef struct lite_state {
    const q_entry* e;
    q_budget*      b;
    sqlite3*       src;
    sqlite3_stmt*  from;
    q_column*      column;
    q_datum*       row;
    size_t         count;
    long           rows;
    size_t         input; /* the bytes of the values copied */
} lite_state;

/* A declared type written as it is only when it is words, digits and a
   size: anything else is left out, and the column has no affinity. */
static cf_bool plain_type(const char* t) {
    for (; *t != '\0'; ++t) {
        char c = *t;
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_' || c == ' ' || c == '(' || c == ')' ||
              c == ',')) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* STRICT was introduced with PRAGMA table_list. An older SQLite cannot
   read a STRICT table and does not need the metadata query. */
static int copy_strict(sqlite3* src, const char* table, int* strict) {
    sqlite3_stmt* st = NULL;
    int           rc;
    if (sqlite3_libversion_number() < 3037000) {
        return SQLITE_OK;
    }
    rc = sqlite3_prepare_v2(src,
                            "SELECT strict FROM pragma_table_list "
                            "WHERE schema = 'main' AND name = ? COLLATE NOCASE",
                            -1, &st, NULL);
    if (rc == SQLITE_OK) {
        rc = sqlite3_bind_text(st, 1, table, -1, SQLITE_STATIC);
    }
    if (rc == SQLITE_OK) {
        rc = sqlite3_step(st);
        if (rc == SQLITE_ROW) {
            *strict = sqlite3_column_int(st, 0);
            rc      = SQLITE_OK;
        } else if (rc == SQLITE_DONE) {
            rc = SQLITE_OK;
        }
    }
    (void)sqlite3_finalize(st);
    return rc;
}

/* The deadline, checked while the source database runs its SELECT: a view
   that computes for long, rows or none, is stopped there. */
static int source_progress(void* ctx) {
    q_budget* b = (q_budget*)ctx;

    if (!b->late && q_expired(b->lim)) {
        b->late = 1;
    }
    return b->late;
}

/* The columns, typed as the table declares them. */
static int lite_columns(lite_state* s, char* err, size_t cap) {
    int    strict = 0;
    size_t i;

    s->count  = (size_t)sqlite3_column_count(s->from);
    s->column = (q_column*)calloc(s->count + 1u, sizeof *s->column);
    s->row    = (q_datum*)calloc(s->count + 1u, sizeof *s->row);
    if (s->column == NULL || s->row == NULL) {
        (void)cf_fmt(err, cap, "no room for '%s'", s->e->locator);
        return 2;
    }
    for (i = 0; i < s->count; ++i) {
        const char* decl = sqlite3_column_decltype(s->from, (int)i);
        if (decl != NULL && sqlite3_stricmp(decl, "ANY") == 0) {
            if (copy_strict(s->src, s->e->table, &strict) != SQLITE_OK) {
                (void)cf_fmt(err, cap, "%s: cannot read table metadata: %s",
                             s->e->locator, sqlite3_errmsg(s->src));
                return 2;
            }
            break;
        }
    }
    for (i = 0; i < s->count; ++i) {
        const char* decl = sqlite3_column_decltype(s->from, (int)i);
        const char* name = sqlite3_column_name(s->from, (int)i);

        s->column[i].name = (name != NULL) ? name : "";
        /* In a STRICT table ANY preserves the inserted storage class.
           The equivalent staging column in a non-STRICT table has no type. */
        s->column[i].type = (decl != NULL && plain_type(decl) &&
                             !(strict && sqlite3_stricmp(decl, "ANY") == 0))
                                ? decl
                                : "";
    }
    return 0;
}

static int lite_open(void** state, const q_entry* e, q_budget* b, q_relation_desc* d,
                     char* err, size_t cap) {
    lite_state* s   = (lite_state*)calloc(1u, sizeof *s);
    char*       sql = NULL;
    size_t      n   = 0;
    size_t      i;
    int         rc;

    *state = s;
    if (s == NULL) {
        (void)cf_fmt(err, cap, "no room for '%s'", e->locator);
        return 2;
    }
    s->e = e;
    s->b = b;
    if (sqlite3_open_v2(e->locator, &s->src, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        (void)cf_fmt(err, cap, "cannot open the database '%s': %s", e->locator,
                     (s->src != NULL) ? sqlite3_errmsg(s->src) : "no room");
        return 2;
    }
    sqlite3_progress_handler(s->src, 1000, source_progress, b);
    /* The name quoted, each quote in it doubled. */
    sql = (char*)malloc(sizeof "SELECT * FROM \"\"" + 2u * strlen(e->table));
    if (sql != NULL) {
        n = cf_fmt(sql, sizeof "SELECT * FROM \"\"", "SELECT * FROM \"");
        for (i = 0; e->table[i] != '\0'; ++i) {
            if (e->table[i] == '"') {
                sql[n++] = '"';
            }
            sql[n++] = e->table[i];
        }
        sql[n++] = '"';
        sql[n]   = '\0';
    }
    if (sql == NULL ||
        sqlite3_prepare_v2(s->src, sql, -1, &s->from, NULL) != SQLITE_OK) {
        (void)cf_fmt(err, cap, "%s: %s", e->locator,
                     (sql == NULL) ? "no room" : sqlite3_errmsg(s->src));
        free(sql);
        return 2;
    }
    free(sql);
    rc          = lite_columns(s, err, cap);
    d->identity = e->locator;
    d->column   = s->column;
    d->count    = s->count;
    return rc;
}

/* The value at `i` of the row, its bytes as long as the row is. The type is
   asked first: a number asked for its text is a text from then on. */
static void lite_datum(sqlite3_stmt* st, int i, q_datum* d) {
    memset(d, 0, sizeof *d);
    switch (sqlite3_column_type(st, i)) {
    case SQLITE_INTEGER:
        d->kind = Q_D_INT;
        d->i    = (cf_i64)sqlite3_column_int64(st, i);
        break;
    case SQLITE_FLOAT:
#if CF_WITH_REAL
        d->kind = Q_D_REAL;
        d->r    = sqlite3_column_double(st, i);
#endif
        break;
    case SQLITE_TEXT:
        d->kind = Q_D_TEXT;
        d->p    = (const char*)sqlite3_column_text(st, i);
        break;
    case SQLITE_BLOB:
        d->kind = Q_D_BLOB;
        d->p    = (const char*)sqlite3_column_blob(st, i);
        break;
    default:
        break;
    }
    d->n = (size_t)sqlite3_column_bytes(st, i);
}

static int lite_next(void* state, q_batch* out, char* err, size_t cap) {
    lite_state*     s    = (lite_state*)state;
    const q_limits* lim  = s->b->lim;
    int             step = sqlite3_step(s->from);
    size_t          i;

    out->at   = s->row;
    out->rows = 0u;
    if (step == SQLITE_DONE) {
        return 0;
    }
    if (step != SQLITE_ROW) {
        if (s->b->late) {
            (void)cf_fmt(err, cap, "staging ran past %zu ms, the limit",
                         (size_t)lim->timeout_ms);
        } else {
            (void)cf_fmt(err, cap, "%s: %s", s->e->locator, sqlite3_errmsg(s->src));
        }
        return 2;
    }
    if (++s->rows > Q_MAX_ROWS) {
        (void)cf_fmt(err, cap, "%s/%s: more than %d rows, the limit of a source",
                     s->e->locator, s->e->table, (int)Q_MAX_ROWS);
        return 2;
    }
    for (i = 0; i < s->count; ++i) {
        q_datum* d = &s->row[i];

        lite_datum(s->from, (int)i, d);
        if (d->kind == Q_D_TEXT && d->p == NULL) {
            (void)cf_fmt(err, cap, "no room for '%s'", s->e->locator);
            return 2;
        }
        if (d->n > lim->table_bytes - s->input) {
            (void)cf_fmt(err, cap, "%s/%s: more than %zu bytes, the limit of a source",
                         s->e->locator, s->e->table, lim->table_bytes);
            return 2;
        }
        s->input += d->n;
        d->cost = d->n + 8u;
    }
    out->rows = 1u;
    return 0;
}

static void lite_close(void* state) {
    lite_state* s = (lite_state*)state;

    if (s != NULL) {
        (void)sqlite3_finalize(s->from);
        (void)sqlite3_close(s->src);
        free(s->column);
        free(s->row);
        free(s);
    }
}

const q_provider q_provider_sqlite = {CF_FALSE, lite_open, NULL, lite_next, lite_close};
