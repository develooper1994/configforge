/*
 * script.c - what --document reads (Q-4, D-317): a SQLite database opened read-only, a
 * script of SQL run in an empty one under an authorizer, or entries that were staged;
 * and the tables that are in it.
 */

#include "provider.h"
#include "whole.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int w_no_room(char* err, size_t cap) {
    (void)cf_fmt(err, cap, "no room for the document");
    return 2;
}

char* w_kept(cf_arena* ar, const char* p, size_t n) {
    char* s = (char*)cf_arena_alloc(ar, n + 1u);

    if (s != NULL) {
        if (n != 0u) {
            memcpy(s, p, n);
        }
        s[n] = '\0';
    }
    return s;
}

const char* w_quoted(cf_arena* ar, const char* p) {
    char*  s = (char*)cf_arena_alloc(ar, 2u * strlen(p) + 3u);
    size_t n = 0;

    if (s == NULL) {
        return NULL;
    }
    s[n++] = '"';
    for (; *p != '\0'; ++p) {
        if (*p == '"') {
            s[n++] = '"';
        }
        s[n++] = *p;
    }
    s[n++] = '"';
    s[n]   = '\0';
    return s;
}

static int w_said(const w_db* w, char* err, size_t cap) {
    if (w->late) {
        (void)cf_fmt(err, cap, "%s: ran past %zu ms, the limit", w->name,
                     (size_t)w->lim->timeout_ms);
    } else {
        (void)cf_fmt(err, cap, "%s: %s", w->name, sqlite3_errmsg(w->db));
    }
    return 2;
}

static int w_progress(void* ctx) {
    w_db* w = (w_db*)ctx;

    if (!w->late && q_expired(w->lim)) {
        w->late = 1;
    }
    return w->late;
}

/* ------------------------------------------------------------------ *
 * The tables of `db`
 * ------------------------------------------------------------------ */

static int w_prepare(w_db* w, sqlite3_stmt** st, const char* sql, const char* name,
                     char* err, size_t cap) {
    if (sqlite3_prepare_v2(w->db, sql, -1, st, NULL) != SQLITE_OK ||
        (name != NULL &&
         sqlite3_bind_text(*st, 1, name, -1, SQLITE_STATIC) != SQLITE_OK)) {
        return w_said(w, err, cap);
    }
    return 0;
}

/* The row's text, which is no NULL. */
static const char* w_text(sqlite3_stmt* st, int i, cf_arena* ar) {
    const char* p = (const char*)sqlite3_column_text(st, i);

    return (p != NULL) ? w_kept(ar, p, strlen(p)) : NULL;
}

static size_t w_column(const w_rel* r, const char* name) {
    size_t i;

    for (i = 0; i < r->ncols; ++i) {
        if (sqlite3_stricmp(r->col[i].name, name) == 0) {
            return i;
        }
    }
    return W_NONE;
}

/* The columns by a statement that reads them all, so that they are what `*` is. */
static int w_columns(w_db* w, w_rel* r, char* err, size_t cap) {
    char*         sql = sqlite3_mprintf("SELECT * FROM %s", r->sql);
    sqlite3_stmt* st  = NULL;
    int           rc;
    size_t        i;

    if (sql == NULL) {
        return w_no_room(err, cap);
    }
    rc = w_prepare(w, &st, sql, NULL, err, cap);
    sqlite3_free(sql);
    if (rc != 0) {
        return rc;
    }
    r->ncols = (size_t)sqlite3_column_count(st);
    r->col   = (w_col*)cf_arena_calloc(w->ar, (r->ncols + 1u) * sizeof *r->col);
    for (i = 0; i < r->ncols && rc == 0; ++i) {
        const char* name = (r->col != NULL) ? sqlite3_column_name(st, (int)i) : NULL;
        const char* type = sqlite3_column_decltype(st, (int)i);

        if (name != NULL) {
            r->col[i].name = w_kept(w->ar, name, strlen(name));
            r->col[i].sql  = w_quoted(w->ar, name);
            r->col[i].boolean =
                (type != NULL && (sqlite3_stricmp(type, "BOOLEAN") == 0 ||
                                  sqlite3_stricmp(type, "BOOL") == 0))
                    ? CF_TRUE
                    : CF_FALSE;
        }
        if (name == NULL || r->col[i].name == NULL || r->col[i].sql == NULL) {
            rc = w_no_room(err, cap);
        }
    }
    (void)sqlite3_finalize(st);
    return rc;
}

/* The primary key's columns in their order, else the row's number under a name that no
   column has taken. */
static int w_order(w_db* w, w_rel* r, char* err, size_t cap) {
    static const char* const number[] = {"rowid", "_rowid_", "oid"};
    sqlite3_stmt*            st       = NULL;
    size_t                   len      = 1u;
    size_t                   i, n = 0;
    char*                    order;
    int                      step = SQLITE_DONE;
    int rc = w_prepare(w, &st,
                       "SELECT name FROM pragma_table_info(?) WHERE pk > 0 ORDER BY pk",
                       r->name, err, cap);

    r->key   = W_NONE;
    r->order = "";
    for (i = 0; i < r->ncols; ++i) {
        len += strlen(r->col[i].sql) + 1u;
    }
    order = (char*)cf_arena_alloc(w->ar, len);
    if (rc == 0 && order == NULL) {
        rc = w_no_room(err, cap);
    }
    while (rc == 0 && (step = sqlite3_step(st)) == SQLITE_ROW) {
        const char*  name = (const char*)sqlite3_column_text(st, 0);
        const size_t col  = (name != NULL) ? w_column(r, name) : W_NONE;

        if (col == W_NONE) {
            rc = w_no_room(err, cap);
            break;
        }
        r->key = (n == 0u) ? col : W_NONE;
        if (n != 0u) {
            order[n++] = ',';
        }
        memcpy(order + n, r->col[col].sql, strlen(r->col[col].sql) + 1u);
        n += strlen(r->col[col].sql);
        r->order = order;
    }
    if (rc == 0 && step != SQLITE_DONE) {
        rc = w_said(w, err, cap);
    }
    (void)sqlite3_finalize(st);
    for (i = 0; i < sizeof number / sizeof number[0] && n == 0u; ++i) {
        if (w_column(r, number[i]) == W_NONE) {
            r->order = number[i];
            break;
        }
    }
    return rc;
}

static int w_links(w_db* w, w_rel* r, char* err, size_t cap) {
    static const char sql[] =
        "SELECT \"from\", \"table\", \"to\" FROM pragma_foreign_key_list(?1) AS f "
        "WHERE "
        "(SELECT count(*) FROM pragma_foreign_key_list(?1) AS g WHERE g.id = f.id) = 1 "
        "ORDER BY id";
    sqlite3_stmt* st   = NULL;
    int           step = SQLITE_DONE;
    int           rc   = w_prepare(w, &st, sql, r->name, err, cap);
    size_t        n    = 0;

    while (rc == 0 && sqlite3_step(st) == SQLITE_ROW) {
        ++n;
    }
    if (rc == 0) {
        (void)sqlite3_reset(st);
        r->link = (w_link*)cf_arena_calloc(w->ar, (n + 1u) * sizeof *r->link);
        rc      = (r->link != NULL) ? 0 : w_no_room(err, cap);
    }
    while (rc == 0 && r->nlinks < n && (step = sqlite3_step(st)) == SQLITE_ROW) {
        w_link*     l    = &r->link[r->nlinks++];
        const char* from = (const char*)sqlite3_column_text(st, 0);

        l->col   = (from != NULL) ? w_column(r, from) : W_NONE;
        l->table = w_text(st, 1, w->ar);
        l->to    = w_text(st, 2, w->ar);
        if (l->table == NULL ||
            (l->to == NULL && sqlite3_column_type(st, 2) != SQLITE_NULL)) {
            rc = w_no_room(err, cap);
        }
    }
    if (rc == 0 && step != SQLITE_DONE && step != SQLITE_ROW) {
        rc = w_said(w, err, cap);
    }
    (void)sqlite3_finalize(st);
    return rc;
}

static int w_left_out(w_db* w, char* err, size_t cap) {
    sqlite3_stmt* st = NULL;
    int           rc = w_prepare(w, &st,
                                 "SELECT total(type = 'view'), total(type = 'trigger') "
                                 "FROM sqlite_master",
                                 NULL, err, cap);

    if (rc == 0 && sqlite3_step(st) == SQLITE_ROW) {
        w->views    = (size_t)sqlite3_column_int64(st, 0);
        w->triggers = (size_t)sqlite3_column_int64(st, 1);
    } else if (rc == 0) {
        rc = w_said(w, err, cap);
    } else {
        /* said */
    }
    (void)sqlite3_finalize(st);
    return rc;
}

static int w_catalog(w_db* w, char* err, size_t cap) {
    sqlite3_stmt* st   = NULL;
    size_t        n    = 0;
    int           step = SQLITE_DONE;
    int rc = w_prepare(w, &st,
                       "SELECT name, rootpage FROM sqlite_master WHERE type = "
                       "'table' AND substr(name, 1, 7) <> 'sqlite_' ORDER BY rowid",
                       NULL, err, cap);

    while (rc == 0 && (step = sqlite3_step(st)) == SQLITE_ROW) {
        ++n;
    }
    if (rc == 0 && step != SQLITE_DONE) {
        rc = w_said(w, err, cap);
    }
    if (rc == 0) {
        (void)sqlite3_reset(st);
        w->rel = (w_rel*)cf_arena_calloc(w->ar, (n + 1u) * sizeof *w->rel);
        rc     = (w->rel != NULL) ? 0 : w_no_room(err, cap);
    }
    while (rc == 0 && w->n < n && sqlite3_step(st) == SQLITE_ROW) {
        w_rel* r = &w->rel[w->n++];

        r->name = w_text(st, 0, w->ar);
        r->sql  = (r->name != NULL) ? w_quoted(w->ar, r->name) : NULL;
        if (r->sql == NULL) {
            rc = w_no_room(err, cap);
        } else if (sqlite3_column_int64(st, 1) == 0) {
            (void)cf_fmt(
                err, cap,
                "%s: '%s' is a virtual table: name the tables that are meant as "
                "entries",
                w->name, r->name);
            rc = 2;
        } else {
            rc = w_columns(w, r, err, cap);
        }
        if (rc == 0) {
            rc = w_order(w, r, err, cap);
        }
        if (rc == 0) {
            rc = w_links(w, r, err, cap);
        }
    }
    (void)sqlite3_finalize(st);
    if (rc == 0 && w->n == 0u) {
        (void)cf_fmt(err, cap, "%s: there is no table in it", w->name);
        rc = 2;
    }
    return rc;
}

/* ------------------------------------------------------------------ *
 * A script
 * ------------------------------------------------------------------ */

/* What a statement asked for that a script may not. */
typedef struct w_guard {
    int     denied;
    cf_bool makes; /* it makes a table or an index, which reads its columns */
} w_guard;

static cf_bool w_is(const char* a, const char* b) {
    return (a != NULL && sqlite3_stricmp(a, b) == 0) ? CF_TRUE : CF_FALSE;
}

/* Tables are made and filled; nothing is read but the schema, and by an index its
   columns. The functions are what a script of `convert` and one of sqlite3's .dump
   write a line's end with. */
static cf_bool w_allowed(w_guard* g, int action, const char* a, const char* b) {
    /* The count of its tables that a script of `convert` keeps beside them. */
    const cf_bool count = w_is(a, "_configforge_made");

    switch (action) {
    case SQLITE_CREATE_TEMP_TABLE:
        g->makes = CF_TRUE;
        return count;
    case SQLITE_DROP_TEMP_TABLE:
        return count;
    case SQLITE_CREATE_TABLE:
    case SQLITE_CREATE_INDEX:
        g->makes = CF_TRUE;
        return CF_TRUE;
    case SQLITE_REINDEX:
    case SQLITE_TRANSACTION:
    case SQLITE_INSERT:
        return CF_TRUE;
    case SQLITE_SELECT: /* no CREATE TABLE ... AS SELECT, which reads another */
        return g->makes ? CF_FALSE : CF_TRUE;
    case SQLITE_READ:
        return g->makes || count || w_is(a, "sqlite_master") ||
               w_is(a, "sqlite_temp_master") || w_is(a, "sqlite_sequence");
    case SQLITE_UPDATE:
        return w_is(a, "sqlite_master") || w_is(a, "sqlite_temp_master");
    case SQLITE_DELETE:
        return count || w_is(a, "sqlite_temp_master") || w_is(a, "sqlite_sequence");
    case SQLITE_PRAGMA:
        return w_is(a, "foreign_keys");
    case SQLITE_FUNCTION:
        return w_is(b, "replace") || w_is(b, "char") || w_is(b, "unistr") ||
               w_is(b, "count");
    default:
        return CF_FALSE;
    }
}

static int w_authorize(void* ctx, int action, const char* a, const char* b,
                       const char* db, const char* trigger) {
    w_guard* g = (w_guard*)ctx;

    (void)db;
    (void)trigger;
    if (w_allowed(g, action, a, b)) {
        return SQLITE_OK;
    }
    g->denied = 1;
    return SQLITE_DENY;
}

/* The line of `at`, or of the first word after it. */
static size_t w_line(const char* text, const char* at) {
    size_t line = 1u;

    while (*at == ' ' || *at == '\t' || *at == '\r' || *at == '\n') {
        ++at;
    }
    for (; text < at; ++text) {
        line += (*text == '\n') ? 1u : 0u;
    }
    return line;
}

static int w_script(w_db* w, const char* text, char* err, size_t cap) {
    const char* at = text;
    w_guard     g;
    int         rc = 0;

    memset(&g, 0, sizeof g);
    (void)sqlite3_set_authorizer(w->db, w_authorize, &g);
    while (rc == 0 && *at != '\0') {
        sqlite3_stmt* st   = NULL;
        const char*   next = at;
        const char*   from = at;
        int           step;

        g.makes = CF_FALSE;
        step    = sqlite3_prepare_v2(w->db, at, -1, &st, &next);
        if (step != SQLITE_OK) {
#if SQLITE_VERSION_NUMBER >= 3038000
            const int off = sqlite3_error_offset(w->db);

            from += (off > 0) ? off : 0;
#endif
        } else {
            while (st != NULL && (step = sqlite3_step(st)) == SQLITE_ROW) {
                /* a SELECT's rows are nobody's */
            }
            step = (step == SQLITE_DONE) ? SQLITE_OK : step;
        }
        if (step != SQLITE_OK) {
            const size_t line = w_line(text, from);

            if (g.denied) {
                (void)cf_fmt(
                    err, cap,
                    "%s:%zu: not allowed: a script makes tables and indexes and "
                    "fills them (%s)",
                    w->name, line, sqlite3_errmsg(w->db));
            } else if (w->late) {
                (void)w_said(w, err, cap);
            } else {
                (void)cf_fmt(err, cap, "%s:%zu: %s", w->name, line,
                             sqlite3_errmsg(w->db));
            }
            rc = 2;
        }
        (void)sqlite3_finalize(st);
        at = next;
    }
    (void)sqlite3_set_authorizer(w->db, NULL, NULL);
    if (rc == 0 && sqlite3_get_autocommit(w->db) == 0) {
        (void)cf_fmt(err, cap, "%s: its transaction is never committed", w->name);
        rc = 2;
    }
    return rc;
}

/* The file's text, or NULL with the reason. */
static char* w_file(const w_db* w, char* err, size_t cap) {
    FILE*  f    = (FILE*)cf_platform_fopen(w->name, "rb");
    long   size = -1L;
    char*  text = NULL;
    size_t got  = 0;

    if (f != NULL && fseek(f, 0, SEEK_END) == 0) {
        size = ftell(f);
    }
    if (size >= 0 && (size_t)size > w->lim->doc_bytes) {
        (void)cf_fmt(err, cap, "%s: more than %zu bytes, the limit of a script",
                     w->name, w->lim->doc_bytes);
    } else if (size < 0 || fseek(f, 0, SEEK_SET) != 0) {
        (void)cf_fmt(err, cap, "cannot read '%s'", w->name);
    } else {
        text = (char*)malloc((size_t)size + 1u);
        got  = (text != NULL) ? fread(text, 1, (size_t)size, f) : 0u;
        if (text == NULL) {
            (void)w_no_room(err, cap);
        } else if (got != (size_t)size) {
            (void)cf_fmt(err, cap, "cannot read '%s'", w->name);
        } else if (memchr(text, '\0', got) != NULL) {
            (void)cf_fmt(err, cap, "%s: the script holds a NUL byte", w->name);
        } else {
            text[got] = '\0';
            got       = W_NONE;
        }
    }
    if (f != NULL) {
        (void)fclose(f);
    }
    if (got != W_NONE) {
        free(text);
        text = NULL;
    }
    return text;
}

/* ------------------------------------------------------------------ *
 * The source
 * ------------------------------------------------------------------ */

w_kind w_source(const char* arg, const char** rest) {
    if (strncmp(arg, "sql:", 4) == 0) {
        *rest = arg + 4;
        return W_SCRIPT;
    }
    if (strncmp(arg, "sqlite:", 7) == 0) {
        /* A path has the '/' that an entry's table comes after: it is a database when
           there is such a file. */
        FILE* f = (FILE*)cf_platform_fopen(arg + 7, "rb");

        *rest = arg + 7;
        if (f != NULL) {
            (void)fclose(f);
        }
        return (f != NULL || strchr(arg + 7, '/') == NULL) ? W_SQLITE : W_ENTRIES;
    }
    if (strncmp(arg, "postgres:", 9) == 0) {
        const char* slash = strchr(arg + 9, '/');

        *rest = arg + 9;
        return (slash != NULL && slash[1] != '\0' && strchr(slash, '.') == NULL &&
                strchr(slash, ',') == NULL)
                   ? W_SCHEMA
                   : W_ENTRIES;
    }
    return W_ENTRIES;
}

/* The entries as they are staged for a statement, without the links that a document or
   a table alone does not have. */
static int w_entries(w_db* w, const q_entries* list, q_budget* b, char* err,
                     size_t cap) {
    size_t i, j;
    int    rc = 0;

    w->rel = (w_rel*)cf_arena_calloc(w->ar, (list->count + 1u) * sizeof *w->rel);
    if (w->rel == NULL) {
        return w_no_room(err, cap);
    }
    for (i = 0; i < list->count && rc == 0; ++i) {
        const q_entry* e   = &list->e[i];
        w_rel*         r   = &w->rel[w->n++];
        const char* schema = w_quoted(w->ar, (e->schema != NULL) ? e->schema : "main");
        const char* name   = w_quoted(w->ar, e->name);
        q_staged    s;
        q_scan      all;
        char*       sql;

        for (j = 0; j < i; ++j) {
            if (strcmp(w->rel[j].name, e->name) == 0) {
                (void)cf_fmt(err, cap, "two sources are named '%s'", e->name);
                return 2;
            }
        }
        memset(&s, 0, sizeof s);
        memset(&all, 0, sizeof all);
        r->name  = w_kept(w->ar, e->name, strlen(e->name));
        r->key   = W_NONE;
        r->order = "rowid";
        sql = (schema != NULL && name != NULL)
                  ? (char*)cf_arena_alloc(w->ar, strlen(schema) + strlen(name) + 2u)
                  : NULL;
        if (sql == NULL || r->name == NULL) {
            return w_no_room(err, cap);
        }
        (void)cf_fmt(sql, strlen(schema) + strlen(name) + 2u, "%s.%s", schema, name);
        r->sql = sql;
        rc     = q_relate(w->db, e, b, &s, err, cap);
        if (rc == 0) {
            rc = q_fill(w->db, &s, &all, b, err, cap);
        }
        if (rc == 0) {
            rc = w_columns(w, r, err, cap);
        }
        for (j = 0; rc == 0 && j < r->ncols && j < s.d.count; ++j) {
            if (s.d.column[j].push == Q_PUSH_BOOL) {
                r->col[j].boolean = CF_TRUE;
            }
        }
        if (rc == 0 && w_column(r, "rowid") != W_NONE) {
            r->order = (w_column(r, "_rowid_") == W_NONE) ? "_rowid_" : "";
        }
        q_staged_free(&s);
    }
    return rc;
}

/* The database at `path`, or an empty one in memory, held to the limits. */
static int w_database(w_db* w, const char* path, char* err, size_t cap) {
#if SQLITE_VERSION_NUMBER >= 3031000
    (void)sqlite3_hard_heap_limit64((sqlite3_int64)w->lim->heap);
#else
    (void)sqlite3_soft_heap_limit64((sqlite3_int64)w->lim->heap);
#endif
    if (sqlite3_open_v2((path != NULL) ? path : ":memory:", &w->db,
                        (path != NULL) ? SQLITE_OPEN_READONLY
                                       : SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                        NULL) != SQLITE_OK) {
        (void)cf_fmt(err, cap, "cannot open the database '%s': %s", w->name,
                     (w->db != NULL) ? sqlite3_errmsg(w->db) : "no room");
        return 2;
    }
    sqlite3_progress_handler(w->db, 1000, w_progress, w);
#if defined(SQLITE_DBCONFIG_DEFENSIVE)
    (void)sqlite3_db_config(w->db, SQLITE_DBCONFIG_DEFENSIVE, 1, (int*)NULL);
#endif
#if defined(SQLITE_DBCONFIG_TRUSTED_SCHEMA)
    (void)sqlite3_db_config(w->db, SQLITE_DBCONFIG_TRUSTED_SCHEMA, 0, (int*)NULL);
#endif
#if defined(SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION)
    (void)sqlite3_db_config(w->db, SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION, 0,
                            (int*)NULL);
#endif
    return 0;
}

int w_run(w_db* w, const char* text, char* err, size_t cap) {
    int rc = w_database(w, NULL, err, cap);

    if (rc == 0) {
        rc = w_script(w, text, err, cap);
    }
    return (rc == 0) ? w_catalog(w, err, cap) : rc;
}

int w_open(w_db* w, w_kind kind, const char* rest, const q_entries* list, char* err,
           size_t cap) {
    q_budget b;
    char*    text;
    int      rc;

    memset(&b, 0, sizeof b);
    b.lim   = w->lim;
    w->name = (kind == W_ENTRIES) ? "the sources" : rest;
    if (kind == W_SCRIPT) {
        text = w_file(w, err, cap);
        rc   = (text != NULL) ? w_run(w, text, err, cap) : 2;
        free(text);
        return rc;
    }
    rc = w_database(w, (kind == W_SQLITE) ? rest : NULL, err, cap);
    if (rc != 0) {
        return rc;
    }
    if (kind == W_ENTRIES) {
        return w_entries(w, list, &b, err, cap);
    }
    if (kind == W_SCHEMA) {
        w->exact = CF_TRUE;
#if defined(CF_WITH_PQ) && CF_WITH_PQ
        return q_pg_whole(w, rest, &b, err, cap);
#else
        (void)cf_fmt(err, cap,
                     "postgres:%s: this configforge-query was built without CF_WITH_PQ",
                     rest);
        return 2;
#endif
    }
    /* One read transaction: the tables agree with each other to the end. */
    if (sqlite3_exec(w->db, "BEGIN", NULL, NULL, NULL) != SQLITE_OK) {
        return w_said(w, err, cap);
    }
    rc = w_catalog(w, err, cap);
    return (rc == 0) ? w_left_out(w, err, cap) : rc;
}

void w_close(w_db* w) {
    (void)sqlite3_close(w->db);
    w->db = NULL;
}
