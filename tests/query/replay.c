/*
 * replay.c - the other side of --emit-sql standard (Y-44): the statement
 * and the binding manifest that configforge-query wrote, run on a second
 * in-memory SQLite, and its rows held against the tool's own.
 *
 *     query_replay <export> <rows.json>
 *
 * Each relation of the manifest is bound from the manifest alone: its
 * locator is read, and a table of the manifest's name, columns and types is
 * filled from it. The exported statement then runs as it is, but for the two
 * things that make SQLite stand for an engine of the standard, both said
 * here: FETCH FIRST n ROWS ONLY is SQLite's LIMIT n, and LIKE is told to
 * compare case. The rows must be those of <rows.json> (the tool's
 * --format json), in order, each value of the same type.
 */

#include "source.h"

#include <stdlib.h>
#include <string.h>

#define R_ERR 768
#define R_SQL 16384

static int fail(const char* what, const char* detail) {
    fprintf(stderr, "replay: %s%s%s\n", what, (detail != NULL) ? ": " : "",
            (detail != NULL) ? detail : "");
    return 1;
}

static char* read_file(const char* path) {
    FILE*  f = fopen(path, "rb");
    char*  text;
    long   size = -1;
    size_t got;

    if (f == NULL) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) == 0) {
        size = ftell(f);
    }
    if (size < 0 || fseek(f, 0, SEEK_SET) != 0) {
        (void)fclose(f);
        return NULL;
    }
    text = (char*)malloc((size_t)size + 1u);
    got  = (text != NULL) ? fread(text, 1, (size_t)size, f) : 0u;
    (void)fclose(f);
    if (text != NULL) {
        text[got] = '\0';
    }
    return text;
}

static char* dup_text(const char* s) {
    size_t n = (s != NULL) ? strlen(s) + 1u : 0u;
    char*  d = (n != 0u) ? (char*)malloc(n) : NULL;

    if (d != NULL) {
        memcpy(d, s, n);
    }
    return d;
}

/* The child of `parent` named `key`, or -1. */
static long child(const q_view* v, long parent, const char* key) {
    size_t i;

    for (i = 0; i < v->count; ++i) {
        if (v->rows[i].parent == parent && v->rows[i].key != NULL &&
            strcmp(v->rows[i].key, key) == 0) {
            return (long)i;
        }
    }
    return -1;
}

/* The `n`th member of the array `parent`, or -1. */
static long member(const q_view* v, long parent, size_t n) {
    size_t i, at = 0;

    for (i = 0; i < v->count; ++i) {
        if (v->rows[i].parent == parent && at++ == n) {
            return (long)i;
        }
    }
    return -1;
}

/* A child's text, or NULL when it is null or missing. */
static const char* text_of(const q_view* v, long parent, const char* key) {
    long at = child(v, parent, key);

    return (at >= 0 && v->rows[at].type == Q_STRING) ? v->rows[at].value.u.t.p : NULL;
}

static int run(sqlite3* db, const char* sql) {
    char* msg = NULL;

    if (sqlite3_exec(db, sql, NULL, NULL, &msg) != SQLITE_OK) {
        (void)fail(sql, (msg != NULL) ? msg : sqlite3_errmsg(db));
        sqlite3_free(msg);
        return 1;
    }
    return 0;
}

/* "a", "b" of the manifest's columns into `names`, and with their types
   into `defs`. */
static int columns(const q_view* v, long cols, char* names, char* defs) {
    size_t i;
    long   c;

    names[0] = '\0';
    defs[0]  = '\0';
    for (i = 0; (c = member(v, cols, i)) >= 0; ++i) {
        const char* name = text_of(v, c, "name");
        const char* type = text_of(v, c, "type");
        if (name == NULL || type == NULL || strchr(name, '"') != NULL ||
            strlen(names) + strlen(name) + 8u > R_SQL / 4) {
            return fail("a column of the manifest has no name or type", NULL);
        }
        (void)cf_fmt(names + strlen(names), R_SQL - strlen(names), "%s\"%s\"",
                     (i == 0) ? "" : ", ", name);
        (void)cf_fmt(defs + strlen(defs), R_SQL - strlen(defs), "%s\"%s\" %s",
                     (i == 0) ? "" : ", ", name, type);
    }
    return (i == 0) ? fail("a relation of the manifest has no column", NULL) : 0;
}

/* The source has no column that the manifest leaves out. */
static int complete(sqlite3* db, const char* staged, const q_view* v, long cols) {
    char          sql[128];
    sqlite3_stmt* st = NULL;
    size_t        n  = 0;
    size_t        in = 0;

    while (member(v, cols, in) >= 0) {
        ++in;
    }
    (void)cf_fmt(sql, sizeof sql, "SELECT * FROM \"%s\"", staged);
    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) {
        return fail(sql, sqlite3_errmsg(db));
    }
    n = (size_t)sqlite3_column_count(st);
    (void)sqlite3_finalize(st);
    return (n == in) ? 0 : fail("the manifest's columns are not the source's", staged);
}

static int bind_relation(sqlite3* db, const q_view* v, long rel, size_t i, q_budget* b,
                         char** schemas, size_t* nschemas) {
    const char* name    = text_of(v, rel, "name");
    const char* schema  = text_of(v, rel, "schema");
    const char* adapter = text_of(v, rel, "adapter");
    const char* locator = text_of(v, rel, "locator");
    const char* sel     = text_of(v, rel, "selector");
    long        cols    = child(v, rel, "columns");
    static char names[R_SQL], defs[R_SQL], sql[3 * R_SQL];
    char        staged[32], err[R_ERR];
    q_entry     e;
    size_t      k;
    int         nodes;

    if (name == NULL || adapter == NULL || locator == NULL || cols < 0 ||
        child(v, rel, "profile") < 0 || child(v, rel, "schema") < 0 ||
        child(v, rel, "selector") < 0) {
        return fail("a relation of the manifest lacks a member", NULL);
    }
    nodes = strstr(adapter, "-nodes") != NULL;
    (void)cf_fmt(staged, sizeof staged, "cf_staged_%d", (int)i);
    memset(&e, 0, sizeof e);
    e.name    = staged;
    e.locator = dup_text(locator);
    e.kind    = (strcmp(adapter, "sqlite") == 0) ? Q_E_SQLITE : Q_E_DOCUMENT;
    if (e.kind == Q_E_SQLITE && sel == NULL) {
        return fail("a sqlite relation has no selector", name);
    }
    e.table = (e.kind == Q_E_SQLITE) ? dup_text(sel) : NULL;
    e.selector =
        (e.kind == Q_E_DOCUMENT && !nodes && sel != NULL) ? dup_text(sel) : NULL;
    e.aliased = 1;
    if (q_entry_expand(&e, err, sizeof err) != 0 ||
        q_stage(db, &e, b, err, sizeof err) != 0) {
        return fail("cannot bind", err);
    }
    while (e.files > 0u) {
        free(e.file[--e.files]);
    }
    free(e.file);
    free(e.locator);
    free(e.table);
    free(e.selector);
    /* A node view under a selector is the node there and all below it. */
    if (nodes && sel != NULL) {
        sqlite3_stmt* st = NULL;
        (void)cf_fmt(sql, sizeof sql,
                     "DELETE FROM \"%s\" WHERE NOT (substr(path, 1, length(?1)) = ?1 "
                     "AND substr(path, length(?1) + 1, 1) IN ('', '.', '['))",
                     staged);
        if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK ||
            sqlite3_bind_text(st, 1, sel, -1, SQLITE_STATIC) != SQLITE_OK ||
            sqlite3_step(st) != SQLITE_DONE) {
            return fail(sql, sqlite3_errmsg(db));
        }
        (void)sqlite3_finalize(st);
    }
    if (columns(v, cols, names, defs) != 0 || complete(db, staged, v, cols) != 0) {
        return 1;
    }
    if (schema != NULL) {
        for (k = 0; k < *nschemas && sqlite3_stricmp(schemas[k], schema) != 0; ++k) {
        }
        if (k == *nschemas) {
            schemas[(*nschemas)++] = dup_text(schema);
            if (sqlite3_stricmp(schema, "temp") != 0 &&
                sqlite3_stricmp(schema, "main") != 0) {
                (void)cf_fmt(sql, sizeof sql, "ATTACH ':memory:' AS \"%s\"", schema);
                if (run(db, sql) != 0) {
                    return 1;
                }
            }
        }
    }
    (void)cf_fmt(sql, sizeof sql, "CREATE TABLE \"%s\".\"%s\"(%s)",
                 (schema != NULL) ? schema : "main", name, defs);
    if (run(db, sql) != 0) {
        return 1;
    }
    (void)cf_fmt(sql, sizeof sql, "INSERT INTO \"%s\".\"%s\"(%s) SELECT %s FROM \"%s\"",
                 (schema != NULL) ? schema : "main", name, names, names, staged);
    if (run(db, sql) != 0) {
        return 1;
    }
    (void)cf_fmt(sql, sizeof sql, "DROP TABLE \"%s\"", staged);
    return run(db, sql);
}

/* One value of the replayed row against the tool's node. */
static int same_value(sqlite3_stmt* st, int col, const q_view* v, long at) {
    const q_node* n = &v->rows[at];
    const char*   t;

    switch (sqlite3_column_type(st, col)) {
    case SQLITE_NULL:
        return n->type == Q_NULL;
    case SQLITE_INTEGER:
        return n->type == Q_INT &&
               (sqlite3_int64)n->value.u.i == sqlite3_column_int64(st, col);
    case SQLITE_FLOAT:
        t = (const char*)sqlite3_column_text(st, col);
        return n->type == Q_REAL && t != NULL && strtod(t, NULL) == n->value.u.r;
    case SQLITE_TEXT:
        t = (const char*)sqlite3_column_text(st, col);
        return n->type == Q_STRING && t != NULL && strcmp(t, n->value.u.t.p) == 0;
    default: /* a BLOB is the object {"$blob": ...} */
        return n->type == Q_TABLE && child(v, at, "$blob") >= 0;
    }
}

static int same_rows(sqlite3* db, const char* sql, const q_view* want) {
    long          all  = child(want, 0, "rows");
    sqlite3_stmt* st   = NULL;
    const char*   tail = NULL;
    size_t        rows = 0;
    int           step, j;

    if (sqlite3_prepare_v2(db, sql, -1, &st, &tail) != SQLITE_OK || st == NULL ||
        (tail != NULL && *tail != '\0')) {
        return fail("the exported statement does not prepare", sqlite3_errmsg(db));
    }
    while ((step = sqlite3_step(st)) == SQLITE_ROW) {
        long row = member(want, all, rows);
        if (row < 0) {
            return fail("the replay has more rows than the tool", NULL);
        }
        for (j = 0; j < sqlite3_column_count(st); ++j) {
            long at = member(want, row, (size_t)j);
            if (at < 0 || want->rows[at].key == NULL ||
                strcmp(want->rows[at].key, sqlite3_column_name(st, j)) != 0) {
                return fail("the columns differ", sqlite3_column_name(st, j));
            }
            if (!same_value(st, j, want, at)) {
                fprintf(stderr, "replay: row %d, column '%s' differs\n", (int)rows,
                        sqlite3_column_name(st, j));
                return 1;
            }
        }
        if (member(want, row, (size_t)j) >= 0) {
            return fail("the tool has more columns than the replay", NULL);
        }
        ++rows;
    }
    (void)sqlite3_finalize(st);
    if (step != SQLITE_DONE) {
        return fail("the exported statement failed", sqlite3_errmsg(db));
    }
    if (member(want, all, rows) >= 0) {
        return fail("the tool has more rows than the replay", NULL);
    }
    printf("replayed: %d rows\n", (int)rows);
    return 0;
}

/* "FETCH FIRST n ROWS ONLY" at the end, as SQLite's "LIMIT n". */
static void to_sqlite(char* sql) {
    static const char tail[] = " ROWS ONLY";
    char*             at     = NULL;
    char*             next   = sql;
    size_t            n;

    while ((next = strstr(next, " FETCH FIRST ")) != NULL) {
        at = next;
        ++next;
    }
    if (at == NULL) {
        return;
    }
    n = strspn(at + 13, "0123456789");
    if (n != 0 && strcmp(at + 13 + n, tail) == 0) {
        memmove(at + 7, at + 13, n);
        memcpy(at, " LIMIT ", 7);
        at[7 + n] = '\0';
    }
}

/* <file> as {"rows": ...} in <file>.rows.json, named in `out`. */
static int wrap_rows(const char* file, char* out, size_t cap) {
    char* text = read_file(file);
    FILE* f;
    int   rc = 1;

    (void)cf_fmt(out, cap, "%s.rows.json", file);
    f = (text != NULL) ? fopen(out, "wb") : NULL;
    if (f != NULL) {
        rc = (fputs("{\"rows\": ", f) < 0 || fputs(text, f) < 0 || fputs("}\n", f) < 0);
        rc |= (fclose(f) != 0);
    }
    free(text);
    return rc;
}

int main(int argc, char** argv) {
    static char* schemas[Q_MAX_SOURCES * 2];
    size_t       nschemas = 0, i;
    q_view       manifest, want;
    q_limits     lim;
    q_budget     b;
    sqlite3*     db = NULL;
    char*        text;
    char*        cut;
    char*        next;
    static char  path[1024], rows_path[1024], err[R_ERR];
    FILE*        f;
    long         rels, rel;
    int          rc = 0;

    if (argc != 3) {
        return fail("query_replay <export> <rows.json>", NULL);
    }
    text = read_file(argv[1]);
    if (text == NULL) {
        return fail("cannot read", argv[1]);
    }
    /* The rows are an array; the reader takes a document that is a table. */
    if (wrap_rows(argv[2], rows_path, sizeof rows_path) != 0) {
        return fail("cannot read", argv[2]);
    }
    /* The manifest follows the last line that holds "---". */
    cut  = NULL;
    next = text;
    while ((next = strstr(next, "\n---\n")) != NULL) {
        cut = next;
        ++next;
    }
    if (cut == NULL) {
        return fail("no '---' line in the export", NULL);
    }
    *cut = '\0';
    (void)cf_fmt(path, sizeof path, "%s.manifest.json", argv[1]);
    f = fopen(path, "wb");
    if (f == NULL || fputs(cut + 5, f) < 0 || fclose(f) != 0) {
        return fail("cannot write", path);
    }
    q_limits_init(&lim);
    memset(&b, 0, sizeof b);
    b.lim = &lim;
    if (q_view_read(&manifest, path, NULL, Q_STAGING_BYTES, &lim, err, sizeof err) !=
            0 ||
        q_view_read(&want, rows_path, NULL, Q_STAGING_BYTES, &lim, err, sizeof err) !=
            0) {
        return fail("cannot read", err);
    }
    rels = child(&manifest, 0, "relations");
    if (child(&manifest, 0, "parameters") < 0 || rels < 0) {
        return fail("the manifest lacks relations or parameters", NULL);
    }
    if (sqlite3_open(":memory:", &db) != SQLITE_OK) {
        return fail("cannot open the second coordinator", NULL);
    }
    for (i = 0; rc == 0 && (rel = member(&manifest, rels, i)) >= 0; ++i) {
        rc = bind_relation(db, &manifest, rel, i, &b, schemas, &nschemas);
    }
    if (rc == 0) {
        rc = run(db, "PRAGMA case_sensitive_like = ON");
    }
    if (rc == 0) {
        to_sqlite(text);
        rc = same_rows(db, text, &want);
    }
    for (i = 0; i < nschemas; ++i) {
        free(schemas[i]);
    }
    (void)sqlite3_close(db);
    q_view_free(&manifest);
    q_view_free(&want);
    free(text);
    return rc;
}
