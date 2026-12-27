/*
 * sql_back.h - a script of SQL run in SQLite, and its rows held to the document it
 * was made of (Q-2, D-315). sql_run.c gives it documents, tests/fuzz/sql.c any bytes.
 * Static functions, C89.
 */

#ifndef CONFIGFORGE_TESTS_CODEC_SQL_BACK_H
#define CONFIGFORGE_TESTS_CODEC_SQL_BACK_H

#include "../../tools/node_path.h"
#include "sql_out.h"

#include <sqlite3.h>
#include <stdio.h>
#include <string.h>

/* `n`'s path from the top, by the segments. */
static size_t sb_path(cf_sink* s, const cv_node* n) {
    q_seg seg;

    if (n->parent == NULL) {
        return 0;
    }
    (void)sb_path(s, n->parent);
    memset(&seg, 0, sizeof seg);
    seg.is_index = n->name == NULL;
    seg.index    = n->pos;
    seg.key      = n->name;
    seg.keylen   = n->nlen;
    q_path_put(s, s->len, &seg);
    return s->len;
}

static int sb_same(sqlite3_stmt* st, int column, const char* p, size_t n) {
    return sqlite3_column_type(st, column) == SQLITE_TEXT &&
           (size_t)sqlite3_column_bytes(st, column) == n &&
           (n == 0u || memcmp(sqlite3_column_text(st, column), p, n) == 0);
}

/* The row `st` is at is the node `n`: NULL, or what is not so. */
static const char* sb_row(sqlite3_stmt* st, const cv_node* n, sqlite3_int64 seq) {
    static char path[1 << 18];
    cf_sink     s;
    const char* type = (n->kind == CVN_TABLE)   ? "table"
                       : (n->kind == CVN_ARRAY) ? "array"
                                                : NULL;
    const int   held = sqlite3_column_type(st, 3);

    cf_sink_init(&s, path, sizeof path);
    (void)sb_path(&s, n);
    if (sqlite3_column_int64(st, 0) != seq) {
        return "the order";
    }
    if (s.len < sizeof path && !sb_same(st, 1, path, s.len)) {
        return "the path";
    }
    if (type != NULL) {
        return (sb_same(st, 2, type, 5u) && held == SQLITE_NULL) ? NULL : "a container";
    }
    if (n->digits != NULL) {
        return sb_same(st, 3, n->digits, n->ndigits) ? NULL : "a number's digits";
    }
    switch (n->value.type) {
    case CF_TYPE_BOOL:
        return (sb_same(st, 2, "bool", 4u) && held == SQLITE_INTEGER &&
                sqlite3_column_int(st, 3) == (n->value.u.b ? 1 : 0))
                   ? NULL
                   : "a boolean";
    case CF_TYPE_INT:
        return (sb_same(st, 2, "int", 3u) && held == SQLITE_INTEGER &&
                sqlite3_column_int64(st, 3) == (sqlite3_int64)n->value.u.i)
                   ? NULL
                   : "an integer";
#if CF_WITH_REAL
    case CF_TYPE_REAL: {
        const double r = sqlite3_column_double(st, 3);

        return (sb_same(st, 2, "real", 4u) && held == SQLITE_FLOAT &&
                memcmp(&r, &n->value.u.r, sizeof r) == 0)
                   ? NULL
                   : "a real";
    }
#endif
    case CF_TYPE_TEXT:
        return (sb_same(st, 2, "string", 6u) &&
                sb_same(st, 3, n->value.u.t.p, n->value.u.t.n))
                   ? NULL
                   : "a text";
    case CF_TYPE_NULL:
        break;
    }
    return (sb_same(st, 2, "null", 4u) && held == SQLITE_NULL) ? NULL : "a null";
}

static const cv_node* sb_next(const cv_node* n) {
    if (n->first != NULL) {
        return n->first;
    }
    while (n != NULL && n->next == NULL) {
        n = n->parent;
    }
    return (n != NULL) ? n->next : NULL;
}

/* The script of `t`'s lists of tables run with the references held to: 0, or 1 when
   it is refused, or -1 with `why`. */
static int sb_related(const cv_tree* t, const char** why, cf_error* err) {
    sqlite3*   db = NULL;
    sq_records how;
    sq_out     o;
    int        rc;

    memset(&how, 0, sizeof how);
    if (!sq_open(&o, NULL, SQ_SQLITE)) {
        return 1;
    }
    rc = sq_tables(&o, t, &how, err);
    if (rc != 0 || o.failed) {
        rc   = (o.n == 0u || rc == 2) ? 1 : -1;
        *why = "a refusal wrote something";
        sq_close(&o);
        return rc;
    }
    sq_put(&o, "", 1);
    *why = NULL;
    if (sqlite3_open(":memory:", &db) != SQLITE_OK ||
        sqlite3_exec(db, "PRAGMA foreign_keys = ON", NULL, NULL, NULL) != SQLITE_OK) {
        *why = "no database";
    } else if (sqlite3_exec(db, o.p, NULL, NULL, NULL) != SQLITE_OK) {
        *why = "SQLite refuses it";
        fprintf(stderr, "%s\n", sqlite3_errmsg(db));
    } else {
        /* it ran */
    }
    (void)sqlite3_close(db);
    sq_close(&o);
    return (*why == NULL) ? 0 : -1;
}

/* The script of `t` run and read back. 0: the same; 1: the script is refused, with
   `err` set; -1 with `why`. */
static int sb_check(const cv_tree* t, const char* table, const char** why,
                    cf_error* err) {
    sqlite3*       db = NULL;
    sqlite3_stmt*  st = NULL;
    const cv_node* n  = t->root;
    sqlite3_int64  seq;
    sq_out         o;
    int            rc;

    *why = NULL;
    if (!sq_open(&o, NULL, SQ_SQLITE)) {
        return 1;
    }
    rc = sq_nodes(&o, t, table, err);
    if (rc != 0 || o.failed) {
        sq_close(&o);
        return 1;
    }
    sq_put(&o, "", 1);
    if (sqlite3_open(":memory:", &db) != SQLITE_OK) {
        *why = "no database";
    } else if (sqlite3_exec(db, o.p, NULL, NULL, NULL) != SQLITE_OK) {
        *why = sqlite3_errmsg(db);
        fprintf(stderr, "%s\n", *why);
    } else if (sqlite3_get_autocommit(db) == 0) {
        *why = "the transaction is open";
    } else if (sqlite3_prepare_v2(db, "SELECT count(*) FROM sqlite_master", -1, &st,
                                  NULL) != SQLITE_OK ||
               sqlite3_step(st) != SQLITE_ROW || sqlite3_column_int(st, 0) != 3) {
        *why = "not three tables";
    } else {
        char* sql = sqlite3_mprintf("SELECT * FROM \"%w\" ORDER BY seq", table);

        (void)sqlite3_finalize(st);
        st = NULL;
        if (sql == NULL || sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) {
            *why = "its table is not there";
        }
        for (seq = 0; *why == NULL && n != NULL; ++seq, n = sb_next(n)) {
            *why = (sqlite3_step(st) == SQLITE_ROW) ? sb_row(st, n, seq) : "a row less";
        }
        if (*why == NULL && sqlite3_step(st) != SQLITE_DONE) {
            *why = "a row more";
        }
        sqlite3_free(sql);
    }
    (void)sqlite3_finalize(st);
    (void)sqlite3_close(db);
    sq_close(&o);
    return (*why == NULL) ? 0 : -1;
}

#endif
