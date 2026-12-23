/*
 * source.c - the --source entries, and each source staged into the
 * coordinator as a table (Y-43, D-246): a document's node view or its
 * records, or a SQLite table copied from a database opened read-only.
 */

#include "source.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ *
 * Entries
 * ------------------------------------------------------------------ */

static cf_bool ident(const char* p, size_t n) {
    size_t i;

    if (n == 0 || !((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z') ||
                    p[0] == '_')) {
        return CF_FALSE;
    }
    for (i = 1; i < n; ++i) {
        char c = p[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_')) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

static char* dup_n(const char* p, size_t n) {
    char* s = (char*)malloc(n + 1u);
    if (s != NULL) {
        memcpy(s, p, n);
        s[n] = '\0';
    }
    return s;
}

/* A file's stem: its name without directories or its last extension. */
static char* stem_of(const char* path) {
    const char* base = path;
    const char* p;
    const char* dot;

    for (p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    dot = strrchr(base, '.');
    return dup_n(base,
                 (dot != NULL && dot != base) ? (size_t)(dot - base) : strlen(base));
}

int q_entry_parse(const char* p, size_t n, q_entry* e, char* err, size_t cap) {
    const char* eq  = NULL;
    const char* loc = p;
    size_t      i, loc_n = n;
    const char* hash;

    memset(e, 0, sizeof *e);
    for (i = 0; i < n; ++i) {
        if (p[i] == '=') {
            eq = p + i;
            break;
        }
    }
    /* An alias is a name, or a schema and a name; anything else before an
       '=' belongs to the locator. */
    if (eq != NULL) {
        const char* dot = (const char*)memchr(p, '.', (size_t)(eq - p));
        if (dot != NULL && ident(p, (size_t)(dot - p)) &&
            ident(dot + 1, (size_t)(eq - dot - 1))) {
            e->schema = dup_n(p, (size_t)(dot - p));
            e->name   = dup_n(dot + 1, (size_t)(eq - dot - 1));
        } else if (dot == NULL && ident(p, (size_t)(eq - p))) {
            e->name = dup_n(p, (size_t)(eq - p));
        } else {
            eq = NULL;
        }
        if (eq != NULL) {
            e->aliased = 1;
            loc        = eq + 1;
            loc_n      = n - (size_t)(loc - p);
        }
    }
    if (loc_n == 0) {
        (void)cf_fmt(err, cap, "a --source entry has no locator");
        return 2;
    }
    if (loc_n > 7 && memcmp(loc, "sqlite:", 7) == 0) {
        const char* body  = loc + 7;
        size_t      bn    = loc_n - 7;
        const char* slash = NULL;
        for (i = 0; i < bn; ++i) {
            if (body[i] == '/') {
                slash = body + i;
            }
        }
        if (slash == NULL || slash == body || (size_t)(slash - body) + 1u >= bn) {
            (void)cf_fmt(err, cap, "'%S' is not sqlite:<path>/<table>", loc, loc_n);
            return 2;
        }
        e->is_sqlite = 1;
        e->locator   = dup_n(body, (size_t)(slash - body));
        e->table     = dup_n(slash + 1, bn - (size_t)(slash - body) - 1u);
        if (e->name == NULL) {
            e->name = dup_n(e->table, strlen(e->table));
        }
        return 0;
    }
    hash = (const char*)memchr(loc, '#', loc_n);
    if (hash != NULL) {
        e->selector = dup_n(hash + 1, loc_n - (size_t)(hash - loc) - 1u);
        loc_n       = (size_t)(hash - loc);
    }
    e->locator = dup_n(loc, loc_n);
    if (e->name == NULL && e->locator != NULL) {
        e->name = stem_of(e->locator);
    }
    return 0;
}

void q_entry_free(q_entry* e) {
    free(e->schema);
    free(e->name);
    free(e->locator);
    free(e->selector);
    free(e->table);
}

int q_entries_add(q_entries* list, const char* arg, char* err, size_t cap) {
    size_t i = 0, len = strlen(arg);
    char*  buf = (char*)malloc(len + 1u);

    if (buf == NULL) {
        (void)cf_fmt(err, cap, "no room for the sources");
        return 2;
    }
    while (i <= len) {
        size_t  n = 0;
        q_entry e;
        int     rc;

        /* One entry: up to an unescaped comma; "\," is a comma, no other
           backslash is an escape. */
        while (i < len && arg[i] != ',') {
            if (arg[i] == '\\' && i + 1 < len && arg[i + 1] == ',') {
                buf[n++] = ',';
                i += 2;
            } else {
                buf[n++] = arg[i++];
            }
        }
        ++i;
        if (n == 0) {
            free(buf);
            (void)cf_fmt(err, cap, "an empty --source entry in '%s'", arg);
            return 2;
        }
        rc = q_entry_parse(buf, n, &e, err, cap);
        if (rc == 0 &&
            (e.name == NULL || e.locator == NULL || (e.is_sqlite && e.table == NULL))) {
            (void)cf_fmt(err, cap, "no room for the sources");
            rc = 2;
        }
        if (rc == 0 && list->count == Q_MAX_SOURCES) {
            (void)cf_fmt(err, cap, "more than %d sources", Q_MAX_SOURCES);
            rc = 2;
        }
        if (rc != 0) {
            q_entry_free(&e);
            free(buf);
            return rc;
        }
        list->e[list->count++] = e;
    }
    free(buf);
    return 0;
}

void q_entries_free(q_entries* list) {
    size_t i;

    for (i = 0; i < list->count; ++i) {
        q_entry_free(&list->e[i]);
    }
    list->count = 0;
}

static const char* schema_of(const q_entry* e) {
    return (e->schema != NULL) ? e->schema : "main";
}

/* SQLite compares the names of schemas and tables without case. */
int q_entries_check(const q_entries* list, char* err, size_t cap) {
    size_t i, j;

    for (i = 0; i < list->count; ++i) {
        for (j = 0; j < i; ++j) {
            if (sqlite3_stricmp(schema_of(&list->e[i]), schema_of(&list->e[j])) == 0 &&
                sqlite3_stricmp(list->e[i].name, list->e[j].name) == 0) {
                (void)cf_fmt(err, cap, "two sources are named %s.%s: '%s' and '%s'",
                             schema_of(&list->e[i]), list->e[i].name,
                             list->e[j].locator, list->e[i].locator);
                return 2;
            }
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ *
 * Staging
 * ------------------------------------------------------------------ */

/* An identifier quoted for SQL into `out`. */
static void quote_ident(cf_sink* out, const char* s) {
    cf_sink_putc(out, '"');
    for (; *s != '\0'; ++s) {
        if (*s == '"') {
            cf_sink_putc(out, '"');
        }
        cf_sink_putc(out, *s);
    }
    cf_sink_putc(out, '"');
}

/* SQL into a malloc'd string, from a writer of a sink. */
typedef void (*sql_writer)(cf_sink* out, const void* ctx);

static char* sql_of(sql_writer w, const void* ctx) {
    cf_sink s;
    char*   p;

    cf_sink_init(&s, NULL, 0);
    w(&s, ctx);
    p = (char*)malloc(s.len + 1u);
    if (p == NULL) {
        return NULL;
    }
    cf_sink_init(&s, p, s.len + 1u);
    w(&s, ctx);
    cf_sink_terminate(&s);
    return p;
}

static int exec(sqlite3* db, const char* sql, char* err, size_t cap) {
    char* msg = NULL;

    if (sql == NULL) {
        (void)cf_fmt(err, cap, "no room for a statement");
        return 2;
    }
    if (sqlite3_exec(db, sql, NULL, NULL, &msg) != SQLITE_OK) {
        (void)cf_fmt(err, cap, "%s", (msg != NULL) ? msg : sqlite3_errmsg(db));
        sqlite3_free(msg);
        return 2;
    }
    return 0;
}

/* The schema an entry names, attached once as an in-memory database. */
static void attach_sql(cf_sink* out, const void* ctx) {
    cf_sink_puts(out, "ATTACH DATABASE ':memory:' AS ");
    quote_ident(out, (const char*)ctx);
}

int q_schema(sqlite3* db, const q_entry* e, char* err, size_t cap) {
    char* sql;
    int   rc;
    int   i;

    if (e->schema == NULL || sqlite3_stricmp(e->schema, "main") == 0 ||
        sqlite3_stricmp(e->schema, "temp") == 0) {
        return 0;
    }
    for (i = 0; sqlite3_db_name(db, i) != NULL; ++i) {
        if (sqlite3_stricmp(sqlite3_db_name(db, i), e->schema) == 0) {
            return 0;
        }
    }
    sql = sql_of(attach_sql, e->schema);
    rc  = exec(db, sql, err, cap);
    free(sql);
    return rc;
}

/* The table's name as SQL: "schema"."name". */
static void table_name(cf_sink* out, const q_entry* e) {
    quote_ident(out, schema_of(e));
    cf_sink_putc(out, '.');
    quote_ident(out, e->name);
}

/* A staged value's bytes, charged to the staging budget. */
static int charge(q_budget* b, size_t n, const q_entry* e, char* err, size_t cap) {
    if (n > Q_STAGING_BYTES - b->staged) {
        (void)cf_fmt(err, cap, "%s: staging over %zu bytes, the limit of the run",
                     e->locator, Q_STAGING_BYTES);
        return 2;
    }
    b->staged += n;
    return 0;
}

static int bind_node_value(sqlite3_stmt* st, int col, const q_node* r) {
    switch (r->type) {
    case Q_INT:
        return sqlite3_bind_int64(st, col, (sqlite3_int64)r->value.u.i);
    case Q_BOOL:
        return sqlite3_bind_int(st, col, r->value.u.b ? 1 : 0);
#if CF_WITH_REAL
    case Q_REAL:
        return sqlite3_bind_double(st, col, r->value.u.r);
#endif
    case Q_STRING:
        return sqlite3_bind_text(st, col, r->value.u.t.p, (int)r->value.u.t.n,
                                 SQLITE_TRANSIENT);
#if !CF_WITH_REAL
    case Q_REAL:
#endif
    case Q_TABLE:
    case Q_ARRAY:
    case Q_NULL:
    case Q_BINARY:
        return sqlite3_bind_null(st, col);
    }
    return sqlite3_bind_null(st, col);
}

static size_t node_bytes(const q_node* r) {
    return (r->type == Q_STRING) ? r->value.u.t.n : 8u;
}

static const char* sql_type(q_type t) {
    switch (t) {
    case Q_INT:
    case Q_BOOL:
        return "INTEGER";
    case Q_REAL:
        return "REAL";
    case Q_STRING:
        return "TEXT";
    case Q_BINARY:
        return "BLOB";
    case Q_TABLE:
    case Q_ARRAY:
    case Q_NULL:
        return "";
    }
    return "";
}

/* The node view as a table: (path, type, value, present). */
static void nodes_create(cf_sink* out, const void* ctx) {
    cf_sink_puts(out, "CREATE TABLE ");
    table_name(out, (const q_entry*)ctx);
    cf_sink_puts(out, "(path TEXT, type TEXT, value, present INTEGER)");
}

static void nodes_insert(cf_sink* out, const void* ctx) {
    cf_sink_puts(out, "INSERT INTO ");
    table_name(out, (const q_entry*)ctx);
    cf_sink_puts(out, " VALUES (?, ?, ?, 1)");
}

static int stage_nodes(sqlite3* db, const q_entry* e, const q_view* v, q_budget* b,
                       char* err, size_t cap) {
    char*         sql = sql_of(nodes_create, e);
    sqlite3_stmt* st  = NULL;
    size_t        i;
    int           rc = exec(db, sql, err, cap);

    free(sql);
    if (rc != 0) {
        return rc;
    }
    sql = sql_of(nodes_insert, e);
    if (sql == NULL || sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) {
        (void)cf_fmt(err, cap, "%s", (sql == NULL) ? "no room" : sqlite3_errmsg(db));
        free(sql);
        return 2;
    }
    free(sql);
    for (i = 0; i < v->count && rc == 0; ++i) {
        const q_node* r = &v->rows[i];
        rc              = charge(b, strlen(r->path) + node_bytes(r), e, err, cap);
        if (rc == 0 &&
            (sqlite3_bind_text(st, 1, r->path, -1, SQLITE_TRANSIENT) != SQLITE_OK ||
             sqlite3_bind_text(st, 2, q_type_name(r->type), -1, SQLITE_STATIC) !=
                 SQLITE_OK ||
             bind_node_value(st, 3, r) != SQLITE_OK ||
             sqlite3_step(st) != SQLITE_DONE || sqlite3_reset(st) != SQLITE_OK)) {
            (void)cf_fmt(err, cap, "%s: %s", e->locator, sqlite3_errmsg(db));
            rc = 2;
        }
    }
    (void)sqlite3_finalize(st);
    return rc;
}

/* The records under a selector: the members' scalar keys, in order of
   first appearance across every member, each typed by its first non-null
   value. */
typedef struct rec_cols {
    const q_entry* e;
    const char**   name;
    q_type*        type;
    size_t         count;
} rec_cols;

static void recs_create(cf_sink* out, const void* ctx) {
    const rec_cols* c = (const rec_cols*)ctx;
    size_t          i;

    cf_sink_puts(out, "CREATE TABLE ");
    table_name(out, c->e);
    cf_sink_putc(out, '(');
    for (i = 0; i < c->count; ++i) {
        cf_sink_puts(out, (i == 0) ? "" : ", ");
        quote_ident(out, c->name[i]);
        if (sql_type(c->type[i])[0] != '\0') {
            cf_sink_putc(out, ' ');
            cf_sink_puts(out, sql_type(c->type[i]));
        }
    }
    cf_sink_putc(out, ')');
}

static void recs_insert(cf_sink* out, const void* ctx) {
    const rec_cols* c = (const rec_cols*)ctx;
    size_t          i;

    cf_sink_puts(out, "INSERT INTO ");
    table_name(out, c->e);
    cf_sink_puts(out, " VALUES (");
    for (i = 0; i < c->count; ++i) {
        cf_sink_puts(out, (i == 0) ? "?" : ", ?");
    }
    cf_sink_putc(out, ')');
}

static long col_of(const rec_cols* c, const char* key) {
    size_t i;

    for (i = 0; i < c->count; ++i) {
        if (strcmp(c->name[i], key) == 0) {
            return (long)i;
        }
    }
    return -1;
}

static int stage_records(sqlite3* db, const q_entry* e, const q_view* v, q_budget* b,
                         char* err, size_t cap) {
    long          sel = q_view_find(v, e->selector);
    rec_cols      c;
    size_t        i, j;
    int           rc = 0;
    char*         sql;
    sqlite3_stmt* st = NULL;

    if (sel < 0 || (v->rows[sel].type != Q_TABLE && v->rows[sel].type != Q_ARRAY)) {
        (void)cf_fmt(err, cap, "%s: '#%s' names no table or array", e->locator,
                     e->selector);
        return 2;
    }
    memset(&c, 0, sizeof c);
    c.e    = e;
    c.name = (const char**)calloc(v->count + 1u, sizeof *c.name);
    c.type = (q_type*)calloc(v->count + 1u, sizeof *c.type);
    if (c.name == NULL || c.type == NULL) {
        free((void*)c.name);
        free(c.type);
        (void)cf_fmt(err, cap, "no room for the records");
        return 2;
    }
    /* Every member is a table; its scalar keys are columns. */
    for (i = 0; i < v->count && rc == 0; ++i) {
        const q_node* m = &v->rows[i];
        if (m->parent != sel) {
            continue;
        }
        if (m->type != Q_TABLE) {
            (void)cf_fmt(err, cap, "%s: '%s' is a member of '#%s' and not a table",
                         e->locator, m->path, e->selector);
            rc = 2;
            break;
        }
        for (j = i + 1u; j < v->count; ++j) {
            const q_node* k = &v->rows[j];
            long          at;
            if (k->parent < (long)i) {
                break; /* past the member's subtree */
            }
            if (k->parent != (long)i || k->key == NULL) {
                continue;
            }
            if (memchr(k->key, '\0', k->keylen) != NULL) {
                (void)cf_fmt(err, cap, "%s: '%s' cannot be a column: NUL in key",
                             e->locator, k->path);
                rc = 2;
                break;
            }
            if (k->type == Q_TABLE || k->type == Q_ARRAY) {
                continue;
            }
            at = col_of(&c, k->key);
            if (at < 0) {
                c.name[c.count] = k->key;
                c.type[c.count] = k->type;
                ++c.count;
            } else if (k->type != Q_NULL) {
                if (c.type[at] == Q_NULL) {
                    c.type[at] = k->type;
                } else if (c.type[at] != k->type) {
                    (void)cf_fmt(err, cap, "%s: '%s' is %s where '%s' is %s",
                                 e->locator, k->path, q_type_name(k->type), k->key,
                                 q_type_name(c.type[at]));
                    rc = 2;
                    break;
                }
            }
        }
    }
    if (rc == 0 && c.count == 0) {
        (void)cf_fmt(err, cap, "%s: '#%s' has no member with a value", e->locator,
                     e->selector);
        rc = 2;
    }
    if (rc == 0) {
        sql = sql_of(recs_create, &c);
        rc  = exec(db, sql, err, cap);
        free(sql);
    }
    if (rc == 0) {
        sql = sql_of(recs_insert, &c);
        if (sql == NULL || sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) {
            (void)cf_fmt(err, cap, "%s",
                         (sql == NULL) ? "no room" : sqlite3_errmsg(db));
            rc = 2;
        }
        free(sql);
    }
    /* One row a member; a key a member lacks is NULL. */
    for (i = 0; i < v->count && rc == 0; ++i) {
        if (v->rows[i].parent != sel) {
            continue;
        }
        for (j = 0; j < c.count; ++j) {
            (void)sqlite3_bind_null(st, (int)j + 1);
        }
        for (j = i + 1u; j < v->count && rc == 0; ++j) {
            const q_node* k = &v->rows[j];
            long          at;
            if (k->parent < (long)i) {
                break; /* past the member's subtree */
            }
            if (k->parent != (long)i || k->key == NULL) {
                continue;
            }
            at = col_of(&c, k->key);
            if (at >= 0) {
                if (k->type == Q_TABLE || k->type == Q_ARRAY) {
                    (void)cf_fmt(err, cap, "%s: '%s' is %s where a scalar is required",
                                 e->locator, k->path, q_type_name(k->type));
                    rc = 2;
                    break;
                }
                rc = charge(b, node_bytes(k), e, err, cap);
                if (rc == 0 && bind_node_value(st, (int)at + 1, k) != SQLITE_OK) {
                    (void)cf_fmt(err, cap, "%s: %s", e->locator, sqlite3_errmsg(db));
                    rc = 2;
                }
            }
        }
        if (rc == 0 &&
            (sqlite3_step(st) != SQLITE_DONE || sqlite3_reset(st) != SQLITE_OK)) {
            (void)cf_fmt(err, cap, "%s: %s", e->locator, sqlite3_errmsg(db));
            rc = 2;
        }
    }
    (void)sqlite3_finalize(st);
    free((void*)c.name);
    free(c.type);
    return rc;
}

/* ------------------------------------------------------------------ *
 * A SQLite table, copied from its database opened read-only
 * ------------------------------------------------------------------ */

typedef struct copy_ctx {
    const q_entry* e;
    sqlite3_stmt*  from;
    int            cols;
    int            strict;
} copy_ctx;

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

static void copy_create(cf_sink* out, const void* ctx) {
    const copy_ctx* c = (const copy_ctx*)ctx;
    int             i;

    cf_sink_puts(out, "CREATE TABLE ");
    table_name(out, c->e);
    cf_sink_putc(out, '(');
    for (i = 0; i < c->cols; ++i) {
        const char* decl = sqlite3_column_decltype(c->from, i);
        cf_sink_puts(out, (i == 0) ? "" : ", ");
        quote_ident(out, sqlite3_column_name(c->from, i));
        /* In a STRICT table ANY preserves the inserted storage class.
           The equivalent staging column in a non-STRICT table has no type. */
        if (decl != NULL && plain_type(decl) &&
            !(c->strict && sqlite3_stricmp(decl, "ANY") == 0)) {
            cf_sink_putc(out, ' ');
            cf_sink_puts(out, decl);
        }
    }
    cf_sink_putc(out, ')');
}

static void copy_insert(cf_sink* out, const void* ctx) {
    const copy_ctx* c = (const copy_ctx*)ctx;
    int             i;

    cf_sink_puts(out, "INSERT INTO ");
    table_name(out, c->e);
    cf_sink_puts(out, " VALUES (");
    for (i = 0; i < c->cols; ++i) {
        cf_sink_puts(out, (i == 0) ? "?" : ", ?");
    }
    cf_sink_putc(out, ')');
}

static void copy_select(cf_sink* out, const void* ctx) {
    cf_sink_puts(out, "SELECT * FROM ");
    quote_ident(out, ((const q_entry*)ctx)->table);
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

static int stage_sqlite(sqlite3* db, const q_entry* e, q_budget* b, char* err,
                        size_t cap) {
    sqlite3*      src = NULL;
    sqlite3_stmt* to  = NULL;
    copy_ctx      c;
    char*         sql;
    long          rows  = 0;
    size_t        input = 0; /* the bytes of the values copied */
    int           rc = 0, step = SQLITE_DONE;

    memset(&c, 0, sizeof c);
    c.e = e;
    if (sqlite3_open_v2(e->locator, &src, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        (void)cf_fmt(err, cap, "cannot open the database '%s': %s", e->locator,
                     (src != NULL) ? sqlite3_errmsg(src) : "no room");
        (void)sqlite3_close(src);
        return 2;
    }
    sqlite3_progress_handler(src, 1000, source_progress, b);
    sql = sql_of(copy_select, e);
    if (sql == NULL || sqlite3_prepare_v2(src, sql, -1, &c.from, NULL) != SQLITE_OK) {
        (void)cf_fmt(err, cap, "%s: %s", e->locator,
                     (sql == NULL) ? "no room" : sqlite3_errmsg(src));
        free(sql);
        (void)sqlite3_close(src);
        return 2;
    }
    free(sql);
    c.cols = sqlite3_column_count(c.from);
    {
        int i;
        for (i = 0; i < c.cols; ++i) {
            const char* decl = sqlite3_column_decltype(c.from, i);
            if (decl != NULL && sqlite3_stricmp(decl, "ANY") == 0) {
                if (copy_strict(src, e->table, &c.strict) != SQLITE_OK) {
                    (void)cf_fmt(err, cap, "%s: cannot read table metadata: %s",
                                 e->locator, sqlite3_errmsg(src));
                    (void)sqlite3_finalize(c.from);
                    (void)sqlite3_close(src);
                    return 2;
                }
                break;
            }
        }
    }
    sql = sql_of(copy_create, &c);
    rc  = exec(db, sql, err, cap);
    free(sql);
    if (rc == 0) {
        sql = sql_of(copy_insert, &c);
        if (sql == NULL || sqlite3_prepare_v2(db, sql, -1, &to, NULL) != SQLITE_OK) {
            (void)cf_fmt(err, cap, "%s",
                         (sql == NULL) ? "no room" : sqlite3_errmsg(db));
            rc = 2;
        }
        free(sql);
    }
    while (rc == 0 && (step = sqlite3_step(c.from)) == SQLITE_ROW) {
        int i;
        if (++rows > Q_MAX_ROWS) {
            (void)cf_fmt(err, cap, "%s/%s: more than %d rows, the limit of a source",
                         e->locator, e->table, (int)Q_MAX_ROWS);
            rc = 2;
            break;
        }
        for (i = 0; i < c.cols && rc == 0; ++i) {
            sqlite3_value* val = sqlite3_column_value(c.from, i);
            size_t         n   = (size_t)sqlite3_value_bytes(val);
            if (n > b->lim->table_bytes - input) {
                (void)cf_fmt(err, cap,
                             "%s/%s: more than %zu bytes, the limit of a source",
                             e->locator, e->table, b->lim->table_bytes);
                rc = 2;
                break;
            }
            input += n;
            rc = charge(b, n + 8u, e, err, cap);
            if (rc == 0 && sqlite3_bind_value(to, i + 1, val) != SQLITE_OK) {
                (void)cf_fmt(err, cap, "%s: %s", e->locator, sqlite3_errmsg(db));
                rc = 2;
            }
        }
        if (rc == 0 &&
            (sqlite3_step(to) != SQLITE_DONE || sqlite3_reset(to) != SQLITE_OK)) {
            (void)cf_fmt(err, cap, "%s: %s", e->locator, sqlite3_errmsg(db));
            rc = 2;
        }
    }
    if (rc == 0 && step != SQLITE_DONE) {
        if (b->late) {
            (void)cf_fmt(err, cap, "staging ran past %zu ms, the limit",
                         (size_t)b->lim->timeout_ms);
        } else {
            (void)cf_fmt(err, cap, "%s: %s", e->locator, sqlite3_errmsg(src));
        }
        rc = 2;
    }
    (void)sqlite3_finalize(to);
    (void)sqlite3_finalize(c.from);
    (void)sqlite3_close(src);
    return rc;
}

int q_stage(sqlite3* db, const q_entry* e, q_budget* b, char* err, size_t cap) {
    q_view v;
    int    rc = q_schema(db, e, err, cap);

    if (rc != 0) {
        return rc;
    }
    if (e->is_sqlite) {
        return stage_sqlite(db, e, b, err, cap);
    }
    rc = q_view_read(&v, e->locator, NULL, Q_STAGING_BYTES - b->staged, b->lim, err,
                     cap);
    if (rc == 0) {
        rc = (e->selector != NULL) ? stage_records(db, e, &v, b, err, cap)
                                   : stage_nodes(db, e, &v, b, err, cap);
    }
    q_view_free(&v);
    return rc;
}
