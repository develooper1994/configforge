/*
 * sql_records.c - a document's lists of tables as related tables of SQL (Q-3, D-316).
 * Two passes over the tree: the first finds the tables, their columns and the types of
 * those, and refuses what would not come back; the second writes the rows. C89.
 *
 * A record's members are matched to the columns through a tree of their own, the
 * outline, where the member after the last one matched is tried first: records that
 * are alike cost a comparison a member.
 */

#include "sql_out.h"

#include "../node_path.h"

#include <stdlib.h>
#include <float.h>
#include <string.h>

enum { SR_INT = 1, SR_REAL = 2, SR_BOOL = 4, SR_TEXT = 8 };

#define SR_NODES "; --shape nodes holds it"

struct sr_table;

/* A member that some record of a table has, or a table inside such a record. */
typedef struct sr_member {
    struct sr_member* parent;
    struct sr_member* first;
    struct sr_member* last;
    struct sr_member* next;
    struct sr_member* chain; /* of its slot */
    struct sr_member* hint;  /* of its members, the one to be tried first */
    const char*       name;
    size_t            nlen;
    const char*       path; /* in the record: a column's name */
    size_t            plen;
    struct sr_table*  child;  /* of a list */
    const cv_node*    seen;   /* the first of them */
    const cv_node*    null;   /* the first that is null, or an empty list */
    size_t            count;  /* the records that have it */
    size_t            column; /* a scalar's place */
    unsigned          types;  /* SR_* */
    int               kind;   /* a cv_nkind */
    cf_bool           unique; /* a reference names it */
} sr_member;

typedef struct sr_row {
    const cv_node* node;
    const cv_node* key;    /* the user's; NULL: the row's place from 1 */
    size_t         parent; /* the place of the row that holds the list */
} sr_row;

typedef struct sr_table {
    struct sr_table* next;
    struct sr_table* parent;
    const char*      name;
    size_t           nlen;
    const char* path; /* of a list at the top in the document, else in the record */
    size_t      plen;
    sr_row*     rows;
    size_t      n;
    size_t      cap;
    sr_member   outline;
    sr_member** columns;
    size_t      ncolumns;
    size_t      ccap;
    sr_member*  key;    /* NULL: _id is made */
    sr_member*  within; /* the list's place in the parent's records */
    cf_bool     scalars;
} sr_table;

typedef struct sr_ref {
    sr_table*  from;
    sr_member* column;
    sr_table*  to;
    sr_member* key;
} sr_ref;

typedef struct sr_ctx {
    cf_arena*   ar;
    cf_error*   err;
    sq_dialect  dialect;
    sr_table*   first;
    sr_table*   last;
    sr_member** slots;
    size_t      nslots;
    size_t      members;
    size_t      seed;
    sr_ref*     refs;
    size_t      nrefs;
    int         rc; /* 1 with `err` set, 2 without memory */
} sr_ctx;

/* ------------------------------------------------------------------ *
 * What is refused
 * ------------------------------------------------------------------ */

static cf_bool sr_nomem(sr_ctx* c) {
    c->rc = 2;
    return CF_FALSE;
}

static void sr_path_of(cf_sink* s, const cv_node* n) {
    q_seg seg;

    if (n->parent == NULL) {
        return;
    }
    sr_path_of(s, n->parent);
    memset(&seg, 0, sizeof seg);
    seg.is_index = (n->parent->kind == CVN_ARRAY) ? 1 : 0;
    seg.index    = n->pos;
    seg.key      = (n->name != NULL) ? n->name : "";
    seg.keylen   = n->nlen;
    q_path_put(s, s->len, &seg);
}

/* `<path>: <what><more>` */
static cf_bool sr_refuse(sr_ctx* c, const cv_node* n, const char* what,
                         const char* more) {
    char    path[256];
    cf_sink s;

    cf_sink_init(&s, path, sizeof path);
    sr_path_of(&s, n);
    cf_sink_terminate(&s);
    (void)cf_error_set(c->err, CF_E_SOURCE, NULL, NULL, "%s: %s%s",
                       (path[0] != '\0') ? path : "the document", what, more);
    c->rc = 1;
    return CF_FALSE;
}

static cf_bool sr_refuse_name(sr_ctx* c, const char* name, size_t n, const char* what) {
    (void)cf_error_set(c->err, CF_E_SOURCE, NULL, NULL, "'%S': %s", name, n, what);
    c->rc = 1;
    return CF_FALSE;
}

/* ------------------------------------------------------------------ *
 * The outline
 * ------------------------------------------------------------------ */

static size_t sr_hash(const sr_ctx* c, const sr_member* in, const char* p, size_t n) {
    /* Of 32 bits in a word of 64, so that no product is more than the word holds. */
    const cf_u64 low = (cf_u64)0xFFFFFFFFu;
    cf_u64       h   = (cf_u64)(c->seed ^ ((size_t)in >> 4));
    size_t       i;

    h = (h ^ (h >> 32)) & low;
    for (i = 0; i < n; ++i) {
        h = ((h ^ (cf_u64)(unsigned char)p[i]) * (cf_u64)16777619u) & low;
        h ^= h >> 15;
    }
    return (size_t)h;
}

static cf_bool sr_slots(sr_ctx* c) {
    const size_t n    = (c->nslots == 0u) ? 64u : c->nslots * 2u;
    sr_member**  made = (sr_member**)cf_arena_calloc(c->ar, n * sizeof *made);
    size_t       i;

    if (made == NULL) {
        return sr_nomem(c);
    }
    for (i = 0; i < c->nslots; ++i) {
        sr_member* m = c->slots[i];

        while (m != NULL) {
            sr_member*   after = m->chain;
            const size_t at    = sr_hash(c, m->parent, m->name, m->nlen) & (n - 1u);

            m->chain = made[at];
            made[at] = m;
            m        = after;
        }
    }
    c->slots  = made;
    c->nslots = n;
    return CF_TRUE;
}

/* `text` after `base` in the arena, joined as the paths are. */
static const char* sr_joined(sr_ctx* c, const char* base, size_t blen, const q_seg* seg,
                             size_t* len) {
    cf_sink s;
    char*   p;

    cf_sink_init(&s, NULL, 0);
    q_path_put(&s, blen, seg);
    p = (char*)cf_arena_alloc(c->ar, blen + s.len + 1u);
    if (p == NULL) {
        (void)sr_nomem(c);
        return NULL;
    }
    if (blen != 0u) {
        memcpy(p, base, blen);
    }
    cf_sink_init(&s, p + blen, s.len + 1u);
    q_path_put(&s, blen, seg);
    cf_sink_terminate(&s);
    *len = blen + s.len;
    return p;
}

static sr_member* sr_find(const sr_ctx* c, sr_member* in, const cv_node* n) {
    sr_member* m = in->hint;

    if (m == NULL || m->nlen != n->nlen || memcmp(m->name, n->name, n->nlen) != 0) {
        m = (c->nslots == 0u)
                ? NULL
                : c->slots[sr_hash(c, in, n->name, n->nlen) & (c->nslots - 1u)];
        while (m != NULL && (m->parent != in || m->nlen != n->nlen ||
                             memcmp(m->name, n->name, n->nlen) != 0)) {
            m = m->chain;
        }
    }
    if (m != NULL) {
        in->hint = m->next;
    }
    return m;
}

/* The place of `n`, a member of a record of `t` or of a table in one. */
static sr_member* sr_place(sr_ctx* c, sr_table* t, sr_member* in, const cv_node* n) {
    sr_member* m = sr_find(c, in, n);
    q_seg      seg;
    size_t     at;

    if (m != NULL) {
        if (m->kind != (int)n->kind) {
            (void)sr_refuse(c, n, "is not of one kind in every record", SR_NODES);
            return NULL;
        }
        return m;
    }
    if (c->members >= c->nslots && !sr_slots(c)) {
        return NULL;
    }
    m = (sr_member*)cf_arena_calloc(c->ar, sizeof *m);
    if (m == NULL) {
        (void)sr_nomem(c);
        return NULL;
    }
    memset(&seg, 0, sizeof seg);
    seg.key    = n->name;
    seg.keylen = n->nlen;
    m->parent  = in;
    m->name    = n->name;
    m->nlen    = n->nlen;
    m->kind    = (int)n->kind;
    m->seen    = n;
    m->path    = sr_joined(c, in->path, in->plen, &seg, &m->plen);
    if (m->path == NULL) {
        return NULL;
    }
    at           = sr_hash(c, in, n->name, n->nlen) & (c->nslots - 1u);
    m->chain     = c->slots[at];
    c->slots[at] = m;
    ++c->members;
    if (in->last != NULL) {
        in->last->next = m;
    } else {
        in->first = m;
    }
    in->last = m;
    if (n->kind == CVN_VALUE) {
        if (t->ncolumns == t->ccap) {
            const size_t cap = (t->ccap == 0u) ? 16u : t->ccap * 2u;
            sr_member**  grow =
                (sr_member**)realloc((void*)t->columns, cap * sizeof *grow);

            if (grow == NULL) {
                (void)sr_nomem(c);
                return NULL;
            }
            t->columns = grow;
            t->ccap    = cap;
        }
        m->column                 = t->ncolumns;
        t->columns[t->ncolumns++] = m;
    }
    return m;
}

/* ------------------------------------------------------------------ *
 * The first pass
 * ------------------------------------------------------------------ */

static cf_bool sr_value(sr_ctx* c, sr_member* m, const cv_node* n) {
    static const char* const mixed =
        "is not of one type in every record: a column has one";
    unsigned type = 0u;

    ++m->count;
    if (n->digits != NULL) {
        return sr_refuse(c, n, "a number of more digits than a column's type holds",
                         SR_NODES);
    }
    switch (n->value.type) {
    case CF_TYPE_NULL:
        m->null = (m->null != NULL) ? m->null : n;
        return CF_TRUE;
    case CF_TYPE_BOOL:
        type = SR_BOOL;
        break;
    case CF_TYPE_INT:
        type = SR_INT;
        break;
    case CF_TYPE_REAL:
        type = SR_REAL;
#if CF_WITH_REAL
        if (sq_nan(n->value.u.r)) {
            return sr_refuse(c, n, "a NaN, which SQL cannot hold", "");
        }
        if (c->dialect == SQ_SQLITE && n->value.u.r == 0.0 &&
            1.0 / n->value.u.r < 0.0) {
            return sr_refuse(c, n, "-0.0, whose sign a column of SQLite loses",
                             SR_NODES);
        }
#endif
        break;
    case CF_TYPE_TEXT:
        type = SR_TEXT;
        if (n->value.u.t.n != 0u &&
            memchr(n->value.u.t.p, '\0', n->value.u.t.n) != NULL) {
            return sr_refuse(c, n, "text with a NUL byte, which SQL cannot hold", "");
        }
        break;
    }
    if (m->types != 0u && m->types != type) {
        return sr_refuse(c, n, mixed, SR_NODES);
    }
    m->types = type;
    return CF_TRUE;
}

static sr_table* sr_table_new(sr_ctx* c) {
    sr_table* t = (sr_table*)cf_arena_calloc(c->ar, sizeof *t);

    if (t == NULL) {
        (void)sr_nomem(c);
        return NULL;
    }
    t->outline.kind = (int)CVN_TABLE;
    if (c->last != NULL) {
        c->last->next = t;
    } else {
        c->first = t;
    }
    c->last = t;
    return t;
}

static cf_bool sr_list(sr_ctx* c, sr_table* t, const cv_node* list, size_t parent);

/* The members of `n`, a record of `t` or a table in one. */
static cf_bool sr_record(sr_ctx* c, sr_table* t, sr_member* in, const cv_node* n,
                         size_t row) {
    const cv_node* k;

    if (n->first == NULL) {
        return sr_refuse(c, n, "a table with nothing in it would leave no trace",
                         SR_NODES);
    }
    in->hint = in->first;
    for (k = n->first; k != NULL; k = k->next) {
        sr_member* m = sr_place(c, t, in, k);

        if (m == NULL) {
            return CF_FALSE;
        }
        if (k->kind == CVN_VALUE) {
            if (!sr_value(c, m, k)) {
                return CF_FALSE;
            }
            continue;
        }
        ++m->count;
        if (k->kind == CVN_TABLE) {
            if (!sr_record(c, t, m, k, row)) {
                return CF_FALSE;
            }
            continue;
        }
        if (m->child == NULL) {
            char* name;

            m->child = sr_table_new(c);
            if (m->child == NULL) {
                return CF_FALSE;
            }
            /* The table's name, then the path in the record: both are paths. */
            m->child->parent = t;
            m->child->within = m;
            m->child->path   = m->path;
            m->child->plen   = m->plen;
            name             = (char*)cf_arena_alloc(c->ar, t->nlen + m->plen + 2u);
            if (name == NULL) {
                return sr_nomem(c);
            }
            memcpy(name, t->name, t->nlen);
            name[t->nlen] = '.';
            memcpy(name + t->nlen + 1u, m->path, m->plen + 1u);
            m->child->name = name;
            m->child->nlen = t->nlen + m->plen + 1u;
        }
        if (k->first == NULL) {
            m->null = (m->null != NULL) ? m->null : k;
        } else if (!sr_list(c, m->child, k, row)) {
            return CF_FALSE;
        } else {
            /* its rows are in the child */
        }
    }
    return CF_TRUE;
}

/* The place of `t`'s next row, or NULL: there is no memory for it. */
static sr_row* sr_row_next(sr_ctx* c, sr_table* t) {
    if (t->n >= t->cap) {
        const size_t cap  = (t->cap == 0u) ? 16u : t->cap * 2u;
        sr_row*      grow = (sr_row*)realloc(t->rows, cap * sizeof *grow);

        if (grow == NULL) {
            (void)sr_nomem(c);
            return NULL;
        }
        t->rows = grow;
        t->cap  = cap;
    }
    return &t->rows[t->n];
}

/* The elements of `list` as rows of `t`, held by the row `parent`. */
static cf_bool sr_list(sr_ctx* c, sr_table* t, const cv_node* list, size_t parent) {
    const cv_node* k;

    for (k = list->first; k != NULL; k = k->next) {
        const cf_bool scalar = (k->kind == CVN_VALUE) ? CF_TRUE : CF_FALSE;
        sr_row*       row;

        if (k->kind == CVN_ARRAY) {
            return sr_refuse(c, k, "a list in a list is no table", SR_NODES);
        }
        if (t->n == 0u) {
            t->scalars = scalar;
        } else if (t->scalars != scalar) {
            return sr_refuse(c, k, "is not of one kind in every place of the list",
                             SR_NODES);
        } else {
            /* as the others */
        }
        row = sr_row_next(c, t);
        if (row == NULL) {
            return CF_FALSE;
        }
        row->node   = k;
        row->key    = NULL;
        row->parent = parent;
        ++t->n;
        if (scalar ? !sr_value(c, &t->outline, k)
                   : !sr_record(c, t, &t->outline, k, t->n - 1u)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* A list at the top each, called by its key, or `table` for the only one. */
static cf_bool sr_top(sr_ctx* c, const cv_node* root, const char* table) {
    const cv_node* k;

    if (root->first == NULL) {
        return sr_refuse(c, root, "there is no list of tables in it", SR_NODES);
    }
    if (table != NULL && root->first->next != NULL) {
        return sr_refuse(c, root,
                         "--table names the one list there is, and here are more", "");
    }
    for (k = root->first; k != NULL; k = k->next) {
        sr_table* t;
        q_seg     seg;

        if (k->kind != CVN_ARRAY || k->first == NULL || k->first->kind != CVN_TABLE) {
            return sr_refuse(c, k, "is not a list of tables", SR_NODES);
        }
        t = sr_table_new(c);
        if (t == NULL) {
            return CF_FALSE;
        }
        memset(&seg, 0, sizeof seg);
        seg.key    = k->name;
        seg.keylen = k->nlen;
        t->path    = sr_joined(c, NULL, 0u, &seg, &t->plen);
        if (t->path == NULL) {
            return CF_FALSE;
        }
        t->name = (table != NULL) ? table : t->path;
        t->nlen = (table != NULL) ? strlen(table) : t->plen;
        if (!sr_list(c, t, k, 0u)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * Names, keys and references
 * ------------------------------------------------------------------ */

typedef struct sr_name {
    const char* p;
    size_t      n;
} sr_name;

static int sr_low(char ch) {
    return (ch >= 'A' && ch <= 'Z') ? ch - 'A' + 'a' : (int)(unsigned char)ch;
}

static int sr_name_order(const void* a, const void* b) {
    const sr_name* x = (const sr_name*)a;
    const sr_name* y = (const sr_name*)b;
    size_t         i;

    for (i = 0; i < x->n && i < y->n; ++i) {
        const int d = sr_low(x->p[i]) - sr_low(y->p[i]);

        if (d != 0) {
            return d;
        }
    }
    return (x->n > y->n) ? 1 : ((x->n < y->n) ? -1 : 0);
}

/* Whether the dialect takes names that differ in the case of ASCII letters for one. */
static cf_bool sr_folds(const sr_ctx* c) {
    return (c->dialect != SQ_POSTGRES) ? CF_TRUE : CF_FALSE;
}

/* `names`, no two of which are the same, are also not in the database's eyes. */
static cf_bool sr_apart(sr_ctx* c, sr_name* names, size_t n) {
    size_t i;

    if (!sr_folds(c) || n < 2u) {
        return CF_TRUE;
    }
    qsort(names, n, sizeof *names, sr_name_order);
    for (i = 1; i < n; ++i) {
        if (sr_name_order(&names[i - 1u], &names[i]) == 0) {
            return sr_refuse_name(c, names[i].p, names[i].n,
                                  (c->dialect == SQ_SQLITE)
                                      ? "another name differs from it in case alone, "
                                        "and SQLite takes the two for one" SR_NODES
                                      : "another name differs from it in case alone, "
                                        "and DuckDB takes the two for one" SR_NODES);
        }
    }
    return CF_TRUE;
}

static cf_bool sr_reserved(const sr_ctx* c, const char* p, size_t n) {
    static const char* const made[] = {"_id", "_pos", "_parent"};
    sr_name                  a, b;
    size_t                   i;

    a.p = p;
    a.n = n;
    for (i = 0; i < sizeof made / sizeof made[0]; ++i) {
        b.p = made[i];
        b.n = strlen(made[i]);
        if (sr_folds(c) ? sr_name_order(&a, &b) == 0
                        : (a.n == b.n && memcmp(a.p, b.p, a.n) == 0)) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

/* The columns that every table of PostgreSQL has already, whatever the quotes. */
static cf_bool sr_system(const char* p, size_t n) {
    static const char* const its[] = {"ctid", "xmin", "cmin",
                                      "xmax", "cmax", "tableoid"};
    size_t                   i;

    for (i = 0; i < sizeof its / sizeof its[0]; ++i) {
        if (strlen(its[i]) == n && memcmp(its[i], p, n) == 0) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

static cf_bool sr_names(sr_ctx* c) {
    const size_t most  = (c->dialect == SQ_SQLITE) ? 1990u : 1590u;
    size_t       count = 0, room;
    sr_table*    t;
    sr_name*     names;
    cf_bool      ok = CF_TRUE;
    size_t       i;

    room = 0;
    for (t = c->first; t != NULL; t = t->next) {
        ++count;
        room = (t->ncolumns > room) ? t->ncolumns : room;
        if (t->ncolumns > most) {
            return sr_refuse_name(c, t->name, t->nlen,
                                  "it has more columns than a table can" SR_NODES);
        }
        if (sq_table_ok(t->name, t->nlen, c->dialect, c->err) != 0) {
            c->rc = 1;
            return CF_FALSE;
        }
    }
    names = (sr_name*)malloc((((room > count) ? room : count) + 1u) * sizeof *names);
    if (names == NULL) {
        return sr_nomem(c);
    }
    i = 0;
    for (t = c->first; t != NULL; t = t->next) {
        names[i].p = t->name;
        names[i].n = t->nlen;
        ++i;
    }
    ok = sr_apart(c, names, count);
    for (t = c->first; t != NULL && ok; t = t->next) {
        for (i = 0; i < t->ncolumns && ok; ++i) {
            const sr_member* m = t->columns[i];

            names[i].p = m->path;
            names[i].n = m->plen;
            if (sr_reserved(c, m->path, m->plen)) {
                ok = sr_refuse(c, m->seen, "_id, _pos and _parent are the script's own",
                               SR_NODES);
            } else if (c->dialect == SQ_POSTGRES && m->plen > 63u) {
                ok = sr_refuse(c, m->seen, "PostgreSQL cuts a name at 63 bytes",
                               SR_NODES);
            } else if (c->dialect == SQ_POSTGRES && sr_system(m->path, m->plen)) {
                ok = sr_refuse(c, m->seen, "a column of PostgreSQL's own has that name",
                               SR_NODES);
            } else {
                /* a name for a column */
            }
        }
        ok = ok && sr_apart(c, names, t->ncolumns);
    }
    free(names);
    return ok;
}

/* A NULL is one thing in a column: a null, or no value. */
static cf_bool sr_nulls(sr_ctx* c, const sr_member* in, size_t rows) {
    const sr_member* m;

    for (m = in->first; m != NULL; m = m->next) {
        if (m->null != NULL && m->count != rows) {
            return sr_refuse(
                c, m->null,
                (m->kind == (int)CVN_VALUE)
                    ? "is null, and other records do not have it: a column's "
                      "NULL is one of the two"
                    : "is an empty list, and other records have none: no row "
                      "is one of the two",
                SR_NODES);
        }
        if (m->kind == (int)CVN_TABLE && !sr_nulls(c, m, rows)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The value of `m` in the record `n`, or NULL. */
static const cv_node* sr_cell(const sr_member* m, const cv_node* n) {
    const cv_node* in = n;
    const cv_node* k;

    if (m->parent == NULL) {
        return n;
    }
    if (m->parent->parent != NULL) {
        in = sr_cell(m->parent, n);
    }
    for (k = (in != NULL) ? in->first : NULL; k != NULL; k = k->next) {
        if (k->nlen == m->nlen && memcmp(k->name, m->name, m->nlen) == 0) {
            return k;
        }
    }
    return NULL;
}

static int sr_order(const void* a, const void* b) {
    const cf_value* x = &(*(const cv_node* const*)a)->value;
    const cf_value* y = &(*(const cv_node* const*)b)->value;
    size_t          n;
    int             d;

    if (x->type == CF_TYPE_INT) {
        return (x->u.i > y->u.i) ? 1 : ((x->u.i < y->u.i) ? -1 : 0);
    }
    n = (x->u.t.n < y->u.t.n) ? x->u.t.n : y->u.t.n;
    d = (n != 0u) ? memcmp(x->u.t.p, y->u.t.p, n) : 0;
    return (d != 0) ? d
                    : ((x->u.t.n > y->u.t.n) ? 1 : ((x->u.t.n < y->u.t.n) ? -1 : 0));
}

/* The values of `m`, a column that can be a key, in order and different; `*out` is the
   caller's to free. */
static cf_bool sr_distinct(sr_ctx* c, const sr_table* t, const sr_member* m,
                           cf_bool whole, const cv_node*** out, size_t* count) {
    const cv_node** v = (const cv_node**)malloc((t->n + 1u) * sizeof *v);
    size_t          i, n = 0;

    *out   = v;
    *count = 0;
    if (v == NULL) {
        return sr_nomem(c);
    }
    for (i = 0; i < t->n; ++i) {
        const cv_node* k = sr_cell(m, t->rows[i].node);

        if (k == NULL || k->value.type == CF_TYPE_NULL) {
            if (whole) {
                return sr_refuse(c, (k != NULL) ? k : t->rows[i].node,
                                 "a key is not null and in every record", "");
            }
            continue;
        }
        v[n++] = k;
    }
    if (n > 1u) {
        qsort((void*)v, n, sizeof *v, sr_order);
    }
    for (i = 1; i < n; ++i) {
        if (sr_order((const void*)&v[i - 1u], (const void*)&v[i]) == 0) {
            const cv_node* k =
                (v[i]->line > v[i - 1u]->line || v[i]->id > v[i - 1u]->id) ? v[i]
                                                                           : v[i - 1u];

            return sr_refuse(
                c, k, "another record has this value, and a key is one's own", "");
        }
    }
    *count = n;
    return CF_TRUE;
}

/* The table and the column that `p`, all of it, names as `<table><by><column>`. How
   many readings there are. */
static int sr_named(sr_ctx* c, const char* p, size_t n, char by, sr_table** table,
                    sr_member** column) {
    sr_table* t;
    int       found = 0;
    size_t    i;

    for (t = c->first; t != NULL; t = t->next) {
        if (n <= t->nlen || memcmp(p, t->name, t->nlen) != 0 || p[t->nlen] != by) {
            continue;
        }
        if (t->scalars && n - t->nlen - 1u == 5u &&
            memcmp(p + t->nlen + 1u, "value", 5u) == 0) {
            *table  = t;
            *column = &t->outline;
            ++found;
        }
        for (i = 0; i < t->ncolumns; ++i) {
            sr_member* m = t->columns[i];

            if (m->plen == n - t->nlen - 1u &&
                memcmp(p + t->nlen + 1u, m->path, m->plen) == 0) {
                *table  = t;
                *column = m;
                ++found;
            }
        }
    }
    return found;
}

static cf_bool sr_keys(sr_ctx* c, const sq_records* how) {
    size_t i, r;

    for (i = 0; i < how->nkeys; ++i) {
        const char*     z = how->keys[i];
        sr_table*       t = NULL;
        sr_member*      m = NULL;
        const cv_node** v = NULL;
        size_t          n = 0;
        cf_bool         ok;

        if (sr_named(c, z, strlen(z), '=', &t, &m) != 1) {
            return sr_refuse_name(c, z, strlen(z),
                                  "--key is <table>=<column>, and there is no such");
        }
        if (t->key != NULL) {
            return sr_refuse_name(c, z, strlen(z), "the table has a key already");
        }
        if (m->types != SR_INT && m->types != SR_TEXT) {
            return sr_refuse_name(c, z, strlen(z), "a key is an integer or a text");
        }
        ok = sr_distinct(c, t, m, CF_TRUE, &v, &n);
        free((void*)v);
        if (!ok) {
            return CF_FALSE;
        }
        t->key = m;
        for (r = 0; r < t->n; ++r) {
            t->rows[r].key = sr_cell(m, t->rows[r].node);
        }
    }
    return CF_TRUE;
}

/* `ref`'s values are all among those of the column it points to. */
static cf_bool sr_points(sr_ctx* c, const sr_ref* ref) {
    const cv_node** v  = NULL;
    size_t          n  = 0, i;
    cf_bool         ok = sr_distinct(c, ref->to, ref->key, CF_FALSE, &v, &n);

    for (i = 0; i < ref->from->n && ok; ++i) {
        const cv_node* k = sr_cell(ref->column, ref->from->rows[i].node);

        if (k != NULL && k->value.type != CF_TYPE_NULL &&
            (n == 0u || bsearch((const void*)&k, (const void*)v, n, sizeof *v,
                                sr_order) == NULL)) {
            ok = sr_refuse(c, k, "no record has the value it refers to", "");
        }
    }
    free((void*)v);
    return ok;
}

static cf_bool sr_refs(sr_ctx* c, const sq_records* how) {
    size_t i;

    if (how->nrefs == 0u) {
        return CF_TRUE;
    }
    c->refs = (sr_ref*)cf_arena_calloc(c->ar, how->nrefs * sizeof *c->refs);
    if (c->refs == NULL) {
        return sr_nomem(c);
    }
    for (i = 0; i < how->nrefs; ++i) {
        const char* z     = how->refs[i];
        size_t      n     = strlen(z);
        const char* eq    = strchr(z, '=');
        sr_ref*     ref   = &c->refs[c->nrefs];
        int         found = 0;

        /* A name can hold '=' too: every one is tried. */
        for (; eq != NULL; eq = strchr(eq + 1, '=')) {
            sr_ref    one;
            const int ways =
                sr_named(c, z, (size_t)(eq - z), '.', &one.from, &one.column) *
                sr_named(c, eq + 1, n - (size_t)(eq - z) - 1u, '.', &one.to, &one.key);

            found += ways;
            if (ways != 0) {
                *ref = one;
            }
        }
        if (found != 1) {
            return sr_refuse_name(
                c, z, n,
                (found == 0)
                    ? "--ref is <table>.<column>=<table>.<column>, and there is no such"
                    : "it can be read in more ways than one");
        }
        if ((ref->key->types != SR_INT && ref->key->types != SR_TEXT) ||
            ref->key->types != ref->column->types) {
            return sr_refuse_name(c, z, n,
                                  "the two are not both integers or both texts");
        }
        if (!sr_points(c, ref)) {
            return CF_FALSE;
        }
        ref->key->unique = CF_TRUE;
        ++c->nrefs;
    }
    return CF_TRUE;
}

/* ------------------------------------------------------------------ *
 * The second pass
 * ------------------------------------------------------------------ */

static const char* sr_type(const sr_ctx* c, const sr_member* m) {
    const cf_bool lite = (c->dialect == SQ_SQLITE) ? CF_TRUE : CF_FALSE;

    return (m->types == SR_INT)    ? "BIGINT"
           : (m->types == SR_REAL) ? (lite ? "REAL" : "DOUBLE PRECISION")
           : (m->types == SR_BOOL) ? "BOOLEAN"
                                   : "TEXT";
}

static const char* sr_type_name(const sr_member* m) {
    return (m->types == SR_INT)    ? "int"
           : (m->types == SR_REAL) ? "real"
           : (m->types == SR_BOOL) ? "bool"
           : (m->types == SR_TEXT) ? "string"
                                   : "null";
}

/* The name of `t`'s column `m`: a list of scalars has the one, `value`. */
static const char* sr_label(const sr_table* t, const sr_member* m, size_t* n) {
    *n = (m == &t->outline) ? 5u : m->plen;
    return (m == &t->outline) ? "value" : m->path;
}

static const char* sr_key_name(const sr_table* t, size_t* n) {
    if (t->key == NULL) {
        *n = 3u;
        return "_id";
    }
    return sr_label(t, t->key, n);
}

static void sr_reference(sq_out* o, const char* table, size_t n, const char* column,
                         size_t cn) {
    sq_puts(o, " REFERENCES ");
    sq_name(o, table, n);
    sq_puts(o, " (");
    sq_name(o, column, cn);
    sq_puts(o, ")");
}

static void sr_column(const sr_ctx* c, sq_out* o, const sr_table* t,
                      const sr_member* m) {
    size_t      i, n = 0;
    const char* name = sr_label(t, m, &n);

    sq_puts(o, ", ");
    sq_name(o, name, n);
    sq_puts(o, " ");
    sq_puts(o, sr_type(c, m));
    if (m == t->key) {
        sq_puts(o, " NOT NULL PRIMARY KEY");
    } else if (m->unique) {
        sq_puts(o, " UNIQUE");
    } else {
        /* any value */
    }
    for (i = 0; i < c->nrefs && c->dialect == SQ_SQLITE; ++i) {
        const sr_ref* r = &c->refs[i];

        if (r->column == m) {
            name = sr_label(r->to, r->key, &n);
            sr_reference(o, r->to->name, r->to->nlen, name, n);
            sq_puts(o, " DEFERRABLE INITIALLY DEFERRED");
        }
    }
}

static void sr_create(const sr_ctx* c, sq_out* o, const sr_table* t) {
    size_t i, n = 0;

    sq_table(o, t->name, t->nlen);
    sq_puts(o, " (");
    if (t->key == NULL) {
        sq_puts(o, (c->dialect == SQ_SQLITE) ? "\"_id\" INTEGER PRIMARY KEY, "
                                             : "\"_id\" BIGINT PRIMARY KEY, ");
    }
    if (t->parent != NULL) {
        const char* key = sr_key_name(t->parent, &n);

        sq_puts(o, "\"_parent\" ");
        sq_puts(o, (t->parent->key != NULL) ? sr_type(c, t->parent->key) : "BIGINT");
        sq_puts(o, " NOT NULL");
        sr_reference(o, t->parent->name, t->parent->nlen, key, n);
        sq_puts(o, ", ");
    }
    sq_puts(o, "\"_pos\" BIGINT NOT NULL");
    if (t->scalars || t->n == 0u) {
        sr_column(c, o, t, &t->outline);
    }
    for (i = 0; i < t->ncolumns; ++i) {
        sr_column(c, o, t, t->columns[i]);
    }
    if (t->parent != NULL) {
        sq_puts(o, ", UNIQUE (\"_parent\", \"_pos\")");
    }
    sq_puts(o, ");\n");
}

/* PostgreSQL has a reference only to a table that is there. DuckDB adds none to a
   table, and holds one at each row, so it has only those of the lists in lists; that
   the others hold was asked of the document. */
static void sr_alter(const sr_ctx* c, sq_out* o) {
    size_t i;

    for (i = 0; i < c->nrefs && c->dialect == SQ_POSTGRES; ++i) {
        const sr_ref* r = &c->refs[i];
        const char*   name;
        size_t        n = 0;

        sq_puts(o, "ALTER TABLE ");
        sq_name(o, r->from->name, r->from->nlen);
        sq_puts(o, " ADD FOREIGN KEY (");
        name = sr_label(r->from, r->column, &n);
        sq_name(o, name, n);
        sq_puts(o, ")");
        name = sr_label(r->to, r->key, &n);
        sr_reference(o, r->to->name, r->to->nlen, name, n);
        sq_puts(o, " DEFERRABLE INITIALLY DEFERRED;\n");
    }
}

/* A row of _configforge_columns. */
static void sr_about(sq_out* o, const sr_table* t, const char* column, size_t n,
                     const char* path, size_t plen, const char* type, cf_bool made,
                     const char* null) {
    sq_row(o, "_configforge_columns", 20u);
    sq_text(o, t->name, t->nlen);
    sq_puts(o, ",");
    sq_text(o, column, n);
    sq_puts(o, ",");
    sq_text(o, path, plen);
    sq_puts(o, ",'");
    sq_puts(o, type);
    sq_puts(o, made ? "',1," : "',0,");
    if (null != NULL) {
        sq_puts(o, "'");
        sq_puts(o, null);
        sq_puts(o, "')");
    } else {
        sq_puts(o, "NULL)");
    }
}

static void sr_abouts(const sr_ctx* c, sq_out* o) {
    const sr_table* t;
    size_t          i, n = 0;

    for (t = c->first; t != NULL; t = t->next) {
        const char* key = sr_key_name(t, &n);

        sq_row(o, "_configforge", 12u);
        sq_puts(o, "1,");
        sq_text(o, t->name, t->nlen);
        sq_puts(o, ",'records',");
        if (t->parent != NULL) {
            sq_text(o, t->parent->name, t->parent->nlen);
        } else {
            sq_puts(o, "NULL");
        }
        sq_puts(o, ",");
        sq_text(o, t->path, t->plen);
        sq_puts(o, ",");
        sq_text(o, key, n);
        sq_puts(o, ")");
    }
    sq_rows_end(o);
    for (t = c->first; t != NULL; t = t->next) {
        if (t->key == NULL) {
            sr_about(o, t, "_id", 3u, "", 0u, "int", CF_TRUE, NULL);
        }
        if (t->parent != NULL) {
            sr_about(o, t, "_parent", 7u, "", 0u,
                     (t->parent->key != NULL) ? sr_type_name(t->parent->key) : "int",
                     CF_TRUE,
                     (t->within->null != NULL)            ? "empty"
                     : (t->within->count != t->parent->n) ? "absent"
                                                          : NULL);
        }
        sr_about(o, t, "_pos", 4u, "", 0u, "int", CF_TRUE, NULL);
        if (t->scalars || t->n == 0u) {
            sr_about(o, t, "value", 5u, "", 0u, sr_type_name(&t->outline), CF_FALSE,
                     (t->outline.null != NULL) ? "null" : NULL);
        }
        for (i = 0; i < t->ncolumns; ++i) {
            const sr_member* m = t->columns[i];

            sr_about(o, t, m->path, m->plen, m->path, m->plen, sr_type_name(m),
                     CF_FALSE,
                     (m->null != NULL)    ? "null"
                     : (m->count != t->n) ? "absent"
                                          : NULL);
        }
    }
    sq_rows_end(o);
}

static void sr_number(sq_out* o, size_t v) {
    char         num[32];
    const size_t n = cf_fmt(num, sizeof num, "%zu", v);

    sq_put(o, num, n);
}

static void sr_scalar(sq_out* o, const cv_node* n) {
    char text[CF_VALUE_TEXT_MAX + 1];

    if (n == NULL || n->value.type == CF_TYPE_NULL) {
        sq_null(o);
    } else if (n->value.type == CF_TYPE_TEXT) {
        sq_text(o, n->value.u.t.p, n->value.u.t.n);
    } else if (n->value.type == CF_TYPE_BOOL) {
        sq_puts(o, (o->dialect == SQ_SQLITE) ? (n->value.u.b ? "1" : "0")
                                             : (n->value.u.b ? "TRUE" : "FALSE"));
#if CF_WITH_REAL
    } else if (n->value.type == CF_TYPE_REAL) {
        const double  r     = n->value.u.r;
        const cf_bool words = (o->dialect != SQ_SQLITE && !o->data &&
                               (r == 0.0 || r > DBL_MAX || r < -DBL_MAX))
                                  ? CF_TRUE
                                  : CF_FALSE;

        /* An infinity is a word there, and a bare -0.0 has no sign. */
        sq_puts(o, words ? "'" : "");
        sq_real(o, r);
        sq_puts(o, words ? "'::float8" : "");
#endif
    } else {
        const size_t len = cf_value_to_text(&n->value, text, sizeof text);

        sq_put(o, text, len);
    }
}

/* The values of `n`'s members by their columns. */
static void sr_cells(const sr_ctx* c, sr_member* in, const cv_node* n,
                     const cv_node** cells) {
    const cv_node* k;

    in->hint = in->first;
    for (k = n->first; k != NULL; k = k->next) {
        sr_member* m = sr_find(c, in, k);

        if (m != NULL && k->kind == CVN_VALUE) {
            cells[m->column] = k;
        } else if (m != NULL && k->kind == CVN_TABLE) {
            sr_cells(c, m, k, cells);
        } else {
            /* a list is another table's */
        }
    }
}

static cf_bool sr_write(sr_ctx* c, sq_out* o, sr_table* t) {
    const size_t    wide = t->ncolumns;
    const cv_node** cells;
    size_t          i, j;

    cells = (const cv_node**)calloc(wide + 1u, sizeof *cells);
    if (cells == NULL) {
        return sr_nomem(c);
    }
    for (i = 0; i < t->n && !o->failed; ++i) {
        const sr_row* row = &t->rows[i];

        sq_data_row(o, t->name, t->nlen);
        if (t->key == NULL) {
            sr_number(o, i + 1u);
            sq_comma(o);
        }
        if (t->parent != NULL) {
            const cv_node* key = t->parent->rows[row->parent].key;

            if (key != NULL) {
                sr_scalar(o, key);
            } else {
                sr_number(o, row->parent + 1u);
            }
            sq_comma(o);
        }
        sr_number(o, row->node->pos);
        if (t->scalars) {
            sq_comma(o);
            sr_scalar(o, row->node);
        } else {
            for (j = 0; j < wide; ++j) {
                cells[j] = NULL;
            }
            sr_cells(c, &t->outline, row->node, cells);
            for (j = 0; j < wide; ++j) {
                sq_comma(o);
                sr_scalar(o, cells[j]);
            }
        }
        sq_data_end(o);
    }
    sq_rows_end(o);
    free((void*)cells);
    return CF_TRUE;
}

int sq_tables(sq_out* o, const cv_tree* t, const sq_records* how, cf_error* err) {
    sr_ctx    c;
    sr_table* one;
    cf_bool   ok;

    memset(&c, 0, sizeof c);
    c.ar      = t->ar;
    c.err     = err;
    c.dialect = o->dialect;
    c.seed    = t->seed;
    ok        = sr_top(&c, t->root, how->table) && sr_names(&c);
    for (one = c.first; one != NULL && ok; one = one->next) {
        ok = sr_nulls(&c, &one->outline, one->n);
    }
    ok = ok && sr_keys(&c, how) && sr_refs(&c, how);
    if (ok) {
        sq_begin(o);
        sr_abouts(&c, o);
        for (one = c.first; one != NULL; one = one->next) {
            sr_create(&c, o, one);
        }
        sr_alter(&c, o);
        for (one = c.first; one != NULL && ok; one = one->next) {
            ok = sr_write(&c, o, one);
        }
        sq_commit(o);
    }
    for (one = c.first; one != NULL; one = one->next) {
        free(one->rows);
        free((void*)one->columns);
    }
    return ok ? 0 : c.rc;
}
