/*
 * source.c - the --source entries, and each source staged into the
 * coordinator as a table (Y-43, D-246), its rows given by its provider
 * (provider.h).
 */

#include "provider.h"

#include <configforge/cf_platform.h>
#include <configforge/cf_platform_file.h>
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

/* postgres:<profile>/<schema>.<table>. The profile names a file, so it is
   letters, digits, '_' and '-' only. */
static int postgres_parse(const char* loc, size_t n, q_entry* e, char* err,
                          size_t cap) {
    const char* body  = loc + 9;
    const char* end   = loc + n;
    const char* slash = (const char*)memchr(body, '/', (size_t)(end - body));
    const char* dot =
        (slash != NULL) ? (const char*)memchr(slash, '.', (size_t)(end - slash)) : NULL;
    const char* p = body;

    while (p != slash && dot != NULL &&
           ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
            (*p >= '0' && *p <= '9') || *p == '_' || *p == '-')) {
        ++p;
    }
    if (dot == NULL || p != slash || slash == body || dot == slash + 1 ||
        dot + 1 == end) {
        (void)cf_fmt(err, cap, "'%S' is not postgres:<profile>/<schema>.<table>", loc,
                     n);
        return 2;
    }
    e->kind    = Q_E_POSTGRES;
    e->locator = dup_n(loc, n);
    e->profile = dup_n(body, (size_t)(slash - body));
    e->space   = dup_n(slash + 1, (size_t)(dot - slash) - 1u);
    e->table   = dup_n(dot + 1, (size_t)(end - dot) - 1u);
    if (e->name == NULL && e->table != NULL && e->space != NULL) {
        e->name   = dup_n(e->table, strlen(e->table));
        e->schema = dup_n(e->space, strlen(e->space));
    }
    return 0;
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
        e->kind    = Q_E_SQLITE;
        e->locator = dup_n(body, (size_t)(slash - body));
        e->table   = dup_n(slash + 1, bn - (size_t)(slash - body) - 1u);
        if (e->name == NULL) {
            e->name = dup_n(e->table, strlen(e->table));
        }
        return 0;
    }
    if (loc_n > 9 && memcmp(loc, "postgres:", 9) == 0) {
        return postgres_parse(loc, loc_n, e, err, cap);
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

/* Whether `s` is of the pattern `p`: '*' is any run of characters, '?' one of UTF-8. */
static cf_bool matches(const char* p, const char* s) {
    const char* star = NULL; /* the last '*', and where the text it took ends */
    const char* from = NULL;

    while (*s != '\0') {
        if (*p == '*') {
            star = p++;
            from = s;
        } else if (*p == '?' || (*p == *s && *p != '\0')) {
            const cf_bool one = (*p == '?') ? CF_TRUE : CF_FALSE;

            ++p;
            ++s;
            while (one && ((unsigned char)*s & 0xC0u) == 0x80u) {
                ++s;
            }
        } else if (star != NULL) {
            p = star + 1;
            s = ++from;
        } else {
            return CF_FALSE;
        }
    }
    while (*p == '*') {
        ++p;
    }
    return (*p == '\0') ? CF_TRUE : CF_FALSE;
}

static int by_name(const void* a, const void* b) {
    return strcmp(*(const char* const*)a, *(const char* const*)b);
}

/* The names in `dir` that match, each behind the `head` bytes of the pattern. */
static int expand_in(q_entry* e, const char* dir, size_t head, char* err, size_t cap) {
    char (*names)[CF_PLATFORM_NAME_MAX];
    cf_error why = CF_ERROR_INIT;
    int      i, n;

    names   = (char (*)[CF_PLATFORM_NAME_MAX])malloc(Q_MAX_FILES * sizeof *names);
    e->file = (char**)calloc(Q_MAX_FILES + 1u, sizeof *e->file);
    if (names == NULL || e->file == NULL) {
        free(names);
        (void)cf_fmt(err, cap, "no room for the files of '%s'", e->locator);
        return 2;
    }
    n = cf_platform_dir_list(dir, names, (int)Q_MAX_FILES, &why);
    if (n < 0) {
        (void)cf_fmt(err, cap, "%s: %s", e->locator, why.message);
    }
    for (i = 0; i < n; ++i) {
        const size_t len = strlen(names[i]);
        char*        path;

        if (!matches(e->locator + head, names[i])) {
            continue;
        }
        path = (char*)malloc(head + len + 1u);
        if (path == NULL) {
            (void)cf_fmt(err, cap, "no room for the files of '%s'", e->locator);
            n = -1;
            break;
        }
        memcpy(path, e->locator, head);
        memcpy(path + head, names[i], len + 1u);
        e->file[e->files++] = path;
    }
    free(names);
    if (n < 0) {
        return 2;
    }
    if (e->files == 0u) {
        (void)cf_fmt(err, cap, "no file matches '%s'", e->locator);
        return 2;
    }
    qsort((void*)e->file, e->files, sizeof *e->file, by_name);
    return 0;
}

int q_entry_expand(q_entry* e, char* err, size_t cap) {
    const char* p;
    size_t      head = 0u;
    char*       dir;
    FILE*       f;
    int         rc;

    if (e->kind != Q_E_DOCUMENT || strpbrk(e->locator, "*?") == NULL) {
        return 0;
    }
    f = (FILE*)cf_platform_fopen(e->locator, "rb");
    if (f != NULL) {
        (void)fclose(f);
        return 0; /* a file has the name as it is written */
    }
    for (p = e->locator; *p != '\0'; ++p) {
#if defined(_WIN32)
        head = (*p == '/' || *p == '\\') ? (size_t)(p - e->locator) + 1u : head;
#else
        head = (*p == '/') ? (size_t)(p - e->locator) + 1u : head;
#endif
    }
    if (strcspn(e->locator, "*?") < head) {
        (void)cf_fmt(err, cap,
                     "'%s': only the name of the files is a pattern, not a "
                     "directory's",
                     e->locator);
        return 2;
    }
    if (e->locator[head] == '.') {
        (void)cf_fmt(err, cap, "'%s': a pattern finds no name that begins with a dot",
                     e->locator);
        return 2;
    }
    if (!e->aliased) {
        (void)cf_fmt(err, cap, "a pattern needs a name for its table: name=%s",
                     e->locator);
        return 2;
    }
    dir = (head > 1u) ? dup_n(e->locator, head - 1u)
                      : dup_n((head == 1u) ? "/" : ".", 1u);
    if (dir == NULL) {
        (void)cf_fmt(err, cap, "no room for the files of '%s'", e->locator);
        return 2;
    }
    rc = expand_in(e, dir, head, err, cap);
    free(dir);
    return rc;
}

void q_entry_free(q_entry* e) {
    size_t i;

    for (i = 0; i < e->files; ++i) {
        free(e->file[i]);
    }
    free((void*)e->file);
    free(e->schema);
    free(e->name);
    free(e->locator);
    free(e->selector);
    free(e->table);
    free(e->profile);
    free(e->space);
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
            (e.name == NULL || e.locator == NULL ||
             (e.kind != Q_E_DOCUMENT && e.table == NULL) ||
             (e.kind == Q_E_POSTGRES && (e.profile == NULL || e.space == NULL)))) {
            (void)cf_fmt(err, cap, "no room for the sources");
            rc = 2;
        }
        if (rc == 0) {
            rc = q_entry_expand(&e, err, cap);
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
    if (n > b->lim->staging - b->staged) {
        (void)cf_fmt(err, cap, "%s: staging over %zu bytes, the limit of the run",
                     e->locator, b->lim->staging);
        return 2;
    }
    b->staged += n;
    return 0;
}

/* What a table is made and filled from. */
typedef struct stage_ctx {
    const q_entry*         e;
    const q_relation_desc* d;
} stage_ctx;

static void create_sql(cf_sink* out, const void* ctx) {
    const stage_ctx* c = (const stage_ctx*)ctx;
    size_t           i;

    cf_sink_puts(out, "CREATE TABLE ");
    table_name(out, c->e);
    cf_sink_putc(out, '(');
    for (i = 0; i < c->d->count; ++i) {
        cf_sink_puts(out, (i == 0) ? "" : ", ");
        quote_ident(out, c->d->column[i].name);
        if (c->d->column[i].type[0] != '\0') {
            cf_sink_putc(out, ' ');
            cf_sink_puts(out, c->d->column[i].type);
        }
    }
    cf_sink_putc(out, ')');
}

static void insert_sql(cf_sink* out, const void* ctx) {
    const stage_ctx* c = (const stage_ctx*)ctx;
    size_t           i;

    cf_sink_puts(out, "INSERT INTO ");
    table_name(out, c->e);
    cf_sink_puts(out, " VALUES (");
    for (i = 0; i < c->d->count; ++i) {
        cf_sink_puts(out, (i == 0) ? "?" : ", ?");
    }
    cf_sink_putc(out, ')');
}

/* The value, bound for the step that follows: SQLite copies it into the
   table then. */
void q_name_sql(cf_sink* out, const char* name) {
    cf_sink_putc(out, '"');
    for (; *name != '\0'; ++name) {
        if (*name == '"') {
            cf_sink_putc(out, '"');
        }
        cf_sink_putc(out, *name);
    }
    cf_sink_putc(out, '"');
}

static int bind_datum(sqlite3_stmt* st, int col, const q_datum* d) {
    const char* p = (d->p != NULL) ? d->p : "";

    switch (d->kind) {
    case Q_D_INT:
        return sqlite3_bind_int64(st, col, (sqlite3_int64)d->i);
    case Q_D_REAL:
        return sqlite3_bind_double(st, col, d->r);
    case Q_D_TEXT:
        return sqlite3_bind_text(st, col, p, (int)d->n, SQLITE_STATIC);
    case Q_D_BLOB:
        return sqlite3_bind_blob(st, col, p, (int)d->n, SQLITE_STATIC);
    case Q_D_NULL:
    default:
        return sqlite3_bind_null(st, col);
    }
}

/* NULL when the build has none for the entry. */
static const q_provider* provider_of(const q_entry* e) {
    if (e->kind == Q_E_SQLITE) {
        return &q_provider_sqlite;
    }
    if (e->kind == Q_E_POSTGRES) {
#if defined(CF_WITH_PQ) && CF_WITH_PQ
        return &q_provider_postgres;
#else
        return NULL;
#endif
    }
    return &q_provider_documents;
}

int q_make(sqlite3* db, const q_entry* e, const q_relation_desc* d, char* err,
           size_t cap) {
    stage_ctx c;
    char*     sql;
    int       rc;

    c.e = e;
    c.d = d;
    sql = sql_of(create_sql, &c);
    rc  = exec(db, sql, err, cap);
    free(sql);
    return rc;
}

int q_relate(sqlite3* db, const q_entry* e, q_budget* b, q_staged* s, char* err,
             size_t cap) {
    s->e = e;
    s->p = provider_of(e);
    if (s->p == NULL) {
        (void)cf_fmt(err, cap,
                     "%s: this configforge-query was built without CF_WITH_PQ",
                     e->locator);
        return 2;
    }
    if (q_schema(db, e, err, cap) != 0 ||
        s->p->open(&s->state, e, b, &s->d, err, cap) != 0) {
        return 2;
    }
    return q_make(db, e, &s->d, err, cap);
}

int q_fill(sqlite3* db, q_staged* s, const q_scan* want, q_budget* b, char* err,
           size_t cap) {
    const q_entry* e  = s->e;
    sqlite3_stmt*  st = NULL;
    stage_ctx      c;
    q_batch        rows;
    char*          sql;
    size_t         i, j;
    int            rc = 0;

    c.e = e;
    c.d = &s->d;
    sql = sql_of(insert_sql, &c);
    if (sql == NULL || sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) {
        (void)cf_fmt(err, cap, "%s", (sql == NULL) ? "no room" : sqlite3_errmsg(db));
        rc = 2;
    }
    free(sql);
    /* One transaction for all: a step alone would make and end its own. */
    if (rc == 0) {
        rc = exec(db, "BEGIN", err, cap);
    }
    if (rc == 0 && s->p->scan != NULL) {
        rc = s->p->scan(s->state, want, err, cap);
    }
    rows.rows = 1u;
    while (rc == 0 && rows.rows != 0u) {
        rc = s->p->next(s->state, &rows, err, cap);
        for (i = 0; rc == 0 && i < rows.rows; ++i) {
            const q_datum* row = rows.at + (i * s->d.count);

            for (j = 0; rc == 0 && j < s->d.count; ++j) {
                rc = charge(b, row[j].cost, e, err, cap);
                if (rc == 0 && bind_datum(st, (int)j + 1, &row[j]) != SQLITE_OK) {
                    (void)cf_fmt(err, cap, "%s: %s", e->locator, sqlite3_errmsg(db));
                    rc = 2;
                }
            }
            if (rc == 0 &&
                (sqlite3_step(st) != SQLITE_DONE || sqlite3_reset(st) != SQLITE_OK)) {
                (void)cf_fmt(err, cap, "%s: %s", e->locator, sqlite3_errmsg(db));
                rc = 2;
            }
            ++b->rows;
        }
    }
    (void)sqlite3_finalize(st);
    return (rc == 0) ? exec(db, "COMMIT", err, cap) : rc;
}

void q_staged_free(q_staged* s) {
    if (s->p != NULL) {
        s->p->close(s->state);
    }
    memset(s, 0, sizeof *s);
}

int q_stage(sqlite3* db, const q_entry* e, q_budget* b, char* err, size_t cap) {
    q_staged s;
    q_scan   all;
    int      rc;

    memset(&s, 0, sizeof s);
    memset(&all, 0, sizeof all);
    rc = q_relate(db, e, b, &s, err, cap);
    if (rc == 0) {
        rc = q_fill(db, &s, &all, b, err, cap);
    }
    q_staged_free(&s);
    return rc;
}
