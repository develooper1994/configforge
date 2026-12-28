/*
 * lite.c - a SQLite table as a relation of configforge-query, read from its
 * database opened read-only (Y-43, D-246), and changed by an UPDATE with --write
 * (Q-13, D-325).
 */

#include "provider.h"

#include "configforge/cf_platform.h"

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
    /* Of an UPDATE: */
    sqlite3_stmt* named; /* what the columns' names and types are the text of */
    int         ahead;  /* columns of `from` before the table's own: the row's number */
    const char* number; /* the name of that number, or NULL where a row has none */
    cf_i64*     ids;    /* each row's */
    size_t      room;
    size_t*     key;  /* the primary key of a table without them */
    char**      rule; /* the collation that the key holds each of its columns to */
    size_t      nkey;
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

static cf_bool has_word(const char* type, const char* word) {
    const size_t n = strlen(word);

    for (; *type != '\0'; ++type) {
        if (sqlite3_strnicmp(type, word, (int)n) == 0) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* What a column of the declared type makes of a value: SQLite's own five rules, in
   their order ("Determination Of Column Affinity"). */
static q_takes takes_of(const char* decl, int strict) {
    if (decl == NULL || decl[0] == '\0' ||
        (strict && sqlite3_stricmp(decl, "ANY") == 0)) {
        return Q_T_ANY;
    }
    if (has_word(decl, "INT")) {
        return Q_T_INT;
    }
    if (has_word(decl, "CHAR") || has_word(decl, "CLOB") || has_word(decl, "TEXT")) {
        return Q_T_TEXT;
    }
    if (has_word(decl, "BLOB")) {
        return Q_T_ANY;
    }
    return (has_word(decl, "REAL") || has_word(decl, "FLOA") || has_word(decl, "DOUB"))
               ? Q_T_REAL
               : Q_T_NUMERIC;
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
        s->column[i].type  = (decl != NULL && plain_type(decl) &&
                              !(strict && sqlite3_stricmp(decl, "ANY") == 0))
                                 ? decl
                                 : "";
        s->column[i].takes = takes_of(decl, strict);
    }
    return 0;
}

/* One statement over the table's name, its number in *out where it gives a row:
   SQLite's code, SQLITE_DONE without one. */
static int ask(lite_state* s, const char* sql, long* out) {
    sqlite3_stmt* st = NULL;
    int           rc = sqlite3_prepare_v2(s->src, sql, -1, &st, NULL);

    if (rc == SQLITE_OK) {
        rc = sqlite3_bind_text(st, 1, s->e->table, -1, SQLITE_STATIC);
    }
    if (rc == SQLITE_OK) {
        rc   = sqlite3_step(st);
        *out = (long)sqlite3_column_int64(st, 0);
    }
    (void)sqlite3_finalize(st);
    return rc;
}

static int said(const lite_state* s, char* err, size_t cap) {
    if (s->b->late || q_expired(s->b->lim)) {
        (void)cf_fmt(err, cap, "%s: the changes ran past %zu ms, the limit",
                     s->e->locator, (size_t)s->b->lim->timeout_ms);
    } else {
        (void)cf_fmt(err, cap, "%s: %s", s->e->locator, sqlite3_errmsg(s->src));
    }
    return 2;
}

/* The primary key's columns, for a table whose rows have no number, and the collation
   of each in the key: it need not be the column's, by which two rows may be one. */
static int lite_key(lite_state* s, char* err, size_t cap) {
    sqlite3_stmt* st = NULL;
    int           step;
    size_t        i;

    s->key  = (size_t*)calloc(s->count + 1u, sizeof *s->key);
    s->rule = (char**)calloc(s->count + 1u, sizeof *s->rule);
    if (s->key == NULL || s->rule == NULL) {
        (void)cf_fmt(err, cap, "no room for '%s'", s->e->locator);
        return 2;
    }
    if (sqlite3_prepare_v2(
            s->src,
            "SELECT x.name, x.coll FROM pragma_index_list(?1) AS l, "
            "pragma_index_xinfo(l.name) AS x WHERE l.origin = 'pk' AND x.key = 1 "
            "ORDER BY x.seqno",
            -1, &st, NULL) != SQLITE_OK ||
        sqlite3_bind_text(st, 1, s->e->table, -1, SQLITE_STATIC) != SQLITE_OK) {
        (void)sqlite3_finalize(st);
        return said(s, err, cap);
    }
    while ((step = sqlite3_step(st)) == SQLITE_ROW && s->nkey < s->count) {
        const char* name = (const char*)sqlite3_column_text(st, 0);
        const char* rule = (const char*)sqlite3_column_text(st, 1);

        for (i = 0; i < s->count; ++i) {
            if (name != NULL && strcmp(name, s->column[i].name) == 0) {
                s->rule[s->nkey] =
                    sqlite3_mprintf("%s", (rule != NULL) ? rule : "BINARY");
                if (s->rule[s->nkey] == NULL) {
                    (void)sqlite3_finalize(st);
                    (void)cf_fmt(err, cap, "no room for '%s'", s->e->locator);
                    return 2;
                }
                s->key[s->nkey++] = i;
                break;
            }
        }
    }
    (void)sqlite3_finalize(st);
    if (step != SQLITE_DONE) {
        return said(s, err, cap);
    }
    if (s->nkey == 0u) {
        (void)cf_fmt(err, cap, "%s/%s: nothing names one row of it", s->e->locator,
                     s->e->table);
        return 2;
    }
    return 0;
}

/* The columns that SQLite computes, told before the change and not by it. */
static int lite_made(lite_state* s, char* err, size_t cap) {
    sqlite3_stmt* st = NULL;
    int           step;
    size_t        i;

    if (sqlite3_prepare_v2(s->src,
                           "SELECT name FROM pragma_table_xinfo(?1) WHERE hidden > 1",
                           -1, &st, NULL) != SQLITE_OK ||
        sqlite3_bind_text(st, 1, s->e->table, -1, SQLITE_STATIC) != SQLITE_OK) {
        (void)sqlite3_finalize(st);
        return said(s, err, cap);
    }
    while ((step = sqlite3_step(st)) == SQLITE_ROW) {
        const char* name = (const char*)sqlite3_column_text(st, 0);

        for (i = 0; i < s->count; ++i) {
            if (name != NULL && strcmp(name, s->column[i].name) == 0) {
                s->column[i].takes = Q_T_MADE;
            }
        }
    }
    (void)sqlite3_finalize(st);
    return (step == SQLITE_DONE) ? 0 : said(s, err, cap);
}

/* How a row is found again, and the scan that gives it. */
static int lite_rows(lite_state* s, const char* sql, char* err, size_t cap) {
    static const char* const names[] = {"rowid", "_rowid_", "oid"};
    char*                    numbered;
    long                     n = 0;
    size_t                   i, k;
    int                      rc;

    /* A virtual table has no page of its own. */
    rc = ask(s,
             "SELECT 1 FROM main.sqlite_master WHERE type = 'table' AND rootpage > 0 "
             "AND name = ?1 COLLATE NOCASE AND name NOT LIKE 'sqlite~_%' ESCAPE '~'",
             &n);
    if (rc == SQLITE_DONE) {
        (void)cf_fmt(err, cap, "%s/%s: UPDATE changes a table, and no view",
                     s->e->locator, s->e->table);
        return 2;
    }
    if (rc != SQLITE_ROW) {
        return said(s, err, cap);
    }
    if (lite_made(s, err, cap) != 0) {
        return 2;
    }
    for (i = 0; i < sizeof names / sizeof names[0] && s->number == NULL; ++i) {
        for (k = 0; k < s->count && sqlite3_stricmp(s->column[k].name, names[i]) != 0;
             ++k) {
        }
        s->number = (k == s->count) ? names[i] : NULL;
    }
    if (s->number != NULL) {
        sqlite3_stmt* st = NULL;

        numbered = sqlite3_mprintf("SELECT %s, %s", s->number, sql + strlen("SELECT "));
        rc = (numbered != NULL) ? sqlite3_prepare_v2(s->src, numbered, -1, &st, NULL)
                                : SQLITE_NOMEM;
        sqlite3_free(numbered);
        if (rc == SQLITE_OK) {
            s->named = s->from;
            s->from  = st;
            s->ahead = 1;
            return 0;
        }
        (void)sqlite3_finalize(st);
        if (rc != SQLITE_ERROR) {
            return said(s, err, cap);
        }
        s->number = NULL; /* WITHOUT ROWID */
    }
    return lite_key(s, err, cap);
}

/* The transaction of an UPDATE that is written, from before the first row is read, so
   that no other program changes one in between. */
static int lite_begin(lite_state* s, char* err, size_t cap) {
    const unsigned long used = cf_platform_now_ms() - s->b->lim->start_ms;
    const unsigned long left =
        (used < s->b->lim->timeout_ms) ? s->b->lim->timeout_ms - used : 0ul;

    (void)sqlite3_busy_timeout(s->src, (int)left);
    if (sqlite3_exec(s->src,
                     "PRAGMA foreign_keys = ON; PRAGMA trusted_schema = OFF; "
                     "BEGIN IMMEDIATE",
                     NULL, NULL, NULL) != SQLITE_OK) {
        return said(s, err, cap);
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
    if (sqlite3_open_v2(e->locator, &s->src,
                        (b->use == Q_CHANGES) ? SQLITE_OPEN_READWRITE
                                              : SQLITE_OPEN_READONLY,
                        NULL) != SQLITE_OK) {
        (void)cf_fmt(err, cap, "cannot open the database '%s': %s", e->locator,
                     (s->src != NULL) ? sqlite3_errmsg(s->src) : "no room");
        return 2;
    }
    sqlite3_progress_handler(s->src, 1000, source_progress, b);
    if (b->use == Q_CHANGES && lite_begin(s, err, cap) != 0) {
        return 2;
    }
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
    rc = lite_columns(s, err, cap);
    if (rc == 0 && b->use != Q_READS) {
        long triggers = 0;

        rc = lite_rows(s, sql, err, cap);
        if (rc == 0 &&
            ask(s,
                "SELECT count(*) FROM main.sqlite_master WHERE type = 'trigger' AND "
                "tbl_name = ?1 COLLATE NOCASE",
                &triggers) != SQLITE_ROW) {
            rc = said(s, err, cap);
        }
        d->key      = s->key;
        d->nkey     = s->nkey;
        d->triggers = (unsigned long)triggers;
    }
    free(sql);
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
        d->kind = Q_D_REAL;
        d->r    = sqlite3_column_double(st, i);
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
    if (++s->rows > lim->source_rows) {
        (void)cf_fmt(err, cap, "%s/%s: more than %d rows, the limit of a source",
                     s->e->locator, s->e->table, (int)lim->source_rows);
        return 2;
    }
    if (s->ahead != 0) {
        const size_t at = (size_t)s->rows - 1u;

        if (at == s->room) {
            const size_t room = (s->room == 0u) ? 64u : s->room * 2u;
            cf_i64*      grow = (cf_i64*)realloc(s->ids, room * sizeof *grow);

            if (grow == NULL) {
                (void)cf_fmt(err, cap, "no room for '%s'", s->e->locator);
                return 2;
            }
            s->ids  = grow;
            s->room = room;
        }
        s->ids[at] = (cf_i64)sqlite3_column_int64(s->from, 0);
    }
    for (i = 0; i < s->count; ++i) {
        q_datum* d = &s->row[i];

        lite_datum(s->from, (int)i + s->ahead, d);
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
    size_t      i;

    if (s != NULL) {
        (void)sqlite3_finalize(s->from);
        (void)sqlite3_finalize(s->named);
        (void)sqlite3_close(s->src);
        free(s->column);
        free(s->row);
        free(s->ids);
        free(s->key);
        for (i = 0; s->rule != NULL && i < s->nkey; ++i) {
            sqlite3_free(s->rule[i]);
        }
        free((void*)s->rule);
        free(s);
    }
}

static cf_i64 lite_number(void* state, size_t row) {
    return ((const lite_state*)state)->ids[row];
}

static void change_sql(cf_sink* out, const lite_state* s, const q_changes* c) {
    size_t i;

    /* ABORT in the place of what a constraint says: REPLACE would take another row
       away, or write another value. */
    cf_sink_puts(out, "UPDATE OR ABORT main.");
    q_name_sql(out, s->e->table);
    for (i = 0; i < c->cols; ++i) {
        cf_sink_puts(out, (i == 0u) ? " SET " : ", ");
        q_name_sql(out, s->column[c->col[i]].name);
        cf_sink_fmt(out, " = ?%zu", i + 1u);
    }
    if (s->nkey == 0u) {
        cf_sink_fmt(out, " WHERE %s = ?%zu", s->number, c->cols + 1u);
    }
    for (i = 0; i < s->nkey; ++i) {
        cf_sink_puts(out, (i == 0u) ? " WHERE " : " AND ");
        q_name_sql(out, s->column[s->key[i]].name);
        cf_sink_fmt(out, " = ?%zu COLLATE ", c->cols + i + 1u);
        q_name_sql(out, s->rule[i]);
    }
}

static int bound(sqlite3_stmt* st, size_t at, const q_datum* d) {
    const int   i = (int)at;
    const char* p = (d->p != NULL) ? d->p : "";

    switch (d->kind) {
    case Q_D_INT:
        return sqlite3_bind_int64(st, i, (sqlite3_int64)d->i);
    case Q_D_REAL:
        return sqlite3_bind_double(st, i, d->r);
    case Q_D_TEXT:
        return sqlite3_bind_text(st, i, p, (int)d->n, SQLITE_STATIC);
    case Q_D_BLOB:
        return sqlite3_bind_blob(st, i, p, (int)d->n, SQLITE_STATIC);
    case Q_D_NULL:
    default:
        break;
    }
    return sqlite3_bind_null(st, i);
}

/* The transaction is undone where the connection is closed without its end. */
static int lite_change(void* state, q_changes* c, char* err, size_t cap) {
    lite_state* const s    = (lite_state*)state;
    const size_t      nkey = (s->nkey != 0u) ? s->nkey : 1u;
    sqlite3_stmt*     st   = NULL;
    cf_sink           sql;
    char*             text;
    const int         all = sqlite3_total_changes(s->src);
    size_t            i, k;
    int               rc = 0;

    (void)sqlite3_reset(s->from);
    cf_sink_init(&sql, NULL, 0);
    change_sql(&sql, s, c);
    text = (char*)malloc(sql.len + 1u);
    if (text == NULL) {
        (void)cf_fmt(err, cap, "no room for the changes");
        return 2;
    }
    cf_sink_init(&sql, text, sql.len + 1u);
    change_sql(&sql, s, c);
    cf_sink_terminate(&sql);
    if (sqlite3_prepare_v2(s->src, text, -1, &st, NULL) != SQLITE_OK) {
        rc = said(s, err, cap);
    }
    free(text);
    for (k = 0; k < c->rows && rc == 0; ++k) {
        c->at = k;
        for (i = 0; i < c->cols && rc == 0; ++i) {
            rc = (bound(st, i + 1u, &c->to[k * c->cols + i]) == SQLITE_OK)
                     ? 0
                     : said(s, err, cap);
        }
        for (i = 0; i < nkey && rc == 0; ++i) {
            rc = (bound(st, c->cols + i + 1u, &c->key[k * nkey + i]) == SQLITE_OK)
                     ? 0
                     : said(s, err, cap);
        }
        if (rc == 0 && (sqlite3_step(st) != SQLITE_DONE || q_expired(s->b->lim))) {
            rc = said(s, err, cap);
        } else if (rc == 0 && sqlite3_changes(s->src) != 1) {
            (void)cf_fmt(err, cap, "%s: its key is of %d rows, not one", s->e->locator,
                         sqlite3_changes(s->src));
            rc = 2;
        } else {
            /* the row is changed */
        }
        (void)sqlite3_reset(st);
    }
    (void)sqlite3_finalize(st);
    if (rc == 0) {
        c->at   = c->rows;
        c->more = (size_t)(sqlite3_total_changes(s->src) - all) - c->rows;
        if (sqlite3_exec(s->src, "COMMIT", NULL, NULL, NULL) != SQLITE_OK) {
            rc = said(s, err, cap);
        }
    }
    return rc;
}

const q_provider q_provider_sqlite = {CF_FALSE,   lite_open,   NULL,       lite_next,
                                      lite_close, lite_number, lite_change};
