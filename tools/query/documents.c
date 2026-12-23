/*
 * documents.c - a document as a relation of configforge-query: its node
 * view, or the records under a selector (Y-43, D-246).
 */

#include "provider.h"

#include <stdlib.h>
#include <string.h>

/* The records' columns are the members' scalar keys, in order of first
   appearance across every member, each typed by its first non-null value. */
typedef struct doc_state {
    const q_entry* e;
    q_view         v;
    long           sel; /* the records' parent; -1 for the node view */
    size_t         at;  /* the next node to give */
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

/* The records' columns, found over every member. */
static int records(doc_state* s, char* err, size_t cap) {
    const q_entry* e = s->e;
    const q_view*  v = &s->v;
    size_t         i, j;
    int            rc = 0;

    s->sel = q_view_find(v, e->selector);
    if (s->sel < 0 ||
        (v->rows[s->sel].type != Q_TABLE && v->rows[s->sel].type != Q_ARRAY)) {
        (void)cf_fmt(err, cap, "%s: '#%s' names no table or array", e->locator,
                     e->selector);
        return 2;
    }
    s->column = (q_column*)calloc(v->count + 1u, sizeof *s->column);
    s->type   = (q_type*)calloc(v->count + 1u, sizeof *s->type);
    if (s->column == NULL || s->type == NULL) {
        (void)cf_fmt(err, cap, "no room for the records");
        return 2;
    }
    /* Every member is a table; its scalar keys are columns. */
    for (i = 0; i < v->count && rc == 0; ++i) {
        const q_node* m = &v->rows[i];
        if (m->parent != s->sel) {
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
            at = col_of(s, k->key);
            if (at < 0) {
                s->column[s->count].name = k->key;
                s->type[s->count]        = k->type;
                ++s->count;
            } else if (k->type != Q_NULL) {
                if (s->type[at] == Q_NULL) {
                    s->type[at] = k->type;
                } else if (s->type[at] != k->type) {
                    (void)cf_fmt(err, cap, "%s: '%s' is %s where '%s' is %s",
                                 e->locator, k->path, q_type_name(k->type), k->key,
                                 q_type_name(s->type[at]));
                    rc = 2;
                    break;
                }
            }
        }
    }
    if (rc == 0 && s->count == 0) {
        (void)cf_fmt(err, cap, "%s: '#%s' has no member with a value", e->locator,
                     e->selector);
        rc = 2;
    }
    for (i = 0; i < s->count; ++i) {
        s->column[i].type = sql_type(s->type[i]);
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
    if (s == NULL) {
        (void)cf_fmt(err, cap, "no room for '%s'", e->locator);
        return 2;
    }
    s->e   = e;
    s->sel = -1;
    rc = q_view_read(&s->v, e->locator, NULL, Q_STAGING_BYTES - b->staged, b->lim, err,
                     cap);
    if (rc == 0 && e->selector != NULL) {
        rc = records(s, err, cap);
    } else if (rc == 0) {
        s->count  = 4u;
        s->column = (q_column*)calloc(s->count, sizeof *s->column);
        for (i = 0; i < s->count && s->column != NULL; ++i) {
            s->column[i].name = names[i];
            s->column[i].type = types[i];
        }
    }
    if (rc == 0) {
        s->row = (q_datum*)calloc(s->count, sizeof *s->row);
        if (s->row == NULL || s->column == NULL) {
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
static int record(doc_state* s, size_t member, char* err, size_t cap) {
    size_t j;

    memset(s->row, 0, s->count * sizeof *s->row);
    for (j = member + 1u; j < s->v.count; ++j) {
        const q_node* k = &s->v.rows[j];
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
            (void)cf_fmt(err, cap, "%s: '%s' is %s where a scalar is required",
                         s->e->locator, k->path, q_type_name(k->type));
            return 2;
        }
        datum_node(&s->row[at], k);
    }
    return 0;
}

static int doc_next(void* state, q_batch* out, char* err, size_t cap) {
    doc_state*    s = (doc_state*)state;
    const q_node* r;
    const char*   type;
    int           rc = 0;

    while (s->sel >= 0 && s->at < s->v.count && s->v.rows[s->at].parent != s->sel) {
        ++s->at;
    }
    out->at   = s->row;
    out->rows = (s->at < s->v.count) ? 1u : 0u;
    if (out->rows == 0u) {
        return 0;
    }
    r = &s->v.rows[s->at];
    if (s->sel >= 0) {
        rc = record(s, s->at, err, cap);
    } else {
        type = q_type_name(r->type);
        datum_text(&s->row[0], r->path, strlen(r->path), strlen(r->path));
        datum_text(&s->row[1], type, strlen(type), 0u);
        datum_node(&s->row[2], r);
        memset(&s->row[3], 0, sizeof s->row[3]);
        s->row[3].kind = Q_D_INT;
        s->row[3].i    = 1;
    }
    ++s->at;
    return rc;
}

static void doc_close(void* state) {
    doc_state* s = (doc_state*)state;

    if (s != NULL) {
        q_view_free(&s->v);
        free(s->column);
        free(s->type);
        free(s->row);
        free(s);
    }
}

const q_provider q_provider_documents = {CF_FALSE, doc_open, NULL, doc_next, doc_close};
