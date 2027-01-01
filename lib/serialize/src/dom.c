/*
 * dom.c - the document tree (M-14, D-179): a cf_doc_sink that keeps the
 * events as nodes, so every codec reads into it, and a walk that gives
 * them back to an encoder. C89.
 *
 * The walk is a loop over the parent links, not a recursion: the depth is
 * the reader's, up to CF_MAX_DEPTH, and a loop's frame does not grow with
 * it.
 *
 * A [header] of TOML or INI covers the lines after it, so the walk gives
 * those two a table's values before its tables, and TOML, which refuses a
 * header written twice, the tables of one name at the top as one.
 */

#include "codecs_internal.h"
#include "csv_internal.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_DOM

/* What a writer that has a name once needs of a table (TOML). */
typedef struct dom_names {
    struct cf_dom_node* again; /* the next table of its name */
    struct cf_dom_node* head;  /* the first one, in each after it */
    struct cf_dom_node* later; /* the table opened after this one */
} dom_names;

struct cf_dom_node {
    struct cf_dom_node* parent;
    struct cf_dom_node* first;
    struct cf_dom_node* last;
    struct cf_dom_node* next;
    const char*         name; /* NULL for the root and inside an array */
    size_t              nlen;
    union {
        cf_value  value; /* a scalar's */
        dom_names table; /* a table's */
    } u;
    cf_loc           at;
    cf_dom_node_kind kind;
    cf_bool          textual; /* the reader's flag, given back to an encoder */
    /* A member whose name came before and that cannot be made one with it. */
    cf_bool extra;
};

struct cf_dom {
    cf_arena*    ar;
    cf_dom_node* root;
    /* While reading: the open table or array, and the last file name
       copied, so that a document's places share one copy. */
    cf_dom_node* cur;
    cf_dom_node* opened; /* the last table opened */
    const char*  file_in;
    const char*  file_copy;
    cf_bool      nomem;
    /* For a writer (D-331): the levels open and the most there were, and what the
       reading asked for, 0 when it did not say. */
    size_t level;
    size_t deep;
    size_t most;
};

/* A node under the open one, or the root. NULL, and the tree says so when
   it is memory, for no room and for an event out of place (a second root,
   a value or an end with nothing open), which a reader does not send. */
static cf_dom_node* dom_add(cf_dom* d, cf_dom_node_kind kind, const char* name,
                            size_t n) {
    cf_dom_node* parent = d->cur;
    cf_dom_node* node;

    if ((parent == NULL) && ((kind != CF_DOM_TABLE) || (d->root != NULL))) {
        return NULL;
    }
    node = (cf_dom_node*)cf_arena_calloc(d->ar, sizeof *node);
    if (node == NULL) {
        d->nomem = CF_TRUE;
        return NULL;
    }
    node->kind   = kind;
    node->parent = parent;
    if (parent == NULL) {
        d->root = node;
        return node;
    }
    if ((parent->kind == CF_DOM_TABLE) && (name != NULL)) {
        const char* copy = cf_arena_dup(d->ar, name, n);

        if (copy == NULL) {
            d->nomem = CF_TRUE;
            return NULL;
        }
        node->name = copy;
        node->nlen = n;
    }
    if (parent->last != NULL) {
        parent->last->next = node;
    } else {
        parent->first = node;
    }
    parent->last = node;
    return node;
}

static cf_bool dom_open(cf_dom* d, cf_dom_node_kind kind, const char* name, size_t n) {
    cf_dom_node* node = dom_add(d, kind, name, n);

    if (node == NULL) {
        return CF_FALSE;
    }
    d->cur = node;
    if (++d->level > d->deep) {
        d->deep = d->level;
    }
    if (kind == CF_DOM_TABLE) {
        if (d->opened != NULL) {
            d->opened->u.table.later = node;
        }
        d->opened = node;
    }
    return CF_TRUE;
}

static cf_bool dom_table(void* ctx, const char* name, size_t n) {
    return dom_open((cf_dom*)ctx, CF_DOM_TABLE, name, n);
}

static cf_bool dom_array(void* ctx, const char* name, size_t n) {
    return dom_open((cf_dom*)ctx, CF_DOM_ARRAY, name, n);
}

/* The place's file name, copied once for the run of places that share it. */
static cf_bool dom_place(cf_dom* d, cf_dom_node* node, const cf_loc* at) {
    if (at == NULL) {
        return CF_TRUE;
    }
    node->at = *at;
    if (at->file == NULL) {
        return CF_TRUE;
    }
    /* A binary reader, whose places have no line, writes the text of each into the same
       bytes. */
    if ((at->file != d->file_in) ||
        ((at->line == 0u) && (strcmp(at->file, d->file_copy) != 0))) {
        d->file_copy = cf_arena_dup(d->ar, at->file, strlen(at->file));
        if (d->file_copy == NULL) {
            d->nomem = CF_TRUE;
            return CF_FALSE;
        }
        d->file_in = at->file;
    }
    node->at.file = d->file_copy;
    return CF_TRUE;
}

static cf_bool dom_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                          cf_bool textual, const cf_loc* at) {
    cf_dom*      d = (cf_dom*)ctx;
    cf_dom_node* node;

    if (d->cur == NULL) {
        return CF_FALSE;
    }
    node = dom_add(d, CF_DOM_SCALAR, name, n);
    if (node == NULL) {
        return CF_FALSE;
    }
    node->u.value = *v;
    node->textual = textual;
    if (v->type == CF_TYPE_TEXT) {
        const char* copy = cf_arena_dup(d->ar, v->u.t.p, v->u.t.n);

        if (copy == NULL) {
            d->nomem = CF_TRUE;
            return CF_FALSE;
        }
        node->u.value.u.t.p = copy;
    }
    return dom_place(d, node, at);
}

static cf_bool dom_end(void* ctx) {
    cf_dom* d = (cf_dom*)ctx;

    if (d->cur == NULL) {
        return CF_FALSE;
    }
    d->cur = d->cur->parent;
    --d->level;
    return CF_TRUE;
}

/* The reader's workspace, lent from the tree's arena as the configuration
   loader lends it from its own, so the reader's limits are the loader's. */
static char* dom_text(void* ctx, size_t n) {
    cf_dom* d = (cf_dom*)ctx;
    char*   p = (char*)cf_arena_alloc(d->ar, n);

    if (p == NULL) {
        d->nomem = CF_TRUE;
    }
    return p;
}

static void* dom_work(void* ctx, size_t n) {
    cf_dom* d = (cf_dom*)ctx;
    void*   p = cf_arena_alloc(d->ar, n);

    if (p == NULL) {
        d->nomem = CF_TRUE;
    }
    return p;
}

static cf_bool dom_same_name(const cf_dom_node* a, const cf_dom_node* b) {
    return ((a->name != NULL) && (b->name != NULL) && (a->nlen == b->nlen) &&
            (memcmp(a->name, b->name, a->nlen) == 0))
               ? CF_TRUE
               : CF_FALSE;
}

/* The first member from n on, in the tables of one name it is a member of, or
   NULL after the last of them. */
static cf_dom_node* dom_member(cf_dom_node* table, cf_dom_node* n) {
    while ((n == NULL) && (table->u.table.again != NULL)) {
        table = table->u.table.again;
        n     = table->first;
    }
    return n;
}

/* `m` after `was`, the last member before it of the same name. */
static void dom_repeat(cf_dom_node* was, cf_dom_node* m) {
    if ((was->kind == CF_DOM_TABLE) && (m->kind == CF_DOM_TABLE)) {
        was->u.table.again = m;
        m->u.table.head    = (was->u.table.head != NULL) ? was->u.table.head : was;
    } else {
        m->extra = CF_TRUE;
    }
}

/* Few enough members to compare each with those before it. */
#define DOM_FEW 8u

static void dom_link_few(cf_dom_node* const* m, size_t count) {
    size_t i;

    for (i = 1; i < count; ++i) {
        size_t k = i;

        while ((k > 0u) && !dom_same_name(m[k - 1u], m[i])) {
            --k;
        }
        if (k > 0u) {
            dom_repeat(m[k - 1u], m[i]);
        }
    }
}

/* The last member of each name so far, by its hash. */
typedef struct dom_seen {
    cf_dom_node** last;
    size_t        room;
    size_t        seed;
} dom_seen;

/* The members of one table, and of those after it of its name, that share a
   name: chained in the document's order for the walk when they are tables,
   marked when they are not. */
static cf_bool dom_link_table(cf_dom* d, cf_dom_node* table, dom_seen* seen) {
    cf_dom_node* few[DOM_FEW];
    cf_dom_node* m;
    size_t       count = 0;
    size_t       cap   = (size_t)DOM_FEW * 2u;

    for (m = dom_member(table, table->first); m != NULL;
         m = dom_member(m->parent, m->next)) {
        if (count < DOM_FEW) {
            few[count] = m;
        }
        ++count;
    }
    if (count <= DOM_FEW) {
        dom_link_few(few, count);
        return CF_TRUE;
    }
    while ((cap / 2u) < count) {
        cap *= 2u;
    }
    if (cap > seen->room) {
        seen->last = (cf_dom_node**)cf_arena_alloc(d->ar, cap * sizeof *seen->last);
        seen->room = cap;
    }
    if (seen->last == NULL) {
        return CF_FALSE;
    }
    (void)memset((void*)seen->last, 0, cap * sizeof *seen->last);
    for (m = dom_member(table, table->first); m != NULL;
         m = dom_member(m->parent, m->next)) {
        size_t at = cf_text_hash(seen->seed, m->name, m->nlen) & (cap - 1u);

        while ((seen->last[at] != NULL) && !dom_same_name(seen->last[at], m)) {
            at = (at + 1u) & (cap - 1u);
        }
        if (seen->last[at] != NULL) {
            dom_repeat(seen->last[at], m);
        }
        seen->last[at] = m;
    }
    return CF_TRUE;
}

/* Every table, in the order they were opened: one is linked before those
   inside it, so the members of the tables of one name are looked at once and
   together. Linear in the tree. */
static cf_bool dom_link(cf_dom* d) {
    dom_seen     seen = {NULL, 0u, 0u};
    cf_dom_node* t;

    seen.seed = cf_text_seed(d);
    for (t = d->root; t != NULL; t = t->u.table.later) {
        if ((t->u.table.head == NULL) && !dom_link_table(d, t, &seen)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

cf_dom* cf_dom_read_within(const cf_codec* c, const cf_blob* in, size_t max_depth,
                           const cf_allocator* alloc, cf_error* err) {
    cf_arena*   ar;
    cf_dom*     d;
    cf_doc_sink sink;

    if ((c == NULL) || (in == NULL)) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                           "a document tree needs a codec and a document");
        return NULL;
    }
    ar = cf_arena_new(alloc, 0);
    if (ar == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, in->name,
                           "no room for the document tree");
        return NULL;
    }
    d = (cf_dom*)cf_arena_calloc(ar, sizeof *d);
    if (d == NULL) {
        cf_arena_free(ar);
        (void)cf_error_set(err, CF_E_MEMORY, NULL, in->name,
                           "no room for the document tree");
        return NULL;
    }
    d->ar = ar;
    (void)memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = dom_table;
    sink.begin_array  = dom_array;
    sink.scalar       = dom_scalar;
    sink.end          = dom_end;
    sink.ctx          = d;
    sink.reserve_text = dom_text;
    sink.reserve_work = dom_work;
    sink.numbers      = CF_SINK_TEXT_LENT;
    sink.max_depth    = max_depth;
    d->most           = max_depth;
    if (!cf_codec_decode(c, in, &sink, err)) {
        /* A sink out of room tells the reader no, and the reader's words
           for that are its own; the fault is the memory's. */
        if (d->nomem != CF_FALSE) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, in->name,
                               "no room for the document tree");
        }
        cf_arena_free(ar);
        return NULL;
    }
    if ((d->root == NULL) || (d->cur != NULL)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, in->name,
                           "the '%s' reader left the document unfinished", c->name);
        cf_arena_free(ar);
        return NULL;
    }
    if (!dom_link(d)) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, in->name,
                           "no room for the document tree");
        cf_arena_free(ar);
        return NULL;
    }
    return d;
}

void cf_dom_free(cf_dom* dom) {
    if (dom != NULL) {
        cf_arena_free(dom->ar);
    }
}

const cf_dom_node* cf_dom_root(const cf_dom* dom) {
    return (dom != NULL) ? dom->root : NULL;
}

cf_dom_node_kind cf_dom_kind(const cf_dom_node* n) {
    return (n != NULL) ? n->kind : CF_DOM_SCALAR;
}

const char* cf_dom_name(const cf_dom_node* n, size_t* len) {
    if (len != NULL) {
        *len = (n != NULL) ? n->nlen : 0u;
    }
    return (n != NULL) ? n->name : NULL;
}

const cf_dom_node* cf_dom_first(const cf_dom_node* n) {
    return (n != NULL) ? n->first : NULL;
}

const cf_dom_node* cf_dom_next(const cf_dom_node* n) {
    return (n != NULL) ? n->next : NULL;
}

const cf_dom_node* cf_dom_find(const cf_dom_node* table, const char* name, size_t n) {
    const cf_dom_node* m;

    if ((table == NULL) || (table->kind != CF_DOM_TABLE) || (name == NULL)) {
        return NULL;
    }
    for (m = table->first; m != NULL; m = m->next) {
        if ((m->nlen == n) && (m->name != NULL) && (memcmp(m->name, name, n) == 0)) {
            return m;
        }
    }
    return NULL;
}

cf_bool cf_dom_value(const cf_dom_node* n, cf_value* v) {
    if ((n == NULL) || (n->kind != CF_DOM_SCALAR) || (v == NULL)) {
        return CF_FALSE;
    }
    *v = n->u.value;
    return CF_TRUE;
}

cf_loc cf_dom_at(const cf_dom_node* n) {
    cf_loc none;

    if (n != NULL) {
        return n->at;
    }
    none.file = NULL;
    none.line = 0u;
    none.col  = 0u;
    return none;
}

cf_bool cfi_dom_textual(const cf_dom_node* n) {
    return ((n != NULL) && (n->kind == CF_DOM_SCALAR)) ? n->textual : CF_FALSE;
}

/* The node `up` levels over `n`. */
static const cf_dom_node* dom_over(const cf_dom_node* n, size_t up) {
    const cf_dom_node* at = n;
    size_t             i;

    for (i = 0u; i < up; ++i) {
        at = at->parent;
    }
    return at;
}

void cfi_dom_path(const cf_dom_node* n, char* to, size_t cap) {
    const cf_dom_node* at    = n;
    size_t             level = 0u;
    cf_sink            s;

    cf_sink_init(&s, to, cap);
    while ((at != NULL) && (at->parent != NULL)) {
        ++level;
        at = at->parent;
    }
    while (level != 0u) {
        --level;
        at = dom_over(n, level);
        if (at->parent->kind == CF_DOM_ARRAY) {
            const cf_dom_node* before = at->parent->first;
            size_t             i      = 0u;

            while (before != at) {
                before = before->next;
                ++i;
            }
            cf_sink_fmt(&s, "[%zu]", i);
        } else {
            if (s.len != 0u) {
                cf_sink_putc(&s, '.');
            }
            cf_sink_write(&s, at->name, at->nlen);
        }
    }
    cf_sink_terminate(&s);
}

/* One node's opening event, or its value. */
static cf_bool dom_put(const cf_doc_sink* s, const cf_dom_node* n) {
    if (n->kind == CF_DOM_TABLE) {
        return s->begin_table(s->ctx, n->name, n->nlen);
    }
    if (n->kind == CF_DOM_ARRAY) {
        return s->begin_array(s->ctx, n->name, n->nlen);
    }
    return s->scalar(s->ctx, n->name, n->nlen, &n->u.value, n->textual, &n->at);
}

#if CF_WITH_CSV && CF_WITH_EMIT
/* ------------------------------------------------------------------ *
 * A list of tables as a table's text (CSV, TSV): its columns first
 * ------------------------------------------------------------------ */

typedef struct dom_columns {
    const cf_dom_node** list; /* a member of each name, in the order first met */
    size_t              n;
    size_t              cap;
    size_t*             seen; /* by the name's hash, one more than its place */
    size_t              room;
    size_t              seed;
} dom_columns;

/* The place in c->seen of the name of m, or of the 0 where it would be. */
static size_t dom_column_at(const dom_columns* c, const cf_dom_node* m) {
    size_t at = cf_text_hash(c->seed, m->name, m->nlen) & (c->room - 1u);

    while ((c->seen[at] != 0u) && !dom_same_name(c->list[c->seen[at] - 1u], m)) {
        at = (at + 1u) & (c->room - 1u);
    }
    return at;
}

/* Room for twice the columns. */
static cf_bool dom_columns_grow(dom_columns* c, cf_arena* ar) {
    const size_t        cap = (c->cap == 0u) ? 16u : (c->cap * 2u);
    const cf_dom_node** list =
        (const cf_dom_node**)cf_arena_alloc(ar, cap * sizeof *list);
    size_t* seen = (size_t*)cf_arena_calloc(ar, cap * 2u * sizeof *seen);
    size_t  i;

    if ((list == NULL) || (seen == NULL)) {
        return CF_FALSE;
    }
    for (i = 0u; i < c->n; ++i) {
        list[i] = c->list[i];
    }
    c->list = list;
    c->seen = seen;
    c->cap  = cap;
    c->room = cap * 2u;
    for (i = 0u; i < c->n; ++i) {
        c->seen[dom_column_at(c, c->list[i])] = i + 1u;
    }
    return CF_TRUE;
}

/* Every name of the records. NULL, or what is wrong with *bad. */
static const char* dom_columns_of(dom_columns* c, cf_arena* ar, const cf_dom_node* rows,
                                  const cf_dom_node** bad) {
    const cf_dom_node* r;
    const cf_dom_node* m;

    for (r = rows->first; r != NULL; r = r->next) {
        size_t i = 0u;

        *bad = r;
        if (r->kind != CF_DOM_TABLE) {
            return "a record that is not a table";
        }
        for (m = r->first; m != NULL; m = m->next) {
            *bad = m;
            if (m->kind != CF_DOM_SCALAR) {
                return "a table or a list inside a record";
            }
            if (m->u.value.type == CF_TYPE_NULL) {
                return "a null";
            }
            if (m->extra) {
                return "a name twice in one record";
            }
            if ((i >= c->n) || !dom_same_name(c->list[i], m)) {
                size_t at;

                if ((c->n == c->cap) && !dom_columns_grow(c, ar)) {
                    return "";
                }
                at = dom_column_at(c, m);
                if (c->seen[at] == 0u) {
                    c->list[c->n] = m;
                    ++c->n;
                    c->seen[at] = c->n;
                }
            }
            ++i;
        }
    }
    *bad = rows;
    return (c->n == 0u) ? "no record with a value, so there are no columns" : NULL;
}

/* One record: a value for each column, null for one that it lacks. */
static const cf_dom_node* dom_record(const cf_doc_sink* s, const dom_columns* c,
                                     const cf_dom_node* r, const cf_dom_node** cells) {
    const cf_dom_node* m;
    cf_value           none;
    size_t             i = 0u;

    (void)memset(&none, 0, sizeof none);
    none.type = CF_TYPE_NULL;
    (void)memset((void*)cells, 0, c->n * sizeof *cells);
    for (m = r->first; m != NULL; m = m->next) {
        if ((i < c->n) && dom_same_name(c->list[i], m)) {
            cells[i] = m;
        } else {
            cells[c->seen[dom_column_at(c, m)] - 1u] = m;
        }
        ++i;
    }
    if (!s->begin_table(s->ctx, NULL, 0)) {
        return r;
    }
    for (i = 0u; i < c->n; ++i) {
        const cf_dom_node* const n = (cells[i] != NULL) ? cells[i] : c->list[i];

        if (!s->scalar(s->ctx, n->name, n->nlen,
                       (cells[i] != NULL) ? &n->u.value : &none, CF_FALSE, NULL)) {
            return n;
        }
    }
    return s->end(s->ctx) ? NULL : r;
}

/* The tree, whose one member is the list, into the writer of `c`; `ar` is for as long
   as this is written. */
static cf_bool dom_rows_in(const cf_dom* d, cf_arena* ar, const cf_doc_sink* s,
                           const cf_codec* c, cf_error* err) {
    const cf_dom_node*  rows = d->root->first;
    const cf_dom_node*  bad  = rows;
    const cf_dom_node*  r;
    const cf_dom_node** cells;
    const char*         why;
    dom_columns         cols;
    size_t              i;
    cf_bool             ok;

    (void)memset(&cols, 0, sizeof cols);
    cols.seed = cf_text_seed(d);
    if ((rows == NULL) || (rows->next != NULL) || (rows->kind != CF_DOM_ARRAY) ||
        (rows->nlen != (sizeof CSV_ROWS - 1u)) ||
        (memcmp(rows->name, CSV_ROWS, rows->nlen) != 0)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, c->name,
                           "%s holds one list of tables, named '" CSV_ROWS
                           "', and nothing beside it",
                           c->name);
        cf_error_place(err, CF_REASON_STRUCTURE, 0, 0);
        return CF_FALSE;
    }
    why   = dom_columns_of(&cols, ar, rows, &bad);
    cells = (why == NULL)
                ? (const cf_dom_node**)cf_arena_alloc(ar, cols.n * sizeof *cells)
                : NULL;
    if ((why != NULL) && (*why != '\0')) {
        (void)cf_error_set(
            err, CF_E_SOURCE, NULL, c->name, "'%S': %s, which %s cannot hold",
            (bad->name != NULL) ? bad->name : CSV_ROWS,
            (bad->name != NULL) ? bad->nlen : (sizeof CSV_ROWS - 1u), why, c->name);
        cf_error_place(err, CF_REASON_STRUCTURE, 0, 0);
        return CF_FALSE;
    }
    if (cells == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, c->name,
                            "no room for the columns of the table");
    }
    ok = (s->begin_table(s->ctx, NULL, 0) &&
          s->begin_array(s->ctx, rows->name, rows->nlen) &&
          s->begin_array(s->ctx, NULL, 0))
             ? CF_TRUE
             : CF_FALSE;
    for (i = 0u; ok && (i < cols.n); ++i) {
        cf_value v;

        cf_value_text(&v, cols.list[i]->name, cols.list[i]->nlen);
        ok = s->scalar(s->ctx, NULL, 0, &v, CF_FALSE, NULL);
    }
    ok = (ok && s->end(s->ctx)) ? CF_TRUE : CF_FALSE;
    for (r = rows->first; ok && (r != NULL); r = r->next) {
        ok = (dom_record(s, &cols, r, cells) == NULL) ? CF_TRUE : CF_FALSE;
    }
    ok = (ok && s->end(s->ctx)) ? CF_TRUE : CF_FALSE; /* the list, then the document */
    if (!ok || !s->end(s->ctx)) {
        return cf_error_set(err, CF_E_SOURCE, NULL, c->name,
                            "the '%s' encoder refused the document", c->name);
    }
    return CF_TRUE;
}

static cf_bool dom_write_rows(const cf_dom* d, const cf_doc_sink* s, const cf_codec* c,
                              cf_error* err) {
    cf_arena* const ar = cf_arena_new(cf_arena_allocator(d->ar), 0);
    cf_bool         ok;

    if (ar == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, c->name,
                            "no room for the columns of the table");
    }
    ok = dom_rows_in(d, ar, s, c, err);
    cf_arena_free(ar);
    return ok;
}
#endif

/* What the format being written asks of the order. */
typedef enum dom_form { DOM_AS_READ, DOM_TOML, DOM_INI, DOM_XML } dom_form;

/* Whether p's tables are walked after its other members: where a header
   would take what follows it. TOML writes one for a table at the top only,
   INI for every table. */
static cf_bool dom_tables_last(const cf_dom_node* p, dom_form form) {
    return (((form == DOM_INI) && (p->kind == CF_DOM_TABLE)) ||
            ((form == DOM_TOML) && (p->parent == NULL)))
               ? CF_TRUE
               : CF_FALSE;
}

/* The next table of n's name, and the first of them where n comes after it;
   NULL for a node that is no table. */
static const cf_dom_node* dom_again(const cf_dom_node* n) {
    return (n->kind == CF_DOM_TABLE) ? n->u.table.again : NULL;
}

static const cf_dom_node* dom_head(const cf_dom_node* n) {
    return (n->kind == CF_DOM_TABLE) ? n->u.table.head : NULL;
}

/* n, or for TOML the first from it that is not walked as part of an earlier
   table of its name. */
static const cf_dom_node* dom_pass(const cf_dom_node* n, dom_form form) {
    while ((n != NULL) && (form == DOM_TOML) && (dom_head(n) != NULL)) {
        n = n->next;
    }
    return n;
}

/* The first from n on that is a table, or that is not one. For TOML a table
   walked as part of an earlier one of its name is passed over. */
static const cf_dom_node* dom_pick(const cf_dom_node* n, dom_form form,
                                   cf_bool tables) {
    while ((n != NULL) && (((n->kind == CF_DOM_TABLE) != (tables != CF_FALSE)) ||
                           (tables && (form == DOM_TOML) && (dom_head(n) != NULL)))) {
        n = n->next;
    }
    return n;
}

/* Where a member of a table stands for XML's writer: "#text", the element's text, then
   what declares a prefix, then the rest. */
static int dom_rank(const cf_dom_node* n) {
    int rank = 2;

    if ((n->nlen == 5u) && (strncmp(n->name, "#text", 5) == 0)) {
        rank = 0;
    }
#if CF_WITH_XML && CF_WITH_EMIT
    if ((n->kind == CF_DOM_SCALAR) &&
        (cfi_xml_declares(n->name, n->nlen) != CF_FALSE)) {
        rank = 1;
    }
#endif
    return rank;
}

/* The first member of p after `n`, or from its first where that is NULL, in XML's
   order: `rank` is n's. */
static const cf_dom_node* dom_ranked(const cf_dom_node* p, const cf_dom_node* n,
                                     int rank) {
    const cf_dom_node* m = (n != NULL) ? n->next : p->first;

    while (rank <= 2) {
        while ((m != NULL) && (dom_rank(m) != rank)) {
            m = m->next;
        }
        if (m != NULL) {
            return m;
        }
        m = p->first;
        ++rank;
    }
    return NULL;
}

/* The first member of p, or where TOML walks several tables as one, of the
   first of them from p that has one. */
static const cf_dom_node* dom_first_from(const cf_dom_node* p, dom_form form) {
    const cf_dom_node* m = NULL;

    while ((p != NULL) && (m == NULL)) {
        m = dom_pass(p->first, form);
        p = (form == DOM_TOML) ? dom_again(p) : NULL;
    }
    return m;
}

static const cf_dom_node* dom_enter(const cf_dom_node* n, dom_form form) {
    const cf_dom_node* m;

    if ((form == DOM_XML) && (n->kind == CF_DOM_TABLE)) {
        return dom_ranked(n, NULL, 0);
    }
    if (!dom_tables_last(n, form)) {
        return dom_first_from(n, form);
    }
    m = dom_pick(n->first, form, CF_FALSE);
    return (m != NULL) ? m : dom_pick(n->first, form, CF_TRUE);
}

/* The member walked after n, or NULL when its table or array is done. */
static const cf_dom_node* dom_after(const cf_dom_node* n, dom_form form) {
    const cf_dom_node* p = n->parent;

    if ((form == DOM_XML) && (p->kind == CF_DOM_TABLE)) {
        return dom_ranked(p, n, dom_rank(n));
    }
    if (dom_tables_last(p, form) != CF_FALSE) {
        const cf_dom_node* m;

        if (n->kind == CF_DOM_TABLE) {
            return dom_pick(n->next, form, CF_TRUE);
        }
        m = dom_pick(n->next, form, CF_FALSE);
        return (m != NULL) ? m : dom_pick(p->first, form, CF_TRUE);
    }
    n = dom_pass(n->next, form);
    if ((n == NULL) && (form == DOM_TOML)) {
        n = dom_first_from(dom_again(p), form);
    }
    return n;
}

/* Whether n's name came before it in its table and the format would make something else
   of the two: TOML takes tables of one name as one, and XML's reader a list of any. */
static cf_bool dom_twice(const cf_dom_node* n, dom_form form) {
    return (((form == DOM_TOML) && n->extra) ||
            ((form == DOM_XML) &&
             (n->extra || ((n->kind == CF_DOM_TABLE) && (n->u.table.head != NULL)))))
               ? CF_TRUE
               : CF_FALSE;
}

/* The tree in the order the format asks, the document's where it asks for
   none: a node, then its members, then its end; then the next node, or the
   parents' ends until one has a next. NULL, or the node that was refused. */
static const cf_dom_node* dom_walk(const cf_doc_sink* s, const cf_dom_node* root,
                                   dom_form form) {
    const cf_dom_node* n = root;

    for (;;) {
        const cf_dom_node* m = NULL;

        if (dom_twice(n, form) || !dom_put(s, n)) {
            return n;
        }
        if (n->kind != CF_DOM_SCALAR) {
            m = dom_enter(n, form);
            if ((m == NULL) && !s->end(s->ctx)) {
                return n;
            }
        }
        while ((m == NULL) && (n != root)) {
            m = dom_after(n, form);
            if (m == NULL) {
                n = n->parent;
                if ((form == DOM_TOML) && (dom_head(n) != NULL)) {
                    n = dom_head(n);
                }
                if (!s->end(s->ctx)) {
                    return n;
                }
            }
        }
        if (m == NULL) {
            return NULL;
        }
        n = m;
    }
}

/* The tree into the encoder behind `sink`, held to `max_depth` levels. */
static cf_bool dom_write_in(const cf_dom* dom, const cf_codec* c, size_t max_depth,
                            const cf_doc_sink* sink, cf_error* err) {
    cfi_depth_guard    guard;
    const cf_doc_sink* to;
    const cf_dom_node* bad;
    dom_form           form = DOM_AS_READ;

    to = cfi_depth_guard_sink(&guard, sink, max_depth);
#if CF_WITH_CSV && CF_WITH_EMIT
    if ((c == &cf_codec_csv) || (c == &cf_codec_tsv)) {
        return cfi_depth_guard_said(&guard, dom_write_rows(dom, to, c, err), c->name,
                                    err);
    }
#endif
    if (strcmp(c->name, "toml") == 0) {
        form = DOM_TOML;
    } else if (strcmp(c->name, "ini") == 0) {
        form = DOM_INI;
    } else if (strcmp(c->name, "xml") == 0) {
        form = DOM_XML;
    } else {
        /* every other case needs nothing */
    }
    bad = dom_walk(to, dom->root, form);
    if ((bad != NULL) && (guard.over != CF_FALSE)) {
        cf_error_clear(err);
        return cfi_depth_guard_said(&guard, CF_FALSE, c->name, err);
    }
    if ((bad != NULL) && dom_twice(bad, form)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, c->name,
                           (form == DOM_XML)
                               ? "'%S' is given twice in one table, and XML would have "
                                 "a list of it"
                               : "'%S' is given twice in one table, and TOML has a "
                                 "name once",
                           bad->name, bad->nlen);
        cf_error_place(err, CF_REASON_STRUCTURE, 0, 0);
        return CF_FALSE;
    }
    if (bad != NULL) {
        return cf_error_set(err, CF_E_SOURCE, NULL, c->name,
                            "the '%s' encoder refused the document", c->name);
    }
    return CF_TRUE;
}

/* The encoder of `c`, made in `state`, given room from `ar` for the levels past
   the build's that are to be written: the number said, else the one the tree was
   read with. */
static cf_bool dom_deepen(const cf_dom* d, const cf_codec* c, size_t max_depth,
                          void* state, cf_arena** ar, cf_error* err) {
    const size_t most  = (max_depth != 0u) ? max_depth : d->most;
    size_t       bytes = 0u;
    void*        room  = NULL;

    if (most <= (size_t)CF_MAX_DEPTH) {
        return CF_TRUE;
    }
    if (!cfi_encoder_room(c, most, &bytes)) {
        return (d->deep <= (size_t)CF_MAX_DEPTH)
                   ? CF_TRUE
                   : cf_error_set(err, CF_E_CAPABILITY, NULL, c->name,
                                  "the '%s' encoder writes at most %d levels", c->name,
                                  (int)CF_MAX_DEPTH);
    }
    if (bytes != 0u) {
        *ar  = cf_arena_new(cf_arena_allocator(d->ar), 0);
        room = (*ar != NULL) ? cf_arena_alloc(*ar, bytes) : NULL;
        if (room == NULL) {
            return cf_error_set(err, CF_E_MEMORY, NULL, c->name,
                                "no memory for the '%s' encoder's levels", c->name);
        }
    }
    if (!cfi_encoder_deepen(c, state, room, bytes, most)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, c->name,
                            "the '%s' encoder cannot write %zu levels", c->name, most);
    }
    return CF_TRUE;
}

/* By a codec that takes the whole tree, held to the levels that are asked for, or
   that the tree was read with. */
static cf_bool dom_write_tree(const cf_dom* dom, const cf_codec* c, size_t max_depth,
                              cf_sink* out, cf_error* err) {
    const size_t asked = (max_depth != 0u) ? max_depth : dom->most;
    const size_t most  = (asked != 0u) ? asked : (size_t)CF_MAX_DEPTH;

    if (most > (size_t)CF_DEPTH_CEILING) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, c->name,
                           "%s: %zu levels are asked for, and the most is %d", c->name,
                           most, (int)CF_DEPTH_CEILING);
        cf_error_place_at(err, CF_REASON_DEPTH, 0, 0, (size_t)-1);
        return CF_FALSE;
    }
    if (dom->deep > most) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, c->name,
                           "%s: the document nests deeper than %zu levels", c->name,
                           most);
        cf_error_place_at(err, CF_REASON_DEPTH, 0, 0, (size_t)-1);
        return CF_FALSE;
    }
    return c->encode_tree(c, dom, most, out, err);
}

cf_bool cf_dom_write_within(const cf_dom* dom, const cf_codec* c, size_t max_depth,
                            cf_sink* out, cf_error* err) {
    cf_doc_sink sink;
    cf_arena*   room = NULL;
    cf_bool     ok;
    /* The encoder's state, on the stack as cf_emit holds it: aligned
       through the union because a char array is not aligned for a
       struct. */
    union {
        cf_i64 align;
        char   b[CF_ENCODER_STATE_MAX];
    } state;

    if ((dom == NULL) || (dom->root == NULL) || (c == NULL) || (out == NULL)) {
        return cf_error_set(
            err, CF_E_CAPABILITY, NULL, NULL,
            "a document tree is written with a tree, a codec and a sink");
    }
    if (((c->caps & CF_CODEC_WRITE) != 0u) && cfi_codec_has_tree(c)) {
        return dom_write_tree(dom, c, max_depth, out, err);
    }
    if (((c->caps & CF_CODEC_WRITE) == 0u) || (c->encoder == NULL)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, c->name,
                            "format '%s' can be read but not written", c->name);
    }
    if (c->encoder_state_size > sizeof state.b) {
        return cf_error_set(err, CF_E_MEMORY, NULL, c->name,
                            "no room for the '%s' encoder", c->name);
    }
    if (max_depth > (size_t)CF_DEPTH_CEILING) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, c->name,
                           "%s: %zu levels are asked for, and the most is %d", c->name,
                           max_depth, (int)CF_DEPTH_CEILING);
        cf_error_place_at(err, CF_REASON_DEPTH, 0, 0, (size_t)-1);
        return CF_FALSE;
    }
    (void)memset(&sink, 0, sizeof sink);
    if (!c->encoder(out, state.b, &sink)) {
        return cf_error_set(err, CF_E_MEMORY, NULL, c->name, "the '%s' encoder refused",
                            c->name);
    }
    ok = (dom_deepen(dom, c, max_depth, state.b, &room, err) &&
          dom_write_in(dom, c, max_depth, &sink, err))
             ? CF_TRUE
             : CF_FALSE;
    cf_arena_free(room);
    return ok;
}

#else /* !CF_WITH_DOM */

/* Compiled out: the functions stay, so a program links, and the two that
   do work say which option they need (cmake/ConfigForgeOptions.cmake). */

cf_dom* cf_dom_read_within(const cf_codec* c, const cf_blob* in, size_t max_depth,
                           const cf_allocator* alloc, cf_error* err) {
    (void)c;
    (void)in;
    (void)max_depth;
    (void)alloc;
    (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                       "a document tree, and this build was compiled without "
                       "CF_WITH_DOM");
    return NULL;
}

void cf_dom_free(cf_dom* dom) {
    (void)dom;
}

const cf_dom_node* cf_dom_root(const cf_dom* dom) {
    (void)dom;
    return NULL;
}

cf_dom_node_kind cf_dom_kind(const cf_dom_node* n) {
    (void)n;
    return CF_DOM_SCALAR;
}

const char* cf_dom_name(const cf_dom_node* n, size_t* len) {
    (void)n;
    if (len != NULL) {
        *len = 0u;
    }
    return NULL;
}

const cf_dom_node* cf_dom_first(const cf_dom_node* n) {
    (void)n;
    return NULL;
}

const cf_dom_node* cf_dom_next(const cf_dom_node* n) {
    (void)n;
    return NULL;
}

const cf_dom_node* cf_dom_find(const cf_dom_node* table, const char* name, size_t n) {
    (void)table;
    (void)name;
    (void)n;
    return NULL;
}

cf_bool cf_dom_value(const cf_dom_node* n, cf_value* v) {
    (void)n;
    (void)v;
    return CF_FALSE;
}

cf_loc cf_dom_at(const cf_dom_node* n) {
    cf_loc none;

    (void)n;
    none.file = NULL;
    none.line = 0u;
    none.col  = 0u;
    return none;
}

cf_bool cf_dom_write_within(const cf_dom* dom, const cf_codec* c, size_t max_depth,
                            cf_sink* out, cf_error* err) {
    (void)dom;
    (void)c;
    (void)max_depth;
    (void)out;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                        "a document tree, and this build was compiled without "
                        "CF_WITH_DOM");
}

cf_bool cfi_dom_textual(const cf_dom_node* n) {
    (void)n;
    return CF_FALSE;
}

void cfi_dom_path(const cf_dom_node* n, char* to, size_t cap) {
    (void)n;
    if (cap != 0u) {
        to[0] = '\0';
    }
}

#endif /* CF_WITH_DOM */

cf_dom* cf_dom_read(const cf_codec* c, const cf_blob* in, const cf_allocator* alloc,
                    cf_error* err) {
    return cf_dom_read_within(c, in, 0u, alloc, err);
}

cf_bool cf_dom_write(const cf_dom* dom, const cf_codec* c, cf_sink* out,
                     cf_error* err) {
    return cf_dom_write_within(dom, c, 0u, out, err);
}
