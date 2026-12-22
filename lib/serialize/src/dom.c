/*
 * dom.c - the document tree (M-14, D-179): a cf_doc_sink that keeps the
 * events as nodes, so every codec reads into it, and a walk that gives
 * them back to an encoder. C89.
 *
 * The walk is a loop over the parent links, not a recursion: the depth is
 * the reader's, up to CF_MAX_DEPTH, and a loop's frame does not grow with
 * it.
 */

#include "configforge/cf_dom.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_DOM

struct cf_dom_node {
    struct cf_dom_node* parent;
    struct cf_dom_node* first;
    struct cf_dom_node* last;
    struct cf_dom_node* next;
    const char*         name; /* NULL for the root and inside an array */
    size_t              nlen;
    cf_value            value;
    cf_loc              at;
    cf_dom_node_kind    kind;
    cf_bool             textual; /* the reader's flag, given back to an encoder */
};

struct cf_dom {
    cf_arena*    ar;
    cf_dom_node* root;
    /* While reading: the open table or array, and the last file name
       copied, so that a document's places share one copy. */
    cf_dom_node* cur;
    const char*  file_in;
    const char*  file_copy;
    cf_bool      nomem;
};

/* A node under the open one, or the root. NULL, and the tree says so when
   it is memory, for no room and for an event out of place (a second root,
   a value or an end with nothing open), which a reader does not send. */
static cf_dom_node* dom_add(cf_dom* d, cf_dom_node_kind kind, const char* name,
                            size_t n) {
    cf_dom_node* parent = d->cur;
    cf_dom_node* node;

    if (parent == NULL && (kind != CF_DOM_TABLE || d->root != NULL)) {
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
    if (parent->kind == CF_DOM_TABLE && name != NULL) {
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
    if (at->file != d->file_in) {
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
    node->value   = *v;
    node->textual = textual;
    if (v->type == CF_TYPE_TEXT) {
        const char* copy = cf_arena_dup(d->ar, v->u.t.p, v->u.t.n);

        if (copy == NULL) {
            d->nomem = CF_TRUE;
            return CF_FALSE;
        }
        node->value.u.t.p = copy;
    }
    return dom_place(d, node, at);
}

static cf_bool dom_end(void* ctx) {
    cf_dom* d = (cf_dom*)ctx;

    if (d->cur == NULL) {
        return CF_FALSE;
    }
    d->cur = d->cur->parent;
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

cf_dom* cf_dom_read(const cf_codec* c, const cf_blob* in, const cf_allocator* alloc,
                    cf_error* err) {
    cf_arena*   ar;
    cf_dom*     d;
    cf_doc_sink sink;

    if (c == NULL || in == NULL) {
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
    if (!cf_codec_decode(c, in, &sink, err)) {
        /* A sink out of room tells the reader no, and the reader's words
           for that are its own; the fault is the memory's. */
        if (d->nomem) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, in->name,
                               "no room for the document tree");
        }
        cf_arena_free(ar);
        return NULL;
    }
    if (d->root == NULL || d->cur != NULL) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, in->name,
                           "the '%s' reader left the document unfinished", c->name);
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

    if (table == NULL || table->kind != CF_DOM_TABLE || name == NULL) {
        return NULL;
    }
    for (m = table->first; m != NULL; m = m->next) {
        if (m->nlen == n && m->name != NULL && memcmp(m->name, name, n) == 0) {
            return m;
        }
    }
    return NULL;
}

cf_bool cf_dom_value(const cf_dom_node* n, cf_value* v) {
    if (n == NULL || n->kind != CF_DOM_SCALAR || v == NULL) {
        return CF_FALSE;
    }
    *v = n->value;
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

/* One node's opening event, or its value. */
static cf_bool dom_put(cf_doc_sink* s, const cf_dom_node* n) {
    if (n->kind == CF_DOM_TABLE) {
        return s->begin_table(s->ctx, n->name, n->nlen);
    }
    if (n->kind == CF_DOM_ARRAY) {
        return s->begin_array(s->ctx, n->name, n->nlen);
    }
    return s->scalar(s->ctx, n->name, n->nlen, &n->value, n->textual, &n->at);
}

/* The tree in document order: a node, then its members, then its end;
   then the next node, or the parents' ends until one has a next. */
static cf_bool dom_walk(cf_doc_sink* s, const cf_dom_node* root) {
    const cf_dom_node* n = root;

    for (;;) {
        if (!dom_put(s, n)) {
            return CF_FALSE;
        }
        if (n->kind != CF_DOM_SCALAR) {
            if (n->first != NULL) {
                n = n->first;
                continue;
            }
            if (!s->end(s->ctx)) {
                return CF_FALSE;
            }
        }
        while (n != root && n->next == NULL) {
            n = n->parent;
            if (!s->end(s->ctx)) {
                return CF_FALSE;
            }
        }
        if (n == root) {
            return CF_TRUE;
        }
        n = n->next;
    }
}

cf_bool cf_dom_write(const cf_dom* dom, const cf_codec* c, cf_sink* out,
                     cf_error* err) {
    cf_doc_sink sink;
    /* The encoder's state, on the stack as cf_emit holds it: aligned
       through the union because a char array is not aligned for a
       struct. */
    union {
        cf_i64 align;
        char   b[CF_ENCODER_STATE_MAX];
    } state;

    if (dom == NULL || dom->root == NULL || c == NULL || out == NULL) {
        return cf_error_set(
            err, CF_E_CAPABILITY, NULL, NULL,
            "a document tree is written with a tree, a codec and a sink");
    }
    if ((c->caps & CF_CODEC_WRITE) == 0u || c->encoder == NULL) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, c->name,
                            "format '%s' can be read but not written", c->name);
    }
    if (c->encoder_state_size > sizeof state.b) {
        return cf_error_set(err, CF_E_MEMORY, NULL, c->name,
                            "no room for the '%s' encoder", c->name);
    }
    (void)memset(&sink, 0, sizeof sink);
    if (!c->encoder(out, state.b, &sink)) {
        return cf_error_set(err, CF_E_MEMORY, NULL, c->name, "the '%s' encoder refused",
                            c->name);
    }
    if (!dom_walk(&sink, dom->root)) {
        return cf_error_set(err, CF_E_SOURCE, NULL, c->name,
                            "the '%s' encoder refused the document", c->name);
    }
    return CF_TRUE;
}

#else /* !CF_WITH_DOM */

/* Compiled out: the functions stay, so a program links, and the two that
   do work say which option they need (cmake/ConfigForgeOptions.cmake). */

cf_dom* cf_dom_read(const cf_codec* c, const cf_blob* in, const cf_allocator* alloc,
                    cf_error* err) {
    (void)c;
    (void)in;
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

cf_bool cf_dom_write(const cf_dom* dom, const cf_codec* c, cf_sink* out,
                     cf_error* err) {
    (void)dom;
    (void)c;
    (void)out;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                        "a document tree, and this build was compiled without "
                        "CF_WITH_DOM");
}

#endif /* CF_WITH_DOM */
