/*
 * lazy.c - the structure of a document, and values read when asked for
 * (M-15, D-180). C89.
 *
 * The index is an array of 8-byte entries in document order: a container's
 * entry, then what it holds, a name before each member. Each entry knows the
 * one after all it holds, so a table's members are walked without looking
 * into them. json.c and cbor.c find the entries and read the values.
 */

#include "configforge/cf_lazy.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_encoding.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "lazy_internal.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_LAZY

#define LAZY_ENTRIES_MAX 0x3FFFFFFFu

enum { LAZY_JSON = 0, LAZY_JSON5 = 1, LAZY_CBOR = 2, LAZY_NONE = 3 };

struct cf_lazy {
    cf_arena*       ar; /* itself, and the decoded texts */
    cf_allocator    alloc;
    cf_blob         in;
    int             format;
    cfi_lazy_entry* e;
};

static cf_bool lazy_no_room(cf_error* err, const char* name) {
    return cf_error_set(err, CF_E_MEMORY, NULL, name,
                        "no room for the document's index");
}

/* How many entries to make room for when the one at `at` finds none: twice
   as many near the document's start, and from there what the rest holds at the
   bytes an entry has taken so far. A large index is then copied once or twice
   and not twenty times, each into memory not touched before. Never more than
   an entry a byte. */
static size_t lazy_room(const cfi_lazy_index* ix, size_t at) {
    const size_t rest = (at < ix->len) ? (ix->len - at) : 1u;
    size_t       more = (ix->n != 0u) ? ix->n : 64u;

    if ((at >= 4096u) && (ix->n != 0u)) {
        const size_t each = at / ix->n;

        more = (rest / ((each != 0u) ? each : 1u)) + (ix->n / 8u);
        if (more < (ix->n / 2u)) {
            more = ix->n / 2u; /* denser than it was: still a share of it */
        }
    }
    return ix->n + ((more < rest) ? more : rest);
}

static cf_bool lazy_grow(cfi_lazy_index* ix, size_t at) {
    const size_t    cap = lazy_room(ix, at);
    cfi_lazy_entry* e   = NULL;

    if (cap <= (((size_t)-1) / sizeof *e)) {
        e = (cfi_lazy_entry*)ix->alloc->alloc(ix->alloc->ctx, cap * sizeof *e);
    }
    if (e == NULL) {
        return lazy_no_room(ix->err, ix->name);
    }
    if (ix->e != NULL) {
        (void)memcpy(e, ix->e, ix->n * sizeof *e);
        ix->alloc->release(ix->alloc->ctx, ix->e);
    }
    ix->e   = e;
    ix->cap = cap;
    return CF_TRUE;
}

cf_bool cfi_lazy_add(cfi_lazy_index* ix, unsigned kind, size_t at) {
    if (ix == NULL) {
        return CF_TRUE;
    }
    if (ix->n >= (size_t)LAZY_ENTRIES_MAX) {
        (void)cf_error_set(ix->err, CF_E_SOURCE, NULL, ix->name,
                           "the document has more values than a lazy read counts");
        cf_error_place_at(ix->err, CF_REASON_BUDGET, 0, 0, at);
        return CF_FALSE;
    }
    if ((ix->n == ix->cap) && !lazy_grow(ix, at)) {
        return CF_FALSE;
    }
    if (kind < (unsigned)CFI_LAZY_SCALAR) {
        ++ix->depth; /* the reader has refused what is too deep */
        ix->open[ix->depth] = (cf_u32)ix->n;
    }
    ix->e[ix->n].at = (cf_u32)at;
    ++ix->n;
    ix->e[ix->n - 1u].link = ((cf_u32)ix->n << 2) | (cf_u32)kind;
    return CF_TRUE;
}

void cfi_lazy_close(cfi_lazy_index* ix) {
    if (ix != NULL) {
        cfi_lazy_entry* e = &ix->e[ix->open[ix->depth]];

        e->link = ((cf_u32)ix->n << 2) | (e->link & 3u);
        --ix->depth;
    }
}

/* One value. */
static cf_bool lazy_got(void* ctx, const char* name, size_t n, const cf_value* v,
                        cf_bool textual, const cf_loc* at) {
    cfi_lazy_got* g = (cfi_lazy_got*)ctx;

    (void)name;
    (void)n;
    (void)textual;
    (void)at;
    g->v = *v;
    if ((v->type == CF_TYPE_TEXT) && !g->slice && (v->u.t.p != g->kept)) {
        const char* copy = cf_arena_dup(g->ar, v->u.t.p, v->u.t.n);

        if (copy == NULL) {
            g->full = CF_TRUE;
            return CF_FALSE;
        }
        cf_value_text(&g->v, copy, v->u.t.n);
    }
    return CF_TRUE;
}

static char* lazy_text(void* ctx, size_t n) {
    cfi_lazy_got* g = (cfi_lazy_got*)ctx;

    g->kept = (char*)cf_arena_alloc(g->ar, n);
    g->full = (g->kept == NULL) ? CF_TRUE : CF_FALSE;
    return g->kept;
}

void cfi_lazy_sink(cfi_lazy_got* g, cf_arena* ar, cf_doc_sink* out) {
    (void)memset(g, 0, sizeof *g);
    g->ar = ar;
    (void)memset(out, 0, sizeof *out);
    out->size         = sizeof *out;
    out->ctx          = g;
    out->scalar       = lazy_got;
    out->reserve_text = lazy_text;
}

/* Which of the built-in codecs it is: one of a program's own reads its own
   format, whatever its name. */
static int lazy_format(const cf_codec* c) {
    int format = LAZY_NONE;

    if (c != NULL) {
        if (c == cf_codec_by_name("json")) {
            format = LAZY_JSON;
        } else if (c == cf_codec_by_name("json5")) {
            format = LAZY_JSON5;
        } else if (c == cf_codec_by_name("cbor")) {
            format = LAZY_CBOR;
        } else {
            /* not one that is read lazily */
        }
    }
    return format;
}

static cf_bool lazy_index(const cf_lazy* z, cfi_lazy_index* ix, cf_error* err) {
    cf_bool ok = CF_FALSE;

#if CF_WITH_JSON
    if (z->format != LAZY_CBOR) {
        ok = (cf_encoding_check(z->in.name, z->in.p, z->in.n, err) &&
              cfi_json_lazy_index(
                  &z->in, (z->format == LAZY_JSON5) ? CF_TRUE : CF_FALSE, ix, err))
                 ? CF_TRUE
                 : CF_FALSE;
    }
#endif
#if CF_WITH_CBOR
    if (z->format == LAZY_CBOR) {
        ok = cfi_cbor_lazy_index(&z->in, ix, err);
    }
#endif
    (void)z;
    (void)ix;
    (void)err;
    return ok;
}

cf_lazy* cf_lazy_open(const cf_codec* c, const cf_blob* in, const cf_allocator* alloc,
                      cf_error* err) {
    const cf_allocator* al     = (alloc != NULL) ? alloc : cf_default_allocator();
    const int           format = lazy_format(c);
    cfi_lazy_index*     ix;
    cf_arena*           ar;
    cf_lazy*            z;

    if ((c == NULL) || (in == NULL) || (format == LAZY_NONE)) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, (in != NULL) ? in->name : NULL,
                           "lazy reading is for JSON and CBOR; '%s' is read with "
                           "cf_codec_decode",
                           ((c != NULL) && (c->name != NULL)) ? c->name : "");
        return NULL;
    }
    /* Two shifts: a size_t of 32 bits has no comparison with 4 GiB to make. */
    if (((in->n >> 16) >> 16) != 0u) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, in->name,
                           "a lazy read is of less than 4 GiB");
        cf_error_place_at(err, CF_REASON_BUDGET, 0, 0, 0);
        return NULL;
    }
    ar = (al != NULL) ? cf_arena_new(al, 0) : NULL;
    if (ar == NULL) {
        (void)lazy_no_room(err, in->name);
        return NULL;
    }
    z  = (cf_lazy*)cf_arena_calloc(ar, sizeof *z);
    ix = (cfi_lazy_index*)cf_arena_calloc(ar, sizeof *ix);
    if ((z != NULL) && (ix != NULL)) {
        z->ar     = ar;
        z->alloc  = *al;
        z->in     = *in;
        z->format = format;
        if (in->name != NULL) {
            z->in.name = cf_arena_dup(ar, in->name, strlen(in->name));
        }
        ix->alloc = &z->alloc;
        ix->name  = in->name;
        ix->len   = in->n;
        ix->err   = err;
    }
    if ((z == NULL) || (ix == NULL) || ((in->name != NULL) && (z->in.name == NULL))) {
        (void)lazy_no_room(err, in->name);
        cf_arena_free(ar);
        return NULL;
    }
    if (!lazy_index(z, ix, err)) {
        if (ix->e != NULL) {
            al->release(al->ctx, ix->e);
        }
        cf_arena_free(ar);
        return NULL;
    }
    z->e = ix->e;
    return z;
}

void cf_lazy_free(cf_lazy* z) {
    if (z != NULL) {
        z->alloc.release(z->alloc.ctx, z->e);
        cf_arena_free(z->ar);
    }
}

static unsigned lazy_what(const cf_lazy* z, cf_u32 at) {
    return (unsigned)(z->e[at].link & 3u);
}

static cf_u32 lazy_after(const cf_lazy* z, cf_u32 at) {
    return z->e[at].link >> 2;
}

/* The member whose name, or the element, is at `at`, before `end`. */
static cf_bool lazy_ref(const cf_lazy* z, cf_u32 at, cf_u32 end, cf_lazy_ref* out) {
    if (at >= end) {
        return CF_FALSE;
    }
    out->doc = z;
    out->at  = at + ((lazy_what(z, at) == (unsigned)CFI_LAZY_NAME) ? 1u : 0u);
    out->end = end;
    return CF_TRUE;
}

cf_lazy_ref cf_lazy_root(const cf_lazy* z) {
    cf_lazy_ref r;

    r.doc = z;
    r.at  = 0u;
    r.end = (z != NULL) ? lazy_after(z, 0u) : 0u;
    return r;
}

cf_dom_node_kind cf_lazy_kind(cf_lazy_ref r) {
    cf_dom_node_kind kind = CF_DOM_SCALAR;

    if (r.doc != NULL) {
        const unsigned what = lazy_what(r.doc, r.at);

        if (what == (unsigned)CFI_LAZY_TABLE) {
            kind = CF_DOM_TABLE;
        } else if (what == (unsigned)CFI_LAZY_ARRAY) {
            kind = CF_DOM_ARRAY;
        } else {
            /* a value */
        }
    }
    return kind;
}

static cf_bool lazy_named(const cf_lazy* z, cf_u32 at, const char* name, size_t n) {
    cf_bool is = CF_FALSE;

#if CF_WITH_JSON
    if (z->format != LAZY_CBOR) {
        is = cfi_json_lazy_named(&z->in, (z->format == LAZY_JSON5) ? CF_TRUE : CF_FALSE,
                                 (size_t)z->e[at].at, name, n);
    }
#endif
#if CF_WITH_CBOR
    if (z->format == LAZY_CBOR) {
        is = cfi_cbor_lazy_named(&z->in, (size_t)z->e[at].at, name, n);
    }
#endif
    (void)z;
    (void)at;
    (void)name;
    (void)n;
    return is;
}

cf_bool cf_lazy_member(cf_lazy_ref table, const char* name, size_t n,
                       cf_lazy_ref* out) {
    cf_u32 at;
    cf_u32 end;

    if ((table.doc == NULL) || (name == NULL) || (out == NULL) ||
        (cf_lazy_kind(table) != CF_DOM_TABLE)) {
        return CF_FALSE;
    }
    at  = table.at + 1u;
    end = lazy_after(table.doc, table.at);
    while ((at < end) && !lazy_named(table.doc, at, name, n)) {
        at = lazy_after(table.doc, at + 1u);
    }
    return lazy_ref(table.doc, at, end, out);
}

cf_bool cf_lazy_element(cf_lazy_ref r, size_t i, cf_lazy_ref* out) {
    cf_u32 name;
    cf_u32 at;
    cf_u32 end;
    size_t k = i;

    if ((r.doc == NULL) || (out == NULL) || (cf_lazy_kind(r) == CF_DOM_SCALAR)) {
        return CF_FALSE;
    }
    name = (cf_lazy_kind(r) == CF_DOM_TABLE) ? 1u : 0u;
    at   = r.at + 1u;
    end  = lazy_after(r.doc, r.at);
    while ((at < end) && (k != 0u)) {
        at = lazy_after(r.doc, at + name);
        --k;
    }
    return lazy_ref(r.doc, at, end, out);
}

cf_bool cf_lazy_next(cf_lazy_ref r, cf_lazy_ref* out) {
    return ((r.doc != NULL) && (out != NULL) &&
            lazy_ref(r.doc, lazy_after(r.doc, r.at), r.end, out))
               ? CF_TRUE
               : CF_FALSE;
}

size_t cf_lazy_name(cf_lazy_ref r, char* buf, size_t cap) {
    size_t n = 0;

    if ((r.doc != NULL) && (r.at != 0u) &&
        (lazy_what(r.doc, r.at - 1u) == (unsigned)CFI_LAZY_NAME)) {
        const cf_lazy* z    = r.doc;
        const size_t   at   = (size_t)z->e[r.at - 1u].at;
        const size_t   room = (buf != NULL) ? cap : 0u;

#if CF_WITH_JSON
        if (z->format != LAZY_CBOR) {
            n = cfi_json_lazy_name(
                &z->in, (z->format == LAZY_JSON5) ? CF_TRUE : CF_FALSE, at, buf, room);
        }
#endif
#if CF_WITH_CBOR
        if (z->format == LAZY_CBOR) {
            n = cfi_cbor_lazy_name(&z->in, at, buf, room);
        }
#endif
        (void)at;
        (void)room;
    }
    return n;
}

size_t cf_lazy_count(cf_lazy_ref r) {
    size_t n = 0;

    if ((r.doc != NULL) && (cf_lazy_kind(r) != CF_DOM_SCALAR)) {
        const cf_u32 end  = lazy_after(r.doc, r.at);
        const cf_u32 name = (cf_lazy_kind(r) == CF_DOM_TABLE) ? 1u : 0u;
        cf_u32       at   = r.at + 1u;

        while (at < end) {
            at = lazy_after(r.doc, at + name);
            ++n;
        }
    }
    return n;
}

cf_bool cf_lazy_value(cf_lazy_ref r, cf_value* v, cf_error* err) {
    const cf_lazy* z  = r.doc;
    cf_bool        ok = CF_FALSE;
    cf_value       got;

    if ((z == NULL) || (v == NULL) ||
        (lazy_what(z, r.at) != (unsigned)CFI_LAZY_SCALAR)) {
        return cf_error_set(err, CF_E_CONVERT, NULL, (z != NULL) ? z->in.name : NULL,
                            ((z == NULL) || (v == NULL))
                                ? "there is no value here"
                                : "a table or an array, and a value was asked for");
    }
    cf_value_null(&got);
#if CF_WITH_JSON
    if (z->format != LAZY_CBOR) {
        /* The document is a table, so a value has an entry before it. */
        ok = cfi_json_lazy_value(
            &z->in, (z->format == LAZY_JSON5) ? CF_TRUE : CF_FALSE,
            (size_t)z->e[r.at].at,
            (lazy_what(z, r.at - 1u) == (unsigned)CFI_LAZY_NAME) ? CF_TRUE : CF_FALSE,
            z->ar, &got, err);
    }
#endif
#if CF_WITH_CBOR
    if (z->format == LAZY_CBOR) {
        ok = cfi_cbor_lazy_value(&z->in, (size_t)z->e[r.at].at, z->ar, &got, err);
    }
#endif
    if (ok != CF_FALSE) {
        *v = got;
    }
    return ok;
}

#else /* !CF_WITH_LAZY */

cf_lazy* cf_lazy_open(const cf_codec* c, const cf_blob* in, const cf_allocator* alloc,
                      cf_error* err) {
    (void)c;
    (void)in;
    (void)alloc;
    (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                       "lazy reading, and this build was compiled without "
                       "CF_WITH_LAZY");
    return NULL;
}

void cf_lazy_free(cf_lazy* z) {
    (void)z;
}

cf_lazy_ref cf_lazy_root(const cf_lazy* z) {
    cf_lazy_ref r;

    (void)z;
    (void)memset(&r, 0, sizeof r);
    return r;
}

cf_dom_node_kind cf_lazy_kind(cf_lazy_ref r) {
    (void)r;
    return CF_DOM_SCALAR;
}

cf_bool cf_lazy_member(cf_lazy_ref table, const char* name, size_t n,
                       cf_lazy_ref* out) {
    (void)table;
    (void)name;
    (void)n;
    (void)out;
    return CF_FALSE;
}

cf_bool cf_lazy_element(cf_lazy_ref r, size_t i, cf_lazy_ref* out) {
    (void)r;
    (void)i;
    (void)out;
    return CF_FALSE;
}

cf_bool cf_lazy_next(cf_lazy_ref r, cf_lazy_ref* out) {
    (void)r;
    (void)out;
    return CF_FALSE;
}

size_t cf_lazy_name(cf_lazy_ref r, char* buf, size_t cap) {
    (void)r;
    (void)buf;
    (void)cap;
    return 0;
}

size_t cf_lazy_count(cf_lazy_ref r) {
    (void)r;
    return 0;
}

cf_bool cf_lazy_value(cf_lazy_ref r, cf_value* v, cf_error* err) {
    (void)r;
    (void)v;
    return cf_error_set(err, CF_E_CONVERT, NULL, NULL, "there is no value here");
}

#endif /* CF_WITH_LAZY */
