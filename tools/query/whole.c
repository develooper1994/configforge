/*
 * whole.c - the tables of a source as one document (Q-4, D-317): each a list of its
 * rows, the rows of one in those of another by --nest, or, where `convert --to sql`
 * left its two tables, the document that they were made of. C89.
 */

#include "whole.h"

#include "../node_path.h"
#include "configforge/cf_text.h"

#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* What a cell has to be. */
typedef enum w_type {
    W_ANY, /* what the table holds */
    W_BOOL,
    W_INT,
    W_REAL,
    W_STRING,
    W_NULL
} w_type;

typedef enum w_gap { W_IS_NULL, W_IS_ABSENT } w_gap;

typedef struct w_cell {
    cf_bool skip; /* made by the script, or what --nest takes */
    q_seg*  at;   /* in the record; none: the row is the value */
    size_t  n;
    w_type  type;
    w_gap   gap; /* what NULL is */
} w_cell;

/* A row that another table's rows belong to. */
typedef struct w_place {
    cf_value key;
    cv_node* record;
    cv_node* list;
} w_place;

/* A table's part in the document. */
typedef struct w_plan {
    const w_rel*   rel;
    w_cell*        cell;
    cf_bool        planned;
    cf_bool        done;
    cf_bool        scalars;
    struct w_plan* parent;  /* NULL: a list at the top */
    size_t         up;      /* of the parent's columns, the one that is named, */
    size_t         own;     /* and the one that names it */
    cf_bool        by_link; /* which it does as a foreign key of SQLite does */
    q_seg*         at;      /* the list's place, in the parent's record or at the top */
    size_t         n;
    w_gap          gap; /* what a record without rows has: an empty list, or none */
    size_t         pos; /* the column of the order, or W_NONE: the table's own */
    w_place*       place;
    size_t         places;
    size_t         cap;
} w_plan;

typedef struct w_ctx {
    w_db*    w;
    cv_tree* t;
    w_plan*  plan;
    char*    err;
    size_t   cap;
    long     rows;
    size_t   bytes;
} w_ctx;

static int w_full(const w_ctx* c) {
    if (c->t->over) {
        (void)cf_fmt(c->err, c->cap, "%s: a document of more than the tool holds",
                     c->w->name);
        return 2;
    }
    return w_no_room(c->err, c->cap);
}

static int w_failed(const w_ctx* c) {
    if (c->w->late) {
        (void)cf_fmt(c->err, c->cap, "%s: ran past %zu ms, the limit", c->w->name,
                     (size_t)c->w->lim->timeout_ms);
    } else {
        (void)cf_fmt(c->err, c->cap, "%s: %s", c->w->name, sqlite3_errmsg(c->w->db));
    }
    return 2;
}

/* Text that a document can hold. */
static cf_bool w_utf8(const char* p, size_t n) {
    return (n == 0u || cf_text_utf8_valid(p, n) == n) ? CF_TRUE : CF_FALSE;
}

/* A path of names into the arena: 0, or 2. */
static int w_path(const w_ctx* c, const char* path, q_seg** at, size_t* n) {
    const size_t len = strlen(path) + 1u;
    char*        buf = (char*)cf_arena_alloc(c->w->ar, len);
    size_t       i;

    *at = (q_seg*)cf_arena_alloc(c->w->ar, (CF_MAX_DEPTH + 1u) * sizeof **at);
    if (buf == NULL || *at == NULL) {
        return w_no_room(c->err, c->cap);
    }
    if (!w_utf8(path, len - 1u) ||
        q_path_parse(path, *at, CF_MAX_DEPTH, n, buf, len) != 0) {
        *n = W_NONE;
    }
    for (i = 0; *n != W_NONE && i < *n; ++i) {
        if ((*at)[i].is_index) {
            *n = W_NONE;
        }
    }
    if (*n == W_NONE) {
        (void)cf_fmt(c->err, c->cap, "%s: '%s' is no path of names", c->w->name, path);
        return 2;
    }
    return 0;
}

/* ------------------------------------------------------------------ *
 * Values
 * ------------------------------------------------------------------ */

/* The column `i` as a value, a text being the statement's until its next step. NULL, or
   what it is that no document holds. */
static const char* w_value(sqlite3_stmt* st, int i, cf_value* v) {
    memset(v, 0, sizeof *v);
    switch (sqlite3_column_type(st, i)) {
    case SQLITE_INTEGER:
        cf_value_int(v, (cf_i64)sqlite3_column_int64(st, i));
        return NULL;
    case SQLITE_FLOAT:
#if CF_WITH_REAL
        cf_value_real(v, sqlite3_column_double(st, i));
        return NULL;
#else
        return "a real number, which this build has none of";
#endif
    case SQLITE_TEXT: {
        const char*  p = (const char*)sqlite3_column_text(st, i);
        const size_t n = (size_t)sqlite3_column_bytes(st, i);

        if (p == NULL) {
            return "a text there is no room for";
        }
        cf_value_text(v, p, n);
        return w_utf8(p, n) ? NULL : "text that is not UTF-8";
    }
    case SQLITE_BLOB:
        return "a BLOB, which no document holds";
    default:
        v->type = CF_TYPE_NULL;
        return NULL;
    }
}

#if CF_WITH_REAL
/* The real that a text spells. */
static cf_bool w_real(const char* p, size_t n, cf_value* v) {
    const cf_bool minus = (n != 0u && p[0] == '-') ? CF_TRUE : CF_FALSE;

    if (n == (minus ? 9u : 8u) && memcmp(p + (minus ? 1 : 0), "Infinity", 8u) == 0) {
        cf_value_real(v, minus ? -1e300 * 1e300 : 1e300 * 1e300);
        return CF_TRUE;
    }
    /* What a double cannot hold is refused with a NaN: the server writes neither. */
    return cf_value_from_text(CF_TYPE_REAL, p, n, v) && (v->u.r >= -DBL_MAX) &&
           (v->u.r <= DBL_MAX);
}
#endif

/* `v` as the type its column has, which PostgreSQL's nodes have as text. */
static cf_bool w_typed(cf_value* v, w_type type) {
    const cf_bool text = (v->type == CF_TYPE_TEXT) ? CF_TRUE : CF_FALSE;
    const char*   p    = text ? v->u.t.p : "";
    const size_t  n    = text ? v->u.t.n : 0u;

    switch (type) {
    case W_BOOL:
        if (text && n == 1u && (*p == '0' || *p == '1')) {
            cf_value_bool(v, (*p == '1') ? CF_TRUE : CF_FALSE);
            return CF_TRUE;
        }
        if (v->type != CF_TYPE_INT || (v->u.i != 0 && v->u.i != 1)) {
            return CF_FALSE;
        }
        cf_value_bool(v, (v->u.i != 0) ? CF_TRUE : CF_FALSE);
        return CF_TRUE;
    case W_INT:
        return v->type == CF_TYPE_INT ||
               (text && cf_value_from_text(CF_TYPE_INT, p, n, v));
    case W_REAL:
#if CF_WITH_REAL
        if (v->type == CF_TYPE_INT) {
            cf_value_real(v, (double)v->u.i);
        }
        return v->type == CF_TYPE_REAL || (text && w_real(p, n, v));
#else
        return CF_FALSE;
#endif
    case W_STRING:
        return text;
    case W_NULL:
        return CF_FALSE;
    case W_ANY:
        break;
    }
    return CF_TRUE;
}

static cf_bool w_type_of(const char* name, w_type* type) {
    static const struct {
        const char* name;
        w_type      type;
    } types[] = {{"bool", W_BOOL},
                 {"int", W_INT},
                 {"real", W_REAL},
                 {"string", W_STRING},
                 {"null", W_NULL}};
    size_t i;

    for (i = 0; i < sizeof types / sizeof types[0]; ++i) {
        if (strcmp(name, types[i].name) == 0) {
            *type = types[i].type;
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * The rows of a table
 * ------------------------------------------------------------------ */

/* A new member of `in`; NULL with the tree saying why. */
static cv_node* w_add(cv_tree* t, cv_node* in, cv_nkind kind, const q_seg* s,
                      const cf_value* v) {
    t->cur = in;
    return cv_member(t, kind, (s != NULL) ? s->key : NULL, (s != NULL) ? s->keylen : 0u,
                     v);
}

/* The member at the path `at` below `in`, its tables made on the way: it is new, or
   NULL is returned, with *taken when something is there already. */
static cv_node* w_reach(cv_tree* t, cv_node* in, const q_seg* at, size_t n,
                        cv_nkind kind, const cf_value* v, cf_bool* taken) {
    size_t i;

    for (i = 0; i < n && in != NULL; ++i) {
        cv_node*      old  = cv_look(t, in, at[i].key, at[i].keylen);
        const cf_bool last = (i + 1u == n) ? CF_TRUE : CF_FALSE;

        if (old != NULL && (last || old->kind != CVN_TABLE)) {
            *taken = CF_TRUE;
            return NULL;
        }
        if (old == NULL) {
            old = w_add(t, in, last ? kind : CVN_TABLE, &at[i], last ? v : NULL);
        }
        in = old;
    }
    return in;
}

static int w_bad_cell(const w_ctx* c, const w_plan* p, size_t row, size_t col,
                      const char* what) {
    (void)cf_fmt(c->err, c->cap, "table '%s', row %zu, column '%s': %s", p->rel->name,
                 row, p->rel->col[col].name, what);
    return 2;
}

static int w_order_of(const cf_value* x, const cf_value* y) {
    size_t n;
    int    d;

    if (x->type != y->type) {
        return (x->type == CF_TYPE_INT) ? -1 : 1;
    }
    if (x->type == CF_TYPE_INT) {
        return (x->u.i > y->u.i) ? 1 : ((x->u.i < y->u.i) ? -1 : 0);
    }
    n = (x->u.t.n < y->u.t.n) ? x->u.t.n : y->u.t.n;
    d = (n != 0u) ? memcmp(x->u.t.p, y->u.t.p, n) : 0;
    return (d != 0) ? d
                    : ((x->u.t.n > y->u.t.n) ? 1 : ((x->u.t.n < y->u.t.n) ? -1 : 0));
}

static int w_places(const void* a, const void* b) {
    return w_order_of(&((const w_place*)a)->key, &((const w_place*)b)->key);
}

/* The record `node`, whose cell in the column that `child` names is the statement's, as
   one that rows of `child` may belong to. */
static int w_remember(w_ctx* c, const w_plan* p, w_plan* child, sqlite3_stmt* st,
                      size_t row, cv_node* node) {
    w_place*    at;
    const char* what;

    if (child->places == child->cap) {
        const size_t cap  = (child->cap == 0u) ? 64u : child->cap * 2u;
        w_place*     grow = (w_place*)realloc(child->place, cap * sizeof *grow);

        if (grow == NULL) {
            return w_no_room(c->err, c->cap);
        }
        child->place = grow;
        child->cap   = cap;
    }
    at         = &child->place[child->places];
    at->record = node;
    at->list   = NULL;
    what       = w_value(st, (int)child->up, &at->key);
    if (what != NULL) {
        return w_bad_cell(c, p, row, child->up, what);
    }
    if (at->key.type == CF_TYPE_NULL) {
        return 0; /* no row can name it */
    }
    if (at->key.type != CF_TYPE_INT && at->key.type != CF_TYPE_TEXT) {
        return w_bad_cell(c, p, row, child->up,
                          "a row is named by an integer or a text");
    }
    if (at->key.type == CF_TYPE_TEXT) {
        at->key.u.t.p = w_kept(c->w->ar, at->key.u.t.p, at->key.u.t.n);
        if (at->key.u.t.p == NULL) {
            return w_no_room(c->err, c->cap);
        }
    }
    ++child->places;
    return 0;
}

/* The list that the statement's row of `p` goes into. */
static int w_list_of(w_ctx* c, w_plan* p, sqlite3_stmt* st, size_t row,
                     w_place** last) {
    cf_bool taken = CF_FALSE;
    w_place want;
    /* The key that w_select_linked found is behind the table's own columns. */
    const char* what =
        w_value(st, (int)(p->by_link ? p->rel->ncols : p->own), &want.key);

    if (what != NULL) {
        return w_bad_cell(c, p, row, p->own, what);
    }
    if (want.key.type != CF_TYPE_INT && want.key.type != CF_TYPE_TEXT) {
        return w_bad_cell(c, p, row, p->own, "it names no row, and would be lost");
    }
    if (*last == NULL || w_places(*last, &want) != 0) {
        *last = (p->places == 0u) ? NULL
                                  : (w_place*)bsearch(&want, p->place, p->places,
                                                      sizeof want, w_places);
    }
    if (*last == NULL) {
        return w_bad_cell(c, p, row, p->own, "there is no row that it names");
    }
    if ((*last)->list == NULL) {
        (*last)->list =
            w_reach(c->t, (*last)->record, p->at, p->n, CVN_ARRAY, NULL, &taken);
        if (taken) {
            (void)cf_fmt(
                c->err, c->cap,
                "table '%s': its list has the name of something in the rows of "
                "'%s'",
                p->rel->name, p->parent->rel->name);
            return 2;
        }
    }
    return ((*last)->list != NULL) ? 0 : w_full(c);
}

/* The statement's row of `p` into `list`. */
static int w_row(w_ctx* c, w_plan* p, sqlite3_stmt* st, size_t row, cv_node* list) {
    cv_node* node = NULL;
    size_t   i;
    int      rc = 0;

    if (!p->scalars) {
        node = w_add(c->t, list, CVN_TABLE, NULL, NULL);
        if (node == NULL) {
            return w_full(c);
        }
    }
    for (i = 0; i < p->rel->ncols; ++i) {
        const w_cell* cell  = &p->cell[i];
        cf_bool       taken = CF_FALSE;
        cv_node*      made;
        cf_value      v;
        const char*   what;

        if (cell->skip) {
            continue;
        }
        what = w_value(st, (int)i, &v);
        if (what == NULL && v.type != CF_TYPE_NULL && !w_typed(&v, cell->type)) {
            what = "it is not of the type that is recorded for it";
        }
        if (what != NULL) {
            return w_bad_cell(c, p, row, i, what);
        }
        c->bytes += (v.type == CF_TYPE_TEXT) ? v.u.t.n : 8u;
        if (c->bytes > c->w->lim->table_bytes) {
            (void)cf_fmt(c->err, c->cap,
                         "%s: more than %zu bytes, the limit of a source", c->w->name,
                         c->w->lim->table_bytes);
            return 2;
        }
        if (v.type == CF_TYPE_NULL && cell->gap == W_IS_ABSENT) {
            continue;
        }
        if (p->scalars) {
            made = w_add(c->t, list, CVN_VALUE, NULL, &v);
        } else {
            made = w_reach(c->t, node, cell->at, cell->n, CVN_VALUE, &v, &taken);
        }
        if (taken) {
            return w_bad_cell(c, p, row, i, "its path is another column's too");
        }
        if (made == NULL) {
            return w_full(c);
        }
    }
    for (i = 0; i < c->w->n && rc == 0 && node != NULL; ++i) {
        if (c->plan[i].parent == p) {
            rc = w_remember(c, p, &c->plan[i], st, row, node);
        }
    }
    return rc;
}

/* The same where SQLite has the foreign key: behind the table's columns is the key of
   the row that the cell names, found as SQLite finds it, by the collation and the type
   of the key's column (the + takes the cell's own type off), or the cell when there is
   none. The cell itself stays as it is: other rows may name this one by it. */
static char* w_select_linked(const w_plan* p) {
    const w_rel* r   = p->rel;
    const char*  key = p->parent->rel->col[p->up].sql;
    const char*  own = r->col[p->own].sql;
    char*        sql = sqlite3_mprintf("SELECT ");
    size_t       i;

    for (i = 0; i < r->ncols && sql != NULL; ++i) {
        sql = sqlite3_mprintf("%zc.%s,", sql, r->col[i].sql);
    }
    if (sql == NULL) {
        return NULL;
    }
    return sqlite3_mprintf("%zcoalesce((SELECT k.%s FROM %s AS k WHERE k.%s = +c.%s),"
                           "c.%s) FROM %s AS c ORDER BY %d%s%s",
                           sql, key, p->parent->rel->sql, key, own, own, r->sql,
                           (int)r->ncols + 1, (*r->order != '\0') ? "," : "", r->order);
}

/* `SELECT *` in the order of the rows, those of one list beside each other. */
static char* w_select(const w_plan* p) {
    const w_rel* r   = p->rel;
    const char*  up  = (p->parent != NULL) ? r->col[p->own].sql : "";
    const char*  own = (p->pos != W_NONE) ? r->col[p->pos].sql : r->order;

    return sqlite3_mprintf("SELECT * FROM %s%s%s%s%s", r->sql,
                           (*up != '\0' || *own != '\0') ? " ORDER BY " : "", up,
                           (*up != '\0' && *own != '\0') ? "," : "", own);
}

/* What the records without a row of `p` have. */
static int w_without(w_ctx* c, const w_plan* p) {
    size_t i;

    for (i = 0; i < p->places && p->gap == W_IS_NULL; ++i) {
        cf_bool taken = CF_FALSE;

        if (p->place[i].list == NULL && w_reach(c->t, p->place[i].record, p->at, p->n,
                                                CVN_ARRAY, NULL, &taken) == NULL) {
            if (!taken) {
                return w_full(c);
            }
            (void)cf_fmt(
                c->err, c->cap,
                "table '%s': its list has the name of something in the rows of "
                "'%s'",
                p->rel->name, p->parent->rel->name);
            return 2;
        }
    }
    return 0;
}

static int w_table(w_ctx* c, w_plan* p) {
    char*         sql  = p->by_link ? w_select_linked(p) : w_select(p);
    sqlite3_stmt* st   = NULL;
    cv_node*      list = NULL;
    w_place*      last = NULL;
    size_t        row  = 0;
    int           step = SQLITE_ROW;
    int           rc   = 0;

    if (sql == NULL) {
        return w_no_room(c->err, c->cap);
    }
    if (sqlite3_prepare_v2(c->w->db, sql, -1, &st, NULL) != SQLITE_OK) {
        rc = w_failed(c);
    }
    sqlite3_free(sql);
    if (rc == 0 && p->parent == NULL) {
        cf_bool taken = CF_FALSE;

        list = w_reach(c->t, c->t->root, p->at, p->n, CVN_ARRAY, NULL, &taken);
        if (taken) {
            (void)cf_fmt(c->err, c->cap, "table '%s': its place is another table's too",
                         p->rel->name);
            rc = 2;
        } else if (list == NULL) {
            rc = w_full(c);
        } else {
            /* its rows come */
        }
    } else if (rc == 0) {
        size_t i;

        if (p->places > 1u) {
            qsort(p->place, p->places, sizeof *p->place, w_places);
        }
        for (i = 1; i < p->places && rc == 0; ++i) {
            if (w_places(&p->place[i - 1u], &p->place[i]) == 0) {
                (void)cf_fmt(c->err, c->cap,
                             "table '%s', column '%s': two rows have one value, and "
                             "rows of '%s' name it",
                             p->parent->rel->name, p->parent->rel->col[p->up].name,
                             p->rel->name);
                rc = 2;
            }
        }
    } else {
        /* the statement failed */
    }
    while (rc == 0 && (step = sqlite3_step(st)) == SQLITE_ROW) {
        ++row;
        if (++c->rows > c->w->lim->source_rows) {
            (void)cf_fmt(c->err, c->cap,
                         "%s: more than %zu rows, the limit of a source", c->w->name,
                         (size_t)c->w->lim->source_rows);
            rc = 2;
        }
        if (rc == 0 && p->parent != NULL) {
            rc   = w_list_of(c, p, st, row, &last);
            list = (last != NULL) ? last->list : NULL;
        }
        if (rc == 0) {
            rc = w_row(c, p, st, row, list);
        }
    }
    if (rc == 0 && step != SQLITE_DONE) {
        rc = w_failed(c);
    }
    (void)sqlite3_finalize(st);
    if (rc == 0 && p->parent != NULL) {
        rc = w_without(c, p);
    }
    p->done = CF_TRUE;
    return rc;
}

/* Every table, a parent before what is in it. */
static int w_tables(w_ctx* c) {
    size_t left = 0;
    size_t i;
    int    rc = 0;

    for (i = 0; i < c->w->n; ++i) {
        left += c->plan[i].done ? 0u : 1u;
    }
    while (left != 0u && rc == 0) {
        const size_t before = left;

        for (i = 0; i < c->w->n && rc == 0; ++i) {
            w_plan* p = &c->plan[i];

            if (!p->done && (p->parent == NULL || p->parent->done)) {
                rc = w_table(c, p);
                --left;
            }
        }
        for (i = 0; left == before && i < c->w->n && rc == 0; ++i) {
            if (!c->plan[i].done) {
                (void)cf_fmt(c->err, c->cap,
                             "table '%s': its rows would be in rows that are in them",
                             c->plan[i].rel->name);
                rc = 2;
            }
        }
    }
    return rc;
}

/* ------------------------------------------------------------------ *
 * Tables as they are
 * ------------------------------------------------------------------ */

/* A name as a path of one. */
static q_seg* w_name(const w_ctx* c, const char* name) {
    q_seg* s = (q_seg*)cf_arena_calloc(c->w->ar, sizeof *s);

    if (s != NULL) {
        s->key    = name;
        s->keylen = strlen(name);
    }
    return s;
}

/* A column declared BOOLEAN holds nothing but 0, 1 and NULL. */
static int w_booleans(const w_ctx* c, const w_plan* p) {
    size_t i;

    for (i = 0; i < p->rel->ncols; ++i) {
        const char*   col = p->rel->col[i].sql;
        sqlite3_stmt* st  = NULL;
        char*         sql;
        int           step = SQLITE_ERROR;

        if (!p->rel->col[i].boolean) {
            continue;
        }
        sql =
            sqlite3_mprintf("SELECT 1 FROM %s WHERE %s IS NOT NULL AND (typeof(%s) <> "
                            "'integer' OR %s NOT IN (0, 1)) LIMIT 1",
                            p->rel->sql, col, col, col);
        if (sql == NULL) {
            return w_no_room(c->err, c->cap);
        }
        if (sqlite3_prepare_v2(c->w->db, sql, -1, &st, NULL) == SQLITE_OK) {
            step = sqlite3_step(st);
        }
        sqlite3_free(sql);
        (void)sqlite3_finalize(st);
        if (step != SQLITE_DONE && step != SQLITE_ROW) {
            return w_failed(c);
        }
        p->cell[i].type = (step == SQLITE_DONE) ? W_BOOL : W_ANY;
    }
    return 0;
}

static int w_flat(w_ctx* c) {
    size_t i, j;
    int    rc = 0;

    for (i = 0; i < c->w->n && rc == 0; ++i) {
        w_plan* p = &c->plan[i];

        p->n  = 1u;
        p->at = w_name(c, p->rel->name);
        if (p->at == NULL) {
            return w_no_room(c->err, c->cap);
        }
        for (j = 0; j < p->rel->ncols; ++j) {
            p->cell[j].n  = 1u;
            p->cell[j].at = w_name(c, p->rel->col[j].name);
            if (p->cell[j].at == NULL) {
                return w_no_room(c->err, c->cap);
            }
        }
        rc = w_booleans(c, p);
    }
    return rc;
}

/* The table and the column of `<table>.<column>`: how many readings there are. */
static int w_named(const w_ctx* c, const char* z, w_plan** p, size_t* col) {
    const size_t n     = strlen(z);
    int          found = 0;
    size_t       i, j;

    for (i = 0; i < c->w->n; ++i) {
        const w_rel* r    = c->plan[i].rel;
        const size_t nlen = strlen(r->name);

        if (n <= nlen || memcmp(z, r->name, nlen) != 0 || z[nlen] != '.') {
            continue;
        }
        for (j = 0; j < r->ncols; ++j) {
            if (strcmp(r->col[j].name, z + nlen + 1u) == 0) {
                *p   = &c->plan[i];
                *col = j;
                ++found;
            }
        }
    }
    return found;
}

static w_plan* w_find(const w_ctx* c, const char* name, cf_bool exact) {
    size_t i;

    for (i = 0; i < c->w->n; ++i) {
        const char* have = c->plan[i].rel->name;

        if (exact ? strcmp(have, name) == 0 : sqlite3_stricmp(have, name) == 0) {
            return &c->plan[i];
        }
    }
    return NULL;
}

static size_t w_col_named(const w_rel* r, const char* name, cf_bool exact) {
    size_t i;

    for (i = 0; i < r->ncols; ++i) {
        if (exact ? strcmp(r->col[i].name, name) == 0
                  : sqlite3_stricmp(r->col[i].name, name) == 0) {
            return i;
        }
    }
    return W_NONE;
}

static int w_nest(w_ctx* c, const char* z) {
    w_plan*       p    = NULL;
    const w_link* link = NULL;
    size_t        col  = 0, i;

    if (w_named(c, z, &p, &col) != 1) {
        (void)cf_fmt(c->err, c->cap,
                     "--nest is <table>.<column>, and '%s' is not one of them", z);
        return 2;
    }
    if (p->parent != NULL) {
        (void)cf_fmt(c->err, c->cap, "--nest %s: '%s' is in another table already", z,
                     p->rel->name);
        return 2;
    }
    for (i = 0; i < p->rel->nlinks; ++i) {
        if (p->rel->link[i].col == col) {
            link = &p->rel->link[i];
        }
    }
    if (link == NULL) {
        (void)cf_fmt(c->err, c->cap,
                     "--nest %s: the column is no foreign key of its own", z);
        return 2;
    }
    p->parent = w_find(c, link->table, c->w->exact);
    if (p->parent != NULL) {
        p->up = (link->to != NULL) ? w_col_named(p->parent->rel, link->to, c->w->exact)
                                   : p->parent->rel->key;
    }
    if (p->parent == NULL || p->up == W_NONE) {
        (void)cf_fmt(c->err, c->cap, "--nest %s: '%s' is not there to be named", z,
                     link->table);
        return 2;
    }
    p->own            = col;
    p->by_link        = c->w->exact ? CF_FALSE : CF_TRUE;
    p->cell[col].skip = CF_TRUE;
    return 0;
}

/* ------------------------------------------------------------------ *
 * What `convert --to sql` recorded (D-315, D-316)
 * ------------------------------------------------------------------ */

#define W_TABLES "_configforge"
#define W_COLUMNS "_configforge_columns"

static int w_corrupt(const w_ctx* c, const char* table, const char* what) {
    (void)cf_fmt(c->err, c->cap, "%s: " W_TABLES ": '%s': %s", c->w->name, table, what);
    return 2;
}

/* The columns `names` of `p` in its own order. */
static int w_recorded(const w_ctx* c, const w_plan* p, const char* const* names,
                      size_t n, sqlite3_stmt** st) {
    char*  sql = sqlite3_mprintf("SELECT ");
    size_t i;
    int    rc = 0;

    for (i = 0; i < n && sql != NULL; ++i) {
        const size_t col = w_col_named(p->rel, names[i], CF_TRUE);

        if (col == W_NONE) {
            sqlite3_free(sql);
            return w_corrupt(c, p->rel->name, "it has not the columns that are read");
        }
        sql =
            sqlite3_mprintf("%z%s%s", sql, (i == 0u) ? "" : ",", p->rel->col[col].sql);
    }
    if (sql != NULL) {
        sql = sqlite3_mprintf("%z FROM %s", sql, p->rel->sql);
    }
    if (sql == NULL) {
        return w_no_room(c->err, c->cap);
    }
    if (sqlite3_prepare_v2(c->w->db, sql, -1, st, NULL) != SQLITE_OK) {
        rc = w_failed(c);
    }
    sqlite3_free(sql);
    return rc;
}

/* The column's text in the arena, "" for NULL. What is not UTF-8 is no path. */
static const char* w_word(const w_ctx* c, sqlite3_stmt* st, int i) {
    const char* p = (const char*)sqlite3_column_text(st, i);

    return (p != NULL) ? w_kept(c->w->ar, p, strlen(p)) : "";
}

/* A row of _configforge_columns: what the column of the table is. */
static int w_about(w_ctx* c, sqlite3_stmt* st) {
    const char* table = w_word(c, st, 0);
    const char* name  = w_word(c, st, 1);
    const char* path  = w_word(c, st, 2);
    const char* type  = w_word(c, st, 3);
    const char* gap   = w_word(c, st, 5);
    w_plan*     p;
    w_cell*     cell;
    w_gap       absent;
    size_t      col;

    if (table == NULL || name == NULL || path == NULL || type == NULL || gap == NULL) {
        return w_no_room(c->err, c->cap);
    }
    p   = w_find(c, table, CF_TRUE);
    col = (p != NULL) ? w_col_named(p->rel, name, CF_TRUE) : W_NONE;
    if (p == NULL || !p->planned || col == W_NONE) {
        return w_corrupt(c, table, "a column is recorded that is not there");
    }
    absent = (strcmp(gap, "absent") == 0) ? W_IS_ABSENT : W_IS_NULL;
    cell   = &p->cell[col];
    if (cell->n != W_NONE) {
        return w_corrupt(c, table, "a column is recorded twice");
    }
    cell->n   = 0u;
    cell->gap = absent;
    if (sqlite3_column_int(st, 4) != 0) {
        cell->skip = CF_TRUE;
        if (strcmp(name, "_pos") == 0) {
            p->pos = col;
        } else if (strcmp(name, "_parent") == 0) {
            p->own = col;
            p->gap = absent;
        } else {
            /* the key that was made */
        }
        return 0;
    }
    if (!w_type_of(type, &cell->type)) {
        return w_corrupt(c, table, "a column's type is none that is known");
    }
    if (path[0] == '\0') {
        p->scalars = CF_TRUE;
        cell->gap  = W_IS_NULL;
        return 0;
    }
    return w_path(c, path, &cell->at, &cell->n);
}

/* A row of _configforge: what the table is. */
static int w_part(w_ctx* c, sqlite3_stmt* st, const char** parents, const char** keys) {
    const char* name = w_word(c, st, 1);
    const char* path = w_word(c, st, 4);
    w_plan*     p;
    size_t      i;

    if (name == NULL || path == NULL) {
        return w_no_room(c->err, c->cap);
    }
    p = w_find(c, name, CF_TRUE);
    if (p == NULL || p->planned) {
        return w_corrupt(
            c, name, (p == NULL) ? "there is no such table" : "it is recorded twice");
    }
    p->planned = CF_TRUE;
    p->own     = W_NONE;
    for (i = 0; i < p->rel->ncols; ++i) {
        p->cell[i].n = W_NONE;
    }
    i          = (size_t)(p - c->plan);
    parents[i] = (sqlite3_column_type(st, 3) != SQLITE_NULL) ? w_word(c, st, 3) : NULL;
    keys[i]    = w_word(c, st, 5);
    if (keys[i] == NULL ||
        (parents[i] == NULL && sqlite3_column_type(st, 3) != SQLITE_NULL)) {
        return w_no_room(c->err, c->cap);
    }
    if (path[0] == '\0') {
        return w_corrupt(c, name, "it has no place in the document");
    }
    return w_path(c, path, &p->at, &p->n);
}

/* Every table and every column is recorded, and what names another finds it. */
static int w_whole(w_ctx* c, const char* const* parents, const char* const* keys) {
    size_t i, j;

    for (i = 0; i < c->w->n; ++i) {
        w_plan* p = &c->plan[i];

        if (p->done) {
            continue; /* one of the two */
        }
        if (!p->planned) {
            return w_corrupt(c, p->rel->name, "the table is not recorded");
        }
        for (j = 0; j < p->rel->ncols; ++j) {
            if (p->cell[j].n == W_NONE) {
                return w_corrupt(c, p->rel->name, "a column of it is not recorded");
            }
            if (p->scalars && !p->cell[j].skip && p->cell[j].n != 0u) {
                return w_corrupt(c, p->rel->name,
                                 "it is a list of values and of tables");
            }
        }
        if (parents[i] == NULL) {
            continue;
        }
        p->parent = w_find(c, parents[i], CF_TRUE);
        if (p->parent == NULL || !p->parent->planned || p->parent->scalars ||
            p->own == W_NONE) {
            return w_corrupt(c, p->rel->name, "its parent is not there");
        }
        p->up = w_col_named(p->parent->rel, keys[p->parent - c->plan], CF_TRUE);
        if (p->up == W_NONE) {
            return w_corrupt(c, parents[i], "its key is not there");
        }
    }
    return 0;
}

static int w_step(const w_ctx* c, sqlite3_stmt* st, int* rc) {
    const int step = (*rc == 0) ? sqlite3_step(st) : SQLITE_DONE;

    if (step != SQLITE_ROW && step != SQLITE_DONE) {
        *rc = w_failed(c);
    }
    return step == SQLITE_ROW;
}

static int w_nodes(w_ctx* c, w_plan* p);

/* The document of the script. */
static int w_undo(w_ctx* c, w_plan* tables, w_plan* columns) {
    static const char* const about[] = {"version", "name", "shape",
                                        "parent",  "path", "key"};
    static const char* const cols[]  = {"table", "column", "path",
                                        "type",  "made",   "null"};
    const char**             parents =
        (const char**)cf_arena_calloc(c->w->ar, (c->w->n + 1u) * sizeof *parents);
    const char** keys =
        (const char**)cf_arena_calloc(c->w->ar, (c->w->n + 1u) * sizeof *keys);
    sqlite3_stmt* st    = NULL;
    w_plan*       nodes = NULL;
    size_t        n     = 0;
    int           rc;

    if (parents == NULL || keys == NULL) {
        return w_no_room(c->err, c->cap);
    }
    tables->done  = CF_TRUE;
    columns->done = CF_TRUE;
    rc            = w_recorded(c, tables, about, 6u, &st);
    while (w_step(c, st, &rc)) {
        const char* shape = (const char*)sqlite3_column_text(st, 2);

        ++n;
        if (sqlite3_column_type(st, 0) != SQLITE_INTEGER ||
            sqlite3_column_int64(st, 0) != 1) {
            (void)cf_fmt(c->err, c->cap,
                         "%s: " W_TABLES
                         " is of a version that this tool does not know",
                         c->w->name);
            rc = 2;
        } else if (shape != NULL && strcmp(shape, "nodes") == 0) {
            const char* name = w_word(c, st, 1);

            nodes = (name != NULL) ? w_find(c, name, CF_TRUE) : NULL;
            if (nodes == NULL || nodes->done) {
                rc = w_corrupt(c, (name != NULL) ? name : "", "there is no such table");
            }
        } else if (shape != NULL && strcmp(shape, "records") == 0) {
            rc = w_part(c, st, parents, keys);
        } else {
            rc = w_corrupt(c, "shape", "it is none that is known");
        }
    }
    (void)sqlite3_finalize(st);
    st = NULL;
    if (rc == 0 && (n == 0u || (nodes != NULL && (n != 1u || c->w->n != 3u)))) {
        rc = w_corrupt(c, W_TABLES, "it does not record the tables that are there");
    }
    if (rc == 0 && nodes != NULL) {
        return w_nodes(c, nodes);
    }
    if (rc == 0) {
        rc = w_recorded(c, columns, cols, 6u, &st);
    }
    while (w_step(c, st, &rc)) {
        rc = w_about(c, st);
    }
    (void)sqlite3_finalize(st);
    if (rc == 0) {
        rc = w_whole(c, parents, keys);
    }
    return (rc == 0) ? w_tables(c) : rc;
}

/* The nodes that are open, each with the length of its path. */
typedef struct w_open_node {
    cv_node* node;
    size_t   len;
} w_open_node;

typedef struct w_walk {
    w_open_node open[CF_MAX_DEPTH + 1];
    size_t      depth;
    char*       path; /* of the row before */
    char*       work;
    size_t      cap;
} w_walk;

/* The open node that `path` is right below, and what it is called there: NULL, or what
   is wrong. */
static const char* w_below(w_walk* k, const char* path, size_t len, q_seg* seg) {
    const w_open_node* up;
    size_t             n = 0;

    while (k->depth != 0u) {
        up = &k->open[k->depth - 1u];
        if (len > up->len && memcmp(path, k->path, up->len) == 0 &&
            (up->len == 0u || path[up->len] == '.' || path[up->len] == '[')) {
            break;
        }
        --k->depth;
    }
    if (k->depth == 0u) {
        return "the table or the array that it is in is not open above it";
    }
    up = &k->open[k->depth - 1u];
    path += up->len + ((up->len != 0u && path[up->len] == '.') ? 1u : 0u);
    if (q_path_parse(path, seg, 1u, &n, k->work, k->cap) != 0 || n != 1u) {
        return "the table or the array that it is in is not open above it";
    }
    if ((seg->is_index != 0) != (up->node->kind == CVN_ARRAY)) {
        return "a name is for a table's member and a number for an array's";
    }
    if (seg->is_index && seg->index != up->node->count) {
        return "it is not the next of its array";
    }
    return NULL;
}

/* The value of the row, by its type. */
static const char* w_node(w_ctx* c, sqlite3_stmt* st, const char* type, cv_node* in,
                          const q_seg* seg, cv_node** made) {
    w_type      want = W_ANY;
    cf_value    v;
    const char* what = w_value(st, 2, &v);
    const char* text;
    size_t      n;

    if (what != NULL) {
        return what;
    }
    text = (v.type == CF_TYPE_TEXT) ? v.u.t.p : NULL;
    n    = (text != NULL) ? v.u.t.n : 0u;
    if (!w_type_of(type, &want)) {
        return "its type is none that is known";
    }
    if ((want == W_NULL) != (v.type == CF_TYPE_NULL) ||
        (want != W_NULL && !w_typed(&v, want))) {
        return "its value is not of its type";
    }
    c->bytes += (v.type == CF_TYPE_TEXT) ? v.u.t.n : 8u;
    *made = w_add(c->t, in, CVN_VALUE, seg, &v);
    if (*made != NULL && want == W_REAL && text != NULL &&
        !cv_digits(c->t, *made, text, n)) {
        *made = NULL;
    }
    return NULL;
}

static int w_node_row(w_ctx* c, w_walk* k, sqlite3_stmt* st) {
    const char*   path = (const char*)sqlite3_column_text(st, 0);
    const size_t  len  = (size_t)sqlite3_column_bytes(st, 0);
    const char*   type = (const char*)sqlite3_column_text(st, 1);
    const char*   what = NULL;
    const cf_bool table =
        (type != NULL && strcmp(type, "table") == 0) ? CF_TRUE : CF_FALSE;
    const cf_bool array =
        (type != NULL && strcmp(type, "array") == 0) ? CF_TRUE : CF_FALSE;
    cv_node* up   = NULL;
    cv_node* made = NULL;
    q_seg    seg;

    memset(&seg, 0, sizeof seg);
    if (path == NULL || type == NULL) {
        path = "";
        what = "a node has a path and a type";
    } else if (strlen(path) != len || !w_utf8(path, len)) {
        what = "its path is no text";
    } else {
        /* a path */
    }
    if (what == NULL && len >= k->cap) {
        const size_t cap  = 2u * len + 64u;
        char*        grow = (char*)realloc(k->path, cap);

        k->path = (grow != NULL) ? grow : k->path;
        free(k->work);
        k->work = (char*)malloc(cap);
        k->cap  = cap;
        if (grow == NULL || k->work == NULL) {
            return w_no_room(c->err, c->cap);
        }
    }
    if (what == NULL && c->t->root == NULL) {
        what = (len == 0u && table) ? NULL : "the first node is the document, a table";
    } else if (what == NULL) {
        what = w_below(k, path, len, &seg);
        up   = (what == NULL) ? k->open[k->depth - 1u].node : NULL;
        if (up != NULL && !seg.is_index &&
            cv_look(c->t, up, seg.key, seg.keylen) != NULL) {
            what = "it is there twice";
        }
    } else {
        /* wrong already */
    }
    if (what == NULL && (table || array)) {
        if (sqlite3_column_type(st, 2) != SQLITE_NULL) {
            what = "a table or an array has no value";
        } else if (k->depth > CF_MAX_DEPTH) {
            what = "it is deeper than a document is read";
        } else {
            made = w_add(c->t, up, table ? CVN_TABLE : CVN_ARRAY,
                         (up == NULL || seg.is_index) ? NULL : &seg, NULL);
            k->open[k->depth].node  = made;
            k->open[k->depth++].len = len;
        }
    } else if (what == NULL) {
        what = w_node(c, st, type, up, seg.is_index ? NULL : &seg, &made);
    } else {
        /* wrong already */
    }
    if (what != NULL) {
        (void)cf_fmt(c->err, c->cap, "%s: the node '%s': %s", c->w->name, path, what);
        return 2;
    }
    if (made == NULL) {
        return w_full(c);
    }
    memcpy(k->path, path, len);
    return 0;
}

static int w_nodes(w_ctx* c, w_plan* p) {
    static const char* const cols[] = {"path", "type", "value"};
    const size_t             seq    = w_col_named(p->rel, "seq", CF_TRUE);
    w_rel                    in_order;
    w_plan                   q  = *p;
    sqlite3_stmt*            st = NULL;
    char*                    sql;
    w_walk*                  k = (w_walk*)calloc(1u, sizeof *k);
    int                      rc;

    if (seq != W_NONE && p->rel->ncols != 4u) {
        free(k);
        return w_corrupt(c, p->rel->name, "a column of it is not recorded");
    }
    if (seq == W_NONE) {
        free(k);
        return w_corrupt(c, p->rel->name, "it has not the columns that are read");
    }
    in_order     = *p->rel;
    q.rel        = &in_order;
    sql          = sqlite3_mprintf("%s ORDER BY %s", p->rel->sql, p->rel->col[seq].sql);
    in_order.sql = sql;
    rc           = (k != NULL && sql != NULL) ? w_recorded(c, &q, cols, 3u, &st)
                                              : w_no_room(c->err, c->cap);
    sqlite3_free(sql);
    c->t->root = NULL;
    while (w_step(c, st, &rc)) {
        if (++c->rows > c->w->lim->source_rows) {
            (void)cf_fmt(c->err, c->cap,
                         "%s: more than %zu rows, the limit of a source", c->w->name,
                         (size_t)c->w->lim->source_rows);
            rc = 2;
        } else {
            rc = w_node_row(c, k, st);
        }
        if (rc == 0 && c->bytes > c->w->lim->table_bytes) {
            (void)cf_fmt(c->err, c->cap,
                         "%s: more than %zu bytes, the limit of a source", c->w->name,
                         c->w->lim->table_bytes);
            rc = 2;
        }
    }
    (void)sqlite3_finalize(st);
    if (rc == 0 && c->t->root == NULL) {
        rc = w_corrupt(c, p->rel->name, "there is no node in it");
    }
    if (k != NULL) {
        free(k->path);
        free(k->work);
    }
    free(k);
    return rc;
}

/* ------------------------------------------------------------------ *
 * The document
 * ------------------------------------------------------------------ */

int w_tree(w_db* w, const char* const* nest, size_t nnest, cv_tree* t, char* err,
           size_t cap) {
    w_ctx   c;
    w_plan* tables;
    w_plan* columns;
    size_t  i, j;
    int     rc = 0;

    memset(&c, 0, sizeof c);
    c.w    = w;
    c.t    = t;
    c.err  = err;
    c.cap  = cap;
    c.plan = (w_plan*)cf_arena_calloc(w->ar, (w->n + 1u) * sizeof *c.plan);
    if (c.plan == NULL || !cv_empty_tree(t, w->ar, w->name)) {
        return w_no_room(err, cap);
    }
    for (i = 0; i < w->n; ++i) {
        w_plan* p = &c.plan[i];

        p->rel = &w->rel[i];
        p->pos = W_NONE;
        p->cell =
            (w_cell*)cf_arena_calloc(w->ar, (p->rel->ncols + 1u) * sizeof *p->cell);
        if (p->cell == NULL) {
            return w_no_room(err, cap);
        }
        for (j = 0; j <= p->rel->ncols; ++j) {
            const char* name =
                (j == p->rel->ncols) ? p->rel->name : p->rel->col[j].name;

            if (!w_utf8(name, strlen(name))) {
                (void)cf_fmt(err, cap, "%s: the name '%s' is not UTF-8", w->name, name);
                return 2;
            }
        }
    }
    if (cv_member(t, CVN_TABLE, NULL, 0u, NULL) == NULL) {
        return w_full(&c);
    }
    tables  = w_find(&c, W_TABLES, CF_TRUE);
    columns = w_find(&c, W_COLUMNS, CF_TRUE);
    if ((tables == NULL) != (columns == NULL)) {
        rc = w_corrupt(&c, (tables == NULL) ? W_TABLES : W_COLUMNS,
                       "the one of the two is there without the other");
    } else if (tables != NULL && nnest != 0u) {
        (void)cf_fmt(err, cap, "--nest: %s records what is in what itself", w->name);
        rc = 2;
    } else if (tables != NULL) {
        rc = w_undo(&c, tables, columns);
    } else {
        rc = w_flat(&c);
        for (i = 0; i < nnest && rc == 0; ++i) {
            rc = w_nest(&c, nest[i]);
        }
        if (rc == 0) {
            rc = w_tables(&c);
        }
    }
    for (i = 0; i < w->n; ++i) {
        free(c.plan[i].place);
    }
    return rc;
}
