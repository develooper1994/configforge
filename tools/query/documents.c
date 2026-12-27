/*
 * documents.c - a document as a relation of configforge-query: its node
 * view, or the records under a selector (Y-43, D-246).
 */

#include "provider.h"

#include <stdlib.h>
#include <string.h>

/* The records' columns are the members' scalar keys, in order of first
   appearance across every member, each typed by its first non-null value. */
typedef struct doc_file {
    const char* name;
    q_view      v;
    long        sel; /* the records' parent; -1 for the node view */
} doc_file;

typedef struct doc_state {
    const q_entry* e;
    doc_file*      f; /* the one file, or a pattern's */
    size_t         files;
    size_t         in;    /* the file whose rows are given, */
    size_t         at;    /* and its next node */
    size_t         extra; /* 1 with a column for the file's name, the first */
    q_column*      column;
    q_type*        type; /* the records' columns as the document types them */
    size_t         count;
    q_datum*       row;
} doc_state;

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

static size_t node_bytes(const q_node* r) {
    return (r->type == Q_STRING) ? r->value.u.t.n : 8u;
}

static void datum_text(q_datum* d, const char* p, size_t n, size_t cost) {
    memset(d, 0, sizeof *d);
    d->kind = Q_D_TEXT;
    d->p    = p;
    d->n    = n;
    d->cost = cost;
}

static void datum_node(q_datum* d, const q_node* r) {
    memset(d, 0, sizeof *d);
    d->cost = node_bytes(r);
    switch (r->type) {
    case Q_INT:
        d->kind = Q_D_INT;
        d->i    = r->value.u.i;
        break;
    case Q_BOOL:
        d->kind = Q_D_INT;
        d->i    = r->value.u.b ? 1 : 0;
        break;
    case Q_REAL:
#if CF_WITH_REAL
        d->kind = Q_D_REAL;
        d->r    = r->value.u.r;
#endif
        break;
    case Q_STRING:
        d->kind = Q_D_TEXT;
        d->p    = r->value.u.t.p;
        d->n    = r->value.u.t.n;
        break;
    case Q_TABLE:
    case Q_ARRAY:
    case Q_NULL:
    case Q_BINARY:
        break;
    }
}

static long col_of(const doc_state* s, const char* key) {
    size_t i;

    for (i = 0; i < s->count; ++i) {
        if (strcmp(s->column[i].name, key) == 0) {
            return (long)i;
        }
    }
    return -1;
}

/* Room for `n` columns beside those there are. */
static cf_bool more_columns(doc_state* s, size_t n) {
    const size_t want   = s->count + n + 1u;
    q_column*    column = (q_column*)realloc(s->column, want * sizeof *column);
    q_type*      type;

    if (column == NULL) {
        return CF_FALSE;
    }
    s->column = column;
    type      = (q_type*)realloc(s->type, want * sizeof *type);
    if (type == NULL) {
        return CF_FALSE;
    }
    s->type = type;
    memset(s->column + s->count, 0, (n + 1u) * sizeof *column);
    return CF_TRUE;
}

/* Whether a key is the name of the files' column, which SQLite reads in any case. */
static cf_bool is_file(const char* key) {
    return (sqlite3_stricmp(key, "file") == 0) ? CF_TRUE : CF_FALSE;
}

/* The records' columns of one file, added to those there are. */
static int records(doc_state* s, doc_file* f, char* err, size_t cap) {
    const q_entry* e = s->e;
    const q_view*  v = &f->v;
    size_t         i, j;
    int            rc = 0;

    f->sel = q_view_find(v, e->selector);
    if (f->sel < 0 ||
        (v->rows[f->sel].type != Q_TABLE && v->rows[f->sel].type != Q_ARRAY)) {
        (void)cf_fmt(err, cap, "%s: '#%s' names no table or array", f->name,
                     e->selector);
        return 2;
    }
    if (!more_columns(s, v->count)) {
        (void)cf_fmt(err, cap, "no room for the records");
        return 2;
    }
    /* Every member is a table; its scalar keys are columns. */
    for (i = 0; i < v->count && rc == 0; ++i) {
        const q_node* m = &v->rows[i];
        if (m->parent != f->sel) {
            continue;
        }
        if (m->type != Q_TABLE) {
            (void)cf_fmt(err, cap, "%s: '%s' is a member of '#%s' and not a table",
                         f->name, m->path, e->selector);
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
                             f->name, k->path);
                rc = 2;
                break;
            }
            if (k->type == Q_TABLE || k->type == Q_ARRAY) {
                continue;
            }
            if (s->extra != 0u && is_file(k->key)) {
                (void)cf_fmt(err, cap,
                             "%s: '%s' has the name of the column that says which "
                             "file a row is of",
                             f->name, k->path);
                rc = 2;
                break;
            }
            at = col_of(s, k->key);
            if (at < 0) {
                s->column[s->count].name = k->key;
                s->type[s->count]        = k->type;
                ++s->count;
            } else if (k->type != Q_NULL) {
                if (s->type[at] == Q_NULL) {
                    s->type[at] = k->type;
                } else if (s->type[at] != k->type) {
                    (void)cf_fmt(err, cap, "%s: '%s' is %s where '%s' is %s", f->name,
                                 k->path, q_type_name(k->type), k->key,
                                 q_type_name(s->type[at]));
                    rc = 2;
                    break;
                }
            }
        }
    }
    return rc;
}

/* The files read, each against what is left of the source's and the run's limits. */
static int read_files(doc_state* s, const q_budget* b, char* err, size_t cap) {
    q_limits lim  = *b->lim;
    size_t   left = b->lim->staging - b->staged;
    size_t   i, rows = 0u;
    int      rc = 0;

    for (i = 0; i < s->files && rc == 0; ++i) {
        doc_file* f = &s->f[i];

        f->sel = -1;
        rc     = q_view_read(&f->v, f->name, NULL, left, &lim, err, cap);
        if (rc != 0) {
            break;
        }
        left -= f->v.held;
        lim.doc_bytes -= f->v.read;
        rows += f->v.count;
        if (rows > (size_t)Q_MAX_ROWS) {
            (void)cf_fmt(err, cap, "%s: more than %zu rows, the limit of a source",
                         s->e->locator, (size_t)Q_MAX_ROWS);
            rc = 2;
        } else if (s->e->selector != NULL) {
            rc = records(s, f, err, cap);
        } else {
            /* its nodes */
        }
    }
    return rc;
}

static int doc_open(void** state, const q_entry* e, q_budget* b, q_relation_desc* d,
                    char* err, size_t cap) {
    static const char* const names[] = {"path", "type", "value", "present"};
    static const char* const types[] = {"TEXT", "TEXT", "", "INTEGER"};
    doc_state*               s       = (doc_state*)calloc(1u, sizeof *s);
    size_t                   i;
    int                      rc;

    *state = s;
    if (s != NULL) {
        s->e     = e;
        s->extra = (e->file != NULL) ? 1u : 0u;
        s->files = (e->file != NULL) ? e->files : 1u;
        s->f     = (doc_file*)calloc(s->files, sizeof *s->f);
    }
    if (s == NULL || s->f == NULL || !more_columns(s, 5u)) {
        (void)cf_fmt(err, cap, "no room for '%s'", e->locator);
        return 2;
    }
    for (i = 0; i < s->files; ++i) {
        s->f[i].name = (e->file != NULL) ? e->file[i] : e->locator;
    }
    if (s->extra != 0u) {
        s->column[0].name = "file";
        s->type[0]        = Q_STRING;
        s->count          = 1u;
    }
    rc = read_files(s, b, err, cap);
    if (rc == 0 && e->selector != NULL && s->count == s->extra) {
        (void)cf_fmt(err, cap, "%s: '#%s' has no member with a value", e->locator,
                     e->selector);
        rc = 2;
    }
    for (i = 0; i < s->count && rc == 0; ++i) {
        s->column[i].type = sql_type(s->type[i]);
    }
    for (i = 0; i < 4u && rc == 0 && e->selector == NULL; ++i) {
        s->column[s->count].name = names[i];
        s->column[s->count].type = types[i];
        ++s->count;
    }
    if (rc == 0) {
        s->row = (q_datum*)calloc(s->count, sizeof *s->row);
        if (s->row == NULL) {
            (void)cf_fmt(err, cap, "no room for '%s'", e->locator);
            rc = 2;
        }
    }
    d->identity = e->locator;
    d->column   = s->column;
    d->count    = s->count;
    return rc;
}

/* One member's row; a key it lacks is NULL. */
static int record(doc_state* s, const doc_file* f, size_t member, char* err,
                  size_t cap) {
    size_t j;

    for (j = member + 1u; j < f->v.count; ++j) {
        const q_node* k = &f->v.rows[j];
        long          at;

        if (k->parent < (long)member) {
            break; /* past the member's subtree */
        }
        if (k->parent != (long)member || k->key == NULL) {
            continue;
        }
        at = col_of(s, k->key);
        if (at < 0) {
            continue;
        }
        if (k->type == Q_TABLE || k->type == Q_ARRAY) {
            (void)cf_fmt(err, cap, "%s: '%s' is %s where a scalar is required", f->name,
                         k->path, q_type_name(k->type));
            return 2;
        }
        datum_node(&s->row[at], k);
    }
    return 0;
}

static int doc_next(void* state, q_batch* out, char* err, size_t cap) {
    doc_state*      s = (doc_state*)state;
    const doc_file* f = &s->f[s->in];
    const q_node*   r;
    const char*     type;
    q_datum*        to = s->row + s->extra;
    int             rc = 0;

    out->at   = s->row;
    out->rows = 0u;
    for (;;) {
        while (f->sel >= 0 && s->at < f->v.count && f->v.rows[s->at].parent != f->sel) {
            ++s->at;
        }
        if (s->at < f->v.count) {
            break;
        }
        if (s->in + 1u == s->files) {
            return 0;
        }
        f     = &s->f[++s->in];
        s->at = 0u;
    }
    out->rows = 1u;
    memset(s->row, 0, s->count * sizeof *s->row);
    if (s->extra != 0u) {
        datum_text(&s->row[0], f->name, strlen(f->name), strlen(f->name));
    }
    r = &f->v.rows[s->at];
    if (f->sel >= 0) {
        rc = record(s, f, s->at, err, cap);
    } else {
        type = q_type_name(r->type);
        datum_text(&to[0], r->path, strlen(r->path), strlen(r->path));
        datum_text(&to[1], type, strlen(type), 0u);
        datum_node(&to[2], r);
        to[3].kind = Q_D_INT;
        to[3].i    = 1;
    }
    ++s->at;
    return rc;
}

static void doc_close(void* state) {
    doc_state* s = (doc_state*)state;
    size_t     i;

    if (s != NULL) {
        for (i = 0; s->f != NULL && i < s->files; ++i) {
            q_view_free(&s->f[i].v);
        }
        free(s->f);
        free(s->column);
        free(s->type);
        free(s->row);
        free(s);
    }
}

const q_provider q_provider_documents = {CF_FALSE,  doc_open, NULL, doc_next,
                                         doc_close, NULL,     NULL};
