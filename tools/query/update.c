/*
 * update.c - UPDATE of configforge-query (Q-8, D-320): a document's values changed in
 * its own bytes. The coordinator only selects the rows, by their numbers in the staged
 * table, which are the rows' places in the document; the change is the editor's
 * (cf_docedit.h), which reads what it made and holds it against what was asked.
 */

#include "update.h"

#include "configforge/cf_docedit.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_platform_file.h"

#include <stdlib.h>
#include <string.h>

int q_update_open(q_update* u, const q_entries* list, char* err, size_t cap) {
    const q_entry* e   = &list->e[0];
    cf_error       why = CF_ERROR_INIT;

    memset(u, 0, sizeof *u);
    if (list->count != 1u || e->file != NULL) {
        (void)cf_fmt(err, cap,
                     "UPDATE takes one --source: a document in one file, or a table");
        return 2;
    }
    u->e     = e;
    u->table = (e->kind != Q_E_DOCUMENT) ? CF_TRUE : CF_FALSE;
    u->ar    = cf_arena_new(NULL, 0);
    if (u->ar == NULL) {
        (void)cf_fmt(err, cap, "no room for the changes");
        return 2;
    }
    if (u->table) {
        return 0;
    }
    u->codec = cf_codec_by_path(e->locator);
    if (!cf_blob_file(&u->in, u->ar, e->locator, &why)) {
        (void)cf_fmt(err, cap, "%s", why.message);
        cf_error_clear(&why);
        return 2;
    }
    return 0;
}

void q_update_close(q_update* u) {
    cf_arena_free(u->ar);
    u->ar = NULL;
}

int q_update_row(q_plan* plan, char* err, size_t cap) {
    static const char* const rows[] = {"rowid", "_rowid_", "oid"};
    const q_table*           t      = plan->rel[0].table;
    size_t                   i, k;

    for (i = 0; i < sizeof rows / sizeof rows[0]; ++i) {
        for (k = 0; k < t->ncols && sqlite3_stricmp(t->column[k], rows[i]) != 0; ++k) {
        }
        if (k == t->ncols) {
            plan->items->e->text = rows[i];
            return 0;
        }
    }
    (void)cf_fmt(err, cap, "the columns take every name of a row's number");
    return 2;
}

cf_i64 q_row_of(const q_result* r, long k) {
    return r->cells[(size_t)k * (size_t)r->cols].i;
}

int q_set_of(q_set* out, q_expr* as, char digits[CF_VALUE_TEXT_MAX], const q_set* set,
             const q_result* r, long k, char* err, size_t cap) {
    const q_cell* c;

    *out = *set;
    if (set->made == NULL) {
        return 0;
    }
    c = &r->cells[(size_t)k * (size_t)r->cols + (size_t)set->from];
    memset(as, 0, sizeof *as);
    if (c->type == SQLITE_NULL) {
        out->word = "null";
        return 0;
    }
    out->as = as;
    if (c->type == SQLITE_INTEGER) {
        /* length(), which is not negative */
        as->kind = QX_NUMBER;
        as->text = digits;
        (void)cf_fmt(digits, CF_VALUE_TEXT_MAX, "%I", c->i);
        return 0;
    }
    as->kind = QX_STRING;
    as->text = c->text;
    if (c->type != SQLITE_TEXT || strlen(c->text) != c->n) {
        (void)cf_fmt(err, cap, "the value made for '%s' is no text without a NUL",
                     set->to->column);
        return 2;
    }
    return 0;
}

/* The document as the rows were selected from it, and what is asked of it often. */
typedef struct seen {
    q_view  v;
    size_t* seat;   /* a node's place among its parent's */
    long*   member; /* the records, in order; NULL for the node view */
} seen;

static int look(seen* d, q_update* u, const q_limits* lim, char* err, size_t cap) {
    size_t* held;
    size_t  i, n = 0u;
    long    sel;
    int     rc = q_view_read(&d->v, u->e->locator, NULL, lim->staging, lim, err, cap);

    if (rc != 0) {
        return rc;
    }
    sel     = (u->e->selector != NULL) ? q_view_find(&d->v, u->e->selector) : -1;
    held    = (size_t*)cf_arena_calloc(u->ar, (d->v.count + 1u) * sizeof *held);
    d->seat = (size_t*)cf_arena_calloc(u->ar, (d->v.count + 1u) * sizeof *d->seat);
    if (sel >= 0) {
        d->member = (long*)cf_arena_calloc(u->ar, (d->v.count + 1u) * sizeof(long));
    }
    if (held == NULL || d->seat == NULL || (sel >= 0 && d->member == NULL)) {
        (void)cf_fmt(err, cap, "no room for the changes");
        return 2;
    }
    for (i = 0; i < d->v.count; ++i) {
        const long parent = d->v.rows[i].parent;

        if (parent >= 0) {
            d->seat[i] = held[parent]++;
        }
        if (sel >= 0 && parent == sel) {
            d->member[n++] = (long)i;
        }
    }
    return 0;
}

/* The key of node `at` as the editor joins names, into `out`; CF_FALSE for a name that
   it would read as another. */
static cf_bool key_of(cf_sink* out, const seen* d, long at) {
    const q_view* v = &d->v;
    const q_node* r = &v->rows[at];

    if (r->parent < 0) {
        return CF_TRUE; /* the root has no name */
    }
    if (!key_of(out, d, r->parent)) {
        return CF_FALSE;
    }
    if (v->rows[r->parent].parent >= 0) {
        cf_sink_putc(out, '.');
    }
    if (r->key != NULL) {
        cf_sink_write(out, r->key, r->keylen);
        return (r->keylen > 0u && memchr(r->key, '.', r->keylen) == NULL &&
                memchr(r->key, '\0', r->keylen) == NULL)
                   ? CF_TRUE
                   : CF_FALSE;
    }
    cf_sink_fmt(out, "%zu", d->seat[at]);
    return CF_TRUE;
}

static char* key_kept(cf_arena* ar, const seen* d, long at) {
    cf_sink s;
    char*   key;

    cf_sink_init(&s, NULL, 0);
    if (!key_of(&s, d, at)) {
        return NULL;
    }
    key = (char*)cf_arena_alloc(ar, s.len + 1u);
    if (key != NULL) {
        cf_sink_init(&s, key, s.len + 1u);
        (void)key_of(&s, d, at);
        cf_sink_terminate(&s);
    }
    return key;
}

/* The literal as a value for the place that holds `was`, one of the type `is`. */
static int value_of(cf_value* out, const q_update* u, const q_set* set,
                    const q_node* was, q_type is, char* err, size_t cap) {
    /* INI and .properties have texts alone, and are read and written as what they say.
     */
    const cf_bool typed =
        ((u->codec->caps & CF_CODEC_TYPED) != 0u || strcmp(u->codec->name, "yaml") == 0)
            ? CF_TRUE
            : CF_FALSE;
    const char* text = (set->as != NULL) ? set->as->text : set->word;
    cf_i64      i;

    if (set->as != NULL && set->as->kind == QX_NUMBER && set->as->negated) {
        char* minus = (char*)cf_arena_alloc(u->ar, strlen(text) + 2u);

        if (minus == NULL) {
            (void)cf_fmt(err, cap, "no room for the changes");
            return 2;
        }
        minus[0] = '-';
        (void)strcpy(minus + 1, text);
        text = minus;
    }
    if (set->as == NULL && strcmp(text, "null") == 0) {
        if (!typed) {
            (void)cf_fmt(err, cap, "%s: %s has no null", was->path, u->codec->name);
            return 2;
        }
        cf_value_null(out);
    } else if (set->as != NULL && set->as->kind == QX_STRING) {
        cf_value_text(out, text, strlen(text));
    } else if (set->as == NULL) {
        cf_value_bool(out, (text[0] == 't') ? CF_TRUE : CF_FALSE);
    } else if (cf_text_to_i64(text, strlen(text), &i, NULL)) {
        /* What `query` shows of a boolean is 0 or 1, and of a real any number. */
        cf_value_int(out, i);
        if (is == Q_BOOL && (i == 0 || i == 1)) {
            cf_value_bool(out, (i != 0) ? CF_TRUE : CF_FALSE);
        }
#if CF_WITH_REAL
        if (is == Q_REAL) {
            cf_value_real(out, (double)i);
        }
#endif
    } else {
#if CF_WITH_REAL
        double r;

        if (cf_text_to_f64(text, strlen(text), &r, NULL)) {
            cf_value_real(out, r);
            return 0;
        }
#endif
        (void)cf_fmt(err, cap, "%s: '%s' is no number this build holds", was->path,
                     text);
        return 2;
    }
    return 0;
}

static cf_bool same(const cf_value* a, const cf_value* b) {
    if (a->type != b->type) {
        return CF_FALSE;
    }
    if (a->type == CF_TYPE_TEXT) {
        return (a->u.t.n == b->u.t.n && memcmp(a->u.t.p, b->u.t.p, a->u.t.n) == 0)
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (a->type == CF_TYPE_INT) {
        return (a->u.i == b->u.i) ? CF_TRUE : CF_FALSE;
    }
    if (a->type == CF_TYPE_BOOL) {
        return (!a->u.b == !b->u.b) ? CF_TRUE : CF_FALSE;
    }
#if CF_WITH_REAL
    if (a->type == CF_TYPE_REAL) {
        return (cf_f64_bits(a->u.r) == cf_f64_bits(b->u.r)) ? CF_TRUE : CF_FALSE;
    }
#endif
    return (a->type == CF_TYPE_NULL) ? CF_TRUE : CF_FALSE;
}

static void show(const cf_value* v) {
    if (v->type == CF_TYPE_TEXT) {
        q_print_text(v->u.t.p, v->u.t.n);
    } else if (v->type == CF_TYPE_NULL) {
        fputs("null", stdout);
    } else {
        char   text[CF_VALUE_TEXT_MAX];
        size_t n = cf_value_to_text(v, text, sizeof text);

        (void)fwrite(text, 1, n, stdout);
    }
}

/* The node that column `col` of row `row` is, or -1 with the reason. */
static long target(const q_update* u, const q_plan* plan, const seen* d, cf_i64 row,
                   const q_set* set, char* err, size_t cap) {
    const q_view* const v      = &d->v;
    const char* const   column = plan->rel[0].table->column[set->to->col];
    long                i, at = -1;

    if (d->member == NULL) {
        /* The node view: a row is a node. */
        if (strcmp(column, "value") != 0) {
            (void)cf_fmt(err, cap, "%s: only `value` can be set, not `%s`",
                         u->e->locator, column);
            return -1;
        }
        at = (long)(row - 1);
        if (v->rows[at].type == Q_TABLE || v->rows[at].type == Q_ARRAY) {
            (void)cf_fmt(err, cap, "%s: '%s' is %s and has no value to set",
                         u->e->locator, v->rows[at].path,
                         q_type_name(v->rows[at].type));
            return -1;
        }
        return at;
    }
    at = d->member[row - 1];
    for (i = at + 1; i < (long)v->count && v->rows[i].parent >= at; ++i) {
        if (v->rows[i].parent == at && v->rows[i].key != NULL &&
            strcmp(v->rows[i].key, column) == 0) {
            return i;
        }
    }
    (void)cf_fmt(err, cap, "%s: '%s' has no '%s', and UPDATE adds none", u->e->locator,
                 v->rows[at].path, column);
    return -1;
}

typedef struct edits {
    long*          at; /* the node that each changes, in order of the changes */
    cf_doc_change* ch;
    cf_value*      was;
    const char**   path;
    size_t         n;
} edits;

/* The type a column's values have, or Q_NULL for one that is all null. */
static q_type column_type(const seen* d, const char* column) {
    const q_view* v = &d->v;
    size_t        i;

    for (i = 0; i < v->count; ++i) {
        const q_node* r = &v->rows[i];

        if (r->key != NULL && r->parent >= 0 && r->type != Q_NULL &&
            v->rows[r->parent].parent == v->rows[d->member[0]].parent &&
            strcmp(r->key, column) == 0) {
            return r->type;
        }
    }
    return Q_NULL;
}

static q_type type_of(const cf_value* v) {
    return (v->type == CF_TYPE_TEXT)   ? Q_STRING
           : (v->type == CF_TYPE_INT)  ? Q_INT
           : (v->type == CF_TYPE_BOOL) ? Q_BOOL
           : (v->type == CF_TYPE_NULL) ? Q_NULL
                                       : Q_REAL;
}

/* A column of the records keeps its one type: with two it is no table any more, and
   the next statement would refuse the file. */
static int types_kept(const q_update* u, const q_plan* plan, const seen* d,
                      const edits* e, size_t from, const q_set* set, char* err,
                      size_t cap) {
    const char*     column = plan->rel[0].table->column[set->to->col];
    const cf_value* v      = &e->ch[from].value;
    const q_type    is = type_of(v), was = column_type(d, column);

    if (is == Q_NULL || was == Q_NULL || is == was) {
        return 0;
    }
    (void)cf_fmt(err, cap, "%s: '%s' is %s, and the column '%s' is %s", u->e->locator,
                 e->path[from], q_type_name(is), column, q_type_name(was));
    return 2;
}

static int gather(q_update* u, const q_plan* plan, const q_result* r, const seen* d,
                  edits* e, char* err, size_t cap) {
    const q_view* const v = &d->v;
    const q_set*        set;
    size_t              most = 0u;
    long                k;

    for (set = plan->set; set != NULL; set = set->next) {
        most += (size_t)r->rows;
    }
    e->ch   = (cf_doc_change*)cf_arena_calloc(u->ar, (most + 1u) * sizeof *e->ch);
    e->was  = (cf_value*)cf_arena_calloc(u->ar, (most + 1u) * sizeof *e->was);
    e->path = (const char**)cf_arena_calloc(u->ar, (most + 1u) * sizeof *e->path);
    e->at   = (long*)cf_arena_calloc(u->ar, (most + 1u) * sizeof *e->at);
    if (e->at == NULL || e->ch == NULL || e->was == NULL || e->path == NULL) {
        (void)cf_fmt(err, cap, "no room for the changes");
        return 2;
    }
    for (k = 0; k < r->rows; ++k) {
        for (set = plan->set; set != NULL; set = set->next) {
            const long     at = target(u, plan, d, q_row_of(r, k), set, err, cap);
            cf_doc_change* ch = &e->ch[e->n];
            char           digits[CF_VALUE_TEXT_MAX];
            q_set          one;
            q_expr         as;
            q_type         is;

            if (at < 0 || q_set_of(&one, &as, digits, set, r, k, err, cap) != 0) {
                return 2;
            }
            is = v->rows[at].type;
            if (is == Q_NULL && d->member != NULL) {
                /* A null has its column's type. */
                is = column_type(d, plan->rel[0].table->column[set->to->col]);
            }
            if (value_of(&ch->value, u, &one, &v->rows[at], is, err, cap) != 0) {
                return 2;
            }
            if (same(&ch->value, &v->rows[at].value)) {
                continue;
            }
            if (v->rows[at].bare != CF_FALSE && ch->value.type == CF_TYPE_TEXT &&
                (u->codec->caps & CF_CODEC_TYPED) != 0u) {
                (void)cf_fmt(err, cap,
                             "%s: '%s' is no string in the file (a date, a time or a "
                             "number that is kept as its text), and one would take its "
                             "place",
                             u->e->locator, v->rows[at].path);
                return 2;
            }
            ch->op  = CF_DOC_SET;
            ch->key = key_kept(u->ar, d, at);
            if (ch->key == NULL) {
                (void)cf_fmt(err, cap,
                             "%s: '%s' has a name that an edit cannot say: one with a "
                             "dot in it, or none",
                             u->e->locator, v->rows[at].path);
                return 2;
            }
            e->at[e->n]   = at;
            e->was[e->n]  = v->rows[at].value;
            e->path[e->n] = v->rows[at].path;
            if (d->member != NULL &&
                types_kept(u, plan, d, e, e->n, set, err, cap) != 0) {
                return 2;
            }
            ++e->n;
        }
    }
    return 0;
}

/* Whether the file that is to be, read again, has what was asked and nothing else that
   is new: a format of texts alone reads some as a number, and a value may stand in more
   places than one. */
static int reads_back(q_update* u, const q_view* was, const edits* e, const char* out,
                      size_t n, const q_limits* lim, char* err, size_t cap) {
    q_view           is;
    cf_blob          in;
    const cf_value** want =
        (const cf_value**)cf_arena_calloc(u->ar, (was->count + 1u) * sizeof *want);
    size_t i;
    int    rc;

    if (want == NULL) {
        (void)cf_fmt(err, cap, "no room for the changes");
        return 2;
    }
    for (i = 0; i < e->n; ++i) {
        want[e->at[i]] = &e->ch[i].value;
    }
    cf_blob_mem(&in, out, n, u->e->locator);
    rc = q_view_of(&is, u->e->locator, &in, lim->staging, lim, err, cap);
    if (rc == 0 && is.count != was->count) {
        (void)cf_fmt(err, cap, "%s: with the changes it would read as another document",
                     u->e->locator);
        rc = 2;
    }
    for (i = 0; i < was->count && rc == 0; ++i) {
        const cf_value* v = (want[i] != NULL) ? want[i] : &was->rows[i].value;

        if (same(v, &is.rows[i].value) == CF_FALSE) {
            if (want[i] != NULL) {
                (void)cf_fmt(err, cap, "%s: '%s' would read back as %s, for %s has %s",
                             u->e->locator, was->rows[i].path,
                             q_type_name(is.rows[i].type), u->codec->name,
                             "no way to say otherwise");
            } else {
                (void)cf_fmt(err, cap,
                             "%s: '%s' would change too, which was not chosen",
                             u->e->locator, was->rows[i].path);
            }
            rc = 2;
        }
    }
    q_view_free(&is);
    return rc;
}

/* The run's deadline, met where the editor asks for memory: it then fails whole. */
static void* timed_alloc(void* ctx, size_t n) {
    return q_expired((const q_limits*)ctx) ? NULL : malloc(n);
}

static void timed_release(void* ctx, void* p) {
    (void)ctx;
    free(p);
}

int q_update_make(q_update* u, const q_plan* plan, const q_result* r,
                  const q_limits* lim, cf_bool write, char* err, size_t cap) {
    seen     d;
    edits    e;
    cf_error why = CF_ERROR_INIT;
    char*    out = NULL;
    size_t   n   = 0u, i;
    int      rc;

    memset(&e, 0, sizeof e);
    memset(&d, 0, sizeof d);
    rc = look(&d, u, lim, err, cap);
    if (rc == 0) {
        rc = gather(u, plan, r, &d, &e, err, cap);
    }
    if (rc == 0 && e.n > 0u) {
        q_limits           mine = *lim;
        cf_allocator       timed;
        cf_docedit_options o;

        timed.alloc   = timed_alloc;
        timed.release = timed_release;
        timed.ctx     = &mine;
        cf_docedit_options_init(&o);
        o.allocator = &timed;
        if (!cf_docedit_bytes(u->codec->name, u->in.p, u->in.n, e.ch, e.n, &out, &n, &o,
                              &why)) {
            if (q_expired(lim)) {
                (void)cf_fmt(err, cap, "%s: %zu changes ran past %zu ms, the limit",
                             u->e->locator, e.n, (size_t)lim->timeout_ms);
            } else {
                (void)cf_fmt(err, cap, "%s: %s", u->e->locator, why.message);
            }
            rc = 2;
        } else if (reads_back(u, &d.v, &e, out, n, lim, err, cap) != 0) {
            rc = 2;
        } else if (write && cf_platform_write_file_if(u->e->locator, out, n, u->in.p,
                                                      u->in.n, NULL, &why) != 1) {
            (void)cf_fmt(err, cap, "%s: %s", u->e->locator, why.message);
            rc = 2;
        } else {
            /* made, and written where that was asked */
        }
        free(out);
        cf_error_clear(&why);
    }
    for (i = 0; i < e.n && rc == 0; ++i) {
        printf("%s: ", e.path[i]);
        show(&e.was[i]);
        fputs(" -> ", stdout);
        show(&e.ch[i].value);
        putchar('\n');
    }
    q_view_free(&d.v);
    if (rc == 0 && (fflush(stdout) != 0 || ferror(stdout) != 0)) {
        (void)cf_fmt(err, cap, "cannot write the result%s",
                     (write && e.n > 0u) ? "; the changes are made" : "");
        rc = 2;
    }
    return (rc == 0 && e.n > 0u && !write) ? 1 : rc;
}
