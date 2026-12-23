/*
 * stream.c - the streaming form of the two compression interfaces, and the
 * chain (Y-15b, D-196, D-197). A stream stands between the caller and the
 * method: it counts what the method takes and makes, holds it to the bound
 * before a piece is handed on, and keeps the first failure. A method with only
 * the one-call form is served whole; compress.c drains one with only the
 * streaming form.
 */

#include "compress_internal.h"

#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_compress.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#if CF_WITH_COMPRESS

/* The first room of a buffer that grows by doubling. */
#define FLOW_FIRST ((size_t)4096)

/* The other end of a stream, a source or a sink, and its first failure. */
typedef struct flow_end {
    void*    ctx;
    size_t   total;  /* bytes that passed */
    cf_bool  failed; /* `err` says how */
    cf_bool  judged; /* and in words of its own: no name goes before them */
    cf_error err;
} flow_end;

/* Bytes that grow in an arena. */
typedef struct flow_bytes {
    cf_arena*      ar;
    unsigned char* p;
    size_t         n;
    size_t         cap;
} flow_bytes;

struct cf_unpack_stream {
    const cf_unpacker*   u;
    cf_unpack_options    r;  /* resolved */
    cf_arena*            ar; /* this struct, and what a one-call form made */
    cf_read_fn           src;
    flow_end             in;
    void*                state; /* the streaming form's; NULL: `made` is served */
    const unsigned char* made;
    size_t               made_n;
    size_t               out_total;
    cf_bool              done;
    cf_bool              failed;
    cf_error             err;
};

struct cf_pack_stream {
    const cf_packer* p;
    cf_pack_options  r;
    cf_arena*        ar;
    cf_write_fn      dst;
    flow_end         out;
    void*            state; /* NULL: `held` waits for cf_pack_finish */
    flow_bytes       held;
    cf_bool          done;
    cf_bool          failed;
    cf_error         err;
};

static size_t flow_add(size_t a, size_t b) {
    return (a > CFI_SIZE_MAX - b) ? CFI_SIZE_MAX : a + b;
}

static void flow_error_init(cf_error* e) {
    memset(e, 0, sizeof *e);
    e->size = sizeof *e;
    cf_error_clear(e);
}

/* Room for one byte more at least. False: no room. */
static cf_bool flow_grow(flow_bytes* b) {
    unsigned char* p;
    size_t         cap = (b->cap == 0) ? FLOW_FIRST : b->cap;

    if (b->n < b->cap) {
        return CF_TRUE;
    }
    if (b->cap != 0) {
        if (b->cap > CFI_SIZE_MAX / 2u) {
            return CF_FALSE;
        }
        cap = b->cap * 2u;
    }
    p = (unsigned char*)cf_arena_alloc(b->ar, cap);
    if (p == NULL) {
        return CF_FALSE;
    }
    if (b->n != 0) {
        memcpy(p, b->p, b->n);
    }
    b->p   = p;
    b->cap = cap;
    return CF_TRUE;
}

static cf_bool flow_append(flow_bytes* b, const unsigned char* p, size_t n) {
    while (n != 0) {
        size_t room;

        if (!flow_grow(b)) {
            return CF_FALSE;
        }
        room = b->cap - b->n;
        if (room > n) {
            room = n;
        }
        memcpy(b->p + b->n, p, room);
        b->n += room;
        p += room;
        n -= room;
    }
    return CF_TRUE;
}

/* The failure of the other end, for the caller: its code, its reason and its
   words, after the method's name. */
static void flow_end_error(cf_error* err, const char* name, const flow_end* end) {
    if (end->judged) {
        cf_error_copy(err, &end->err);
        return;
    }
    (void)cf_error_set(err, (cf_code)end->err.code, NULL, NULL, "'%s': %s",
                       cfi_method_name(name), end->err.message);
    cf_error_place(err, end->err.reason, end->err.where.line, end->err.where.col);
}

/* An end that failed without saying how. */
static void flow_end_failed(flow_end* end, const char* what) {
    end->failed = CF_TRUE;
    if (end->err.code == CF_OK) {
        (void)cf_error_set(&end->err, CF_E_SOURCE, NULL, NULL, "%s", what);
    }
}

/* ------------------------------------------------------------------ *
 * Unpacking
 * ------------------------------------------------------------------ */

cf_bool cfi_unpack_streams(const cf_unpacker* u) {
    return (cf_bool)(u->size >= offsetof(cf_unpacker, close) + sizeof u->close &&
                     u->open != NULL && u->read != NULL && u->close != NULL);
}

/* The source as the method sees it: counted, and failed for good once. */
static long flow_source(void* ctx, unsigned char* buf, size_t cap, cf_error* err) {
    cf_unpack_stream* s   = (cf_unpack_stream*)ctx;
    long              got = -1;

    if (cap > (size_t)LONG_MAX) {
        cap = (size_t)LONG_MAX;
    }
    if (!s->in.failed) {
        got = s->src(s->in.ctx, buf, cap, &s->in.err);
        if (got < 0) {
            flow_end_failed(&s->in, "the source failed");
        } else if ((size_t)got > cap) {
            flow_end_failed(&s->in, "the source gave more than it was asked for");
        } else {
            s->in.total = flow_add(s->in.total, (size_t)got);
        }
    }
    if (s->in.failed) {
        cf_error_copy(err, &s->in.err);
        return -1;
    }
    return got;
}

/* The one-call form: the whole input, then the whole output. False with s->err
   set. */
static cf_bool flow_unpack_whole(cf_unpack_stream* s) {
    cf_error       inner = CF_ERROR_INIT;
    flow_bytes     in;
    unsigned char* made = NULL;
    cf_bool        end  = CF_FALSE;

    memset(&in, 0, sizeof in);
    in.ar = s->ar;
    while (!end) {
        long got;

        if (!flow_grow(&in)) {
            return cf_error_set(&s->err, CF_E_MEMORY, NULL, NULL,
                                "no room to unpack '%s'", cfi_method_name(s->u->name));
        }
        got = flow_source(s, in.p + in.n, in.cap - in.n, &inner);
        if (got < 0) {
            cf_error_clear(&inner);
            flow_end_error(&s->err, s->u->name, &s->in);
            return CF_FALSE;
        }
        in.n += (size_t)got;
        end = (cf_bool)(got == 0);
    }
    if (!cf_unpack(s->u, &s->r, in.p, in.n, s->ar, &made, &s->made_n, &s->err)) {
        return CF_FALSE;
    }
    s->made = made;
    return CF_TRUE;
}

static void* chain_open(const cf_unpacker* self, const cf_unpack_options* o,
                        cf_read_fn src, void* src_ctx, const cf_allocator* a,
                        cf_error* err);

/* s->err for what the method refused, `inner`. A chain's layers have said it
   in full. */
static void flow_unpack_refused(cf_unpack_stream* s, const cf_error* inner) {
    if (s->u->open == chain_open) {
        cf_error_copy(&s->err, inner);
    } else if (s->in.failed) {
        flow_end_error(&s->err, s->u->name, &s->in);
    } else {
        cfi_unpack_refused(&s->err, s->u->name, inner);
    }
}

cf_unpack_stream* cf_unpack_open(const cf_unpacker* u, const cf_unpack_options* o,
                                 cf_read_fn src, void* src_ctx, const cf_allocator* a,
                                 cf_error* err) {
    const cf_allocator* from  = (a != NULL) ? a : cf_default_allocator();
    cf_error            inner = CF_ERROR_INIT;
    cf_arena*           ar;
    cf_unpack_stream*   s;
    cf_bool             ok;

    if (u == NULL || (u->unpack == NULL && !cfi_unpack_streams(u))) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "'%s' cannot unpack",
                           cfi_method_name((u != NULL) ? u->name : NULL));
        return NULL;
    }
    if (src == NULL || from == NULL) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                           (src == NULL) ? "'%s' was given nothing to read from"
                                         : "'%s' was given no allocator",
                           cfi_method_name(u->name));
        return NULL;
    }
    ar = cf_arena_new(from, 0);
    s  = (ar != NULL) ? (cf_unpack_stream*)cf_arena_calloc(ar, sizeof *s) : NULL;
    if (s == NULL) {
        cf_arena_free(ar);
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room to unpack '%s'",
                           cfi_method_name(u->name));
        return NULL;
    }
    s->u      = u;
    s->ar     = ar;
    s->src    = src;
    s->in.ctx = src_ctx;
    flow_error_init(&s->in.err);
    flow_error_init(&s->err);
    cfi_unpack_resolve(u, o, &s->r);
    if (cfi_unpack_streams(u)) {
        s->state = u->open(u, &s->r, flow_source, s, from, &inner);
        ok       = (cf_bool)(s->state != NULL);
        if (!ok) {
            flow_unpack_refused(s, &inner);
        }
        cf_error_clear(&inner);
        /* Each layer holds its ratio to its own input, so a chain's own would
           hold the last one's output to the first one's. */
        if (u->open == chain_open) {
            s->r.max_ratio = 0;
        }
    } else {
        ok = flow_unpack_whole(s);
    }
    if (!ok) {
        cf_error_copy(err, &s->err);
        cf_unpack_close(s);
        return NULL;
    }
    return s;
}

/* One piece of the streaming form, checked. -1 with s->err set. */
static long flow_unpack_piece(cf_unpack_stream* s, unsigned char* buf, size_t cap) {
    cf_error inner = CF_ERROR_INIT;
    long     got   = s->u->read(s->state, buf, cap, &inner);
    size_t   limit;

    if (got > 0 && (size_t)got > cap) {
        (void)cf_error_set(&inner, CF_E_SOURCE, NULL, NULL,
                           "it made more than it was asked for");
        got = -1;
    }
    /* A method that calls a failed source its end has not reached the end. */
    if (got < 0 || (got == 0 && s->in.failed)) {
        flow_unpack_refused(s, &inner);
        cf_error_clear(&inner);
        return -1;
    }
    cf_error_clear(&inner);
    s->out_total = flow_add(s->out_total, (size_t)got);
    limit        = cfi_unpack_bound(&s->r, s->in.total);
    if (s->out_total > limit) {
        cfi_unpack_bomb(&s->err, s->u->name, limit, s->in.total);
        return -1;
    }
    return got;
}

long cf_unpack_read(cf_unpack_stream* s, unsigned char* buf, size_t cap,
                    cf_error* err) {
    long got = 0;

    if (s == NULL || buf == NULL || cap == 0) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                           "'%s' was given nothing to unpack into",
                           cfi_method_name((s != NULL) ? s->u->name : NULL));
        return -1;
    }
    if (cap > (size_t)LONG_MAX) {
        cap = (size_t)LONG_MAX;
    }
    if (!s->failed && !s->done) {
        if (s->state != NULL) {
            got = flow_unpack_piece(s, buf, cap);
        } else {
            size_t n = s->made_n - s->out_total;

            if (n > cap) {
                n = cap;
            }
            if (n != 0) {
                memcpy(buf, s->made + s->out_total, n);
            }
            s->out_total += n;
            got = (long)n;
        }
        s->done   = (cf_bool)(got == 0);
        s->failed = (cf_bool)(got < 0);
    }
    if (s->failed) {
        cf_error_copy(err, &s->err);
        return -1;
    }
    return got;
}

void cf_unpack_close(cf_unpack_stream* s) {
    if (s == NULL) {
        return;
    }
    if (s->state != NULL) {
        s->u->close(s->state);
    }
    cf_error_clear(&s->in.err);
    cf_error_clear(&s->err);
    cf_arena_free(s->ar);
}

/* ------------------------------------------------------------------ *
 * Packing
 * ------------------------------------------------------------------ */

cf_bool cfi_pack_streams(const cf_packer* p) {
    return (cf_bool)(p->size >= offsetof(cf_packer, close) + sizeof p->close &&
                     p->open != NULL && p->write != NULL && p->finish != NULL &&
                     p->close != NULL);
}

/* The sink as the method sees it: counted against max_size, and failed for
   good once. */
static cf_bool flow_sink(void* ctx, const unsigned char* p, size_t n, cf_error* err) {
    cf_pack_stream* s = (cf_pack_stream*)ctx;

    if (!s->out.failed) {
        s->out.total = flow_add(s->out.total, n);
        if (s->r.max_size != 0 && s->out.total > s->r.max_size) {
            (void)cf_error_set(&s->out.err, CF_E_VALIDATE, NULL, NULL,
                               "'%s' would write more than %zu bytes",
                               cfi_method_name(s->p->name), s->r.max_size);
            s->out.failed = CF_TRUE;
            s->out.judged = CF_TRUE;
        } else if (n != 0 && !s->dst(s->out.ctx, p, n, &s->out.err)) {
            flow_end_failed(&s->out, "the output was not taken");
        }
    }
    if (s->out.failed) {
        cf_error_copy(err, &s->out.err);
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* The one-call form at the end of its input. */
static cf_bool flow_pack_whole(cf_pack_stream* s) {
    unsigned char* made  = NULL;
    size_t         n     = 0;
    cf_error       inner = CF_ERROR_INIT;

    if (!cf_pack(s->p, &s->r, s->held.p, s->held.n, s->ar, &made, &n, &s->err)) {
        return CF_FALSE;
    }
    if (!flow_sink(s, made, n, &inner)) {
        cf_error_clear(&inner);
        flow_end_error(&s->err, s->p->name, &s->out);
        return CF_FALSE;
    }
    return CF_TRUE;
}

/* What the method answered, with s->err set for a refusal. */
static cf_bool flow_pack_answer(cf_pack_stream* s, cf_bool ok, cf_error* inner) {
    /* A method that ignores a failed sink has not written its output. */
    if (s->out.failed) {
        flow_end_error(&s->err, s->p->name, &s->out);
        ok = CF_FALSE;
    } else if (!ok) {
        cfi_pack_refused(&s->err, s->p->name, inner);
    }
    cf_error_clear(inner);
    return ok;
}

cf_pack_stream* cf_pack_open(const cf_packer* p, const cf_pack_options* o,
                             cf_write_fn dst, void* dst_ctx, const cf_allocator* a,
                             cf_error* err) {
    const cf_allocator* from  = (a != NULL) ? a : cf_default_allocator();
    cf_error            inner = CF_ERROR_INIT;
    cf_arena*           ar;
    cf_pack_stream*     s;

    if (p == NULL || (p->pack == NULL && !cfi_pack_streams(p))) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "'%s' cannot pack",
                           cfi_method_name((p != NULL) ? p->name : NULL));
        return NULL;
    }
    if (dst == NULL || from == NULL) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                           (dst == NULL) ? "'%s' was given nothing to write to"
                                         : "'%s' was given no allocator",
                           cfi_method_name(p->name));
        return NULL;
    }
    ar = cf_arena_new(from, 0);
    s  = (ar != NULL) ? (cf_pack_stream*)cf_arena_calloc(ar, sizeof *s) : NULL;
    if (s == NULL) {
        cf_arena_free(ar);
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room to pack '%s'",
                           cfi_method_name(p->name));
        return NULL;
    }
    s->p       = p;
    s->ar      = ar;
    s->dst     = dst;
    s->out.ctx = dst_ctx;
    s->held.ar = ar;
    flow_error_init(&s->out.err);
    flow_error_init(&s->err);
    cfi_pack_resolve(p, o, &s->r);
    if (cfi_pack_streams(p)) {
        s->state = p->open(p, &s->r, flow_sink, s, from, &inner);
        if (!flow_pack_answer(s, (cf_bool)(s->state != NULL), &inner)) {
            cf_error_copy(err, &s->err);
            cf_pack_close(s);
            return NULL;
        }
    }
    return s;
}

/* Whether the stream takes more; if not, `err` says why. */
static cf_bool flow_pack_ready(const cf_pack_stream* s, cf_error* err) {
    if (s == NULL || s->done) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                            (s == NULL) ? "'%s' was given no stream"
                                        : "'%s' was finished already",
                            cfi_method_name((s != NULL) ? s->p->name : NULL));
    }
    if (s->failed) {
        cf_error_copy(err, &s->err);
        return CF_FALSE;
    }
    return CF_TRUE;
}

cf_bool cf_pack_write(cf_pack_stream* s, const unsigned char* p, size_t n,
                      cf_error* err) {
    cf_error inner = CF_ERROR_INIT;
    cf_bool  ok;

    if (!flow_pack_ready(s, err)) {
        return CF_FALSE;
    }
    if (n == 0) {
        return CF_TRUE;
    }
    if (p == NULL) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                            "'%s' was given nothing to pack",
                            cfi_method_name(s->p->name));
    }
    if (s->state != NULL) {
        ok = flow_pack_answer(s, s->p->write(s->state, p, n, &inner), &inner);
    } else {
        ok = flow_append(&s->held, p, n);
        if (!ok) {
            (void)cf_error_set(&s->err, CF_E_MEMORY, NULL, NULL, "no room to pack '%s'",
                               cfi_method_name(s->p->name));
        }
    }
    if (!ok) {
        s->failed = CF_TRUE;
        cf_error_copy(err, &s->err);
    }
    return ok;
}

cf_bool cf_pack_finish(cf_pack_stream* s, cf_error* err) {
    cf_error inner = CF_ERROR_INIT;
    cf_bool  ok;

    if (!flow_pack_ready(s, err)) {
        return CF_FALSE;
    }
    ok        = (s->state != NULL)
                    ? flow_pack_answer(s, s->p->finish(s->state, &inner), &inner)
                    : flow_pack_whole(s);
    s->done   = ok;
    s->failed = (cf_bool)!ok;
    if (!ok) {
        cf_error_copy(err, &s->err);
    }
    return ok;
}

void cf_pack_close(cf_pack_stream* s) {
    if (s == NULL) {
        return;
    }
    if (s->state != NULL) {
        s->p->close(s->state);
    }
    cf_error_clear(&s->out.err);
    cf_error_clear(&s->err);
    cf_arena_free(s->ar);
}

/* ------------------------------------------------------------------ *
 * The one-call entry points over a method with only the streaming form
 * ------------------------------------------------------------------ */

/* The caller's arena as an allocator: nothing is given back before it goes. */
static void* flow_arena_alloc(void* ctx, size_t n) {
    return cf_arena_alloc((cf_arena*)ctx, n);
}

static void flow_arena_release(void* ctx, void* p) {
    (void)ctx;
    (void)p;
}

/* The input in memory. */
typedef struct flow_memory {
    const unsigned char* p;
    size_t               n;
} flow_memory;

static long flow_memory_read(void* ctx, unsigned char* buf, size_t cap, cf_error* err) {
    flow_memory* m = (flow_memory*)ctx;
    const size_t n = (m->n < cap) ? m->n : cap;

    (void)err;
    if (n != 0) {
        memcpy(buf, m->p, n);
        m->p += n;
        m->n -= n;
    }
    return (long)n;
}

static cf_bool flow_memory_write(void* ctx, const unsigned char* p, size_t n,
                                 cf_error* err) {
    if (!flow_append((flow_bytes*)ctx, p, n)) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for the output");
    }
    return CF_TRUE;
}

cf_bool cfi_unpack_drain(const cf_unpacker* u, const cf_unpack_options* o,
                         const unsigned char* in, size_t n, cf_arena* ar,
                         unsigned char** out, size_t* out_n, cf_error* err) {
    cf_allocator      a;
    flow_memory       from;
    flow_bytes        made;
    cf_unpack_stream* s;
    long              got = 1;

    a.alloc   = flow_arena_alloc;
    a.release = flow_arena_release;
    a.ctx     = ar;
    from.p    = in;
    from.n    = n;
    memset(&made, 0, sizeof made);
    made.ar = ar;
    s       = cf_unpack_open(u, o, flow_memory_read, &from, &a, err);
    if (s == NULL) {
        return CF_FALSE;
    }
    while (got > 0) {
        if (!flow_grow(&made)) {
            (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room to unpack '%s'",
                               cfi_method_name(u->name));
            got = -1;
        } else {
            got = cf_unpack_read(s, made.p + made.n, made.cap - made.n, err);
        }
        if (got > 0) {
            made.n += (size_t)got;
        }
    }
    cf_unpack_close(s);
    if (got < 0) {
        return CF_FALSE;
    }
    *out   = made.p;
    *out_n = made.n;
    return CF_TRUE;
}

cf_bool cfi_pack_drain(const cf_packer* p, const cf_pack_options* o,
                       const unsigned char* in, size_t n, cf_arena* ar,
                       unsigned char** out, size_t* out_n, cf_error* err) {
    cf_allocator    a;
    flow_bytes      made;
    cf_pack_stream* s;
    cf_bool         ok;

    a.alloc   = flow_arena_alloc;
    a.release = flow_arena_release;
    a.ctx     = ar;
    memset(&made, 0, sizeof made);
    made.ar = ar;
    s       = cf_pack_open(p, o, flow_memory_write, &made, &a, err);
    if (s == NULL) {
        return CF_FALSE;
    }
    ok = (cf_bool)(cf_pack_write(s, in, n, err) && cf_pack_finish(s, err));
    cf_pack_close(s);
    if (ok) {
        *out   = made.p;
        *out_n = made.n;
    }
    return ok;
}

/* ------------------------------------------------------------------ *
 * The chain
 * ------------------------------------------------------------------ */

typedef struct chain_state {
    cf_arena*          ar;
    cf_unpack_stream** layer; /* the outer bytes' first */
    size_t             n;     /* how many are open */
} chain_state;

/* What one layer makes, as the next one's source. */
static long chain_layer(void* ctx, unsigned char* buf, size_t cap, cf_error* err) {
    return cf_unpack_read((cf_unpack_stream*)ctx, buf, cap, err);
}

static void chain_close(void* state) {
    chain_state* st = (chain_state*)state;

    while (st->n > 0) {
        --st->n;
        cf_unpack_close(st->layer[st->n]);
    }
    cf_arena_free(st->ar);
}

static void* chain_open(const cf_unpacker* self, const cf_unpack_options* o,
                        cf_read_fn src, void* src_ctx, const cf_allocator* a,
                        cf_error* err) {
    const cf_unpack_chain* c  = (const cf_unpack_chain*)self->data;
    cf_arena*              ar = cf_arena_new(a, 0);
    chain_state*           st = NULL;

    if (ar != NULL && c->count <= CFI_SIZE_MAX / sizeof(cf_unpack_stream*)) {
        st = (chain_state*)cf_arena_calloc(ar, sizeof *st);
    }
    if (st != NULL) {
        st->ar = ar;
        st->layer =
            (cf_unpack_stream**)cf_arena_calloc(ar, c->count * sizeof *st->layer);
    }
    if (st == NULL || st->layer == NULL) {
        cf_arena_free(ar);
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room to unpack 'chain'");
        return NULL;
    }
    /* `o` has CF_COMPRESS_DEFAULT where the caller set nothing: the chain's
       own defaults, which each layer resolves to its method's. */
    while (st->n < c->count) {
        cf_unpack_stream* s = (st->n == 0)
                                  ? cf_unpack_open(c->list[0], o, src, src_ctx, a, err)
                                  : cf_unpack_open(c->list[st->n], o, chain_layer,
                                                   st->layer[st->n - 1], a, err);

        if (s == NULL) {
            chain_close(st);
            return NULL;
        }
        st->layer[st->n] = s;
        ++st->n;
    }
    return st;
}

/* cppcheck-suppress constParameterCallback */
static long chain_read(void* state, unsigned char* buf, size_t cap, cf_error* err) {
    const chain_state* st = (const chain_state*)state;

    return cf_unpack_read(st->layer[st->n - 1], buf, cap, err);
}

/* A chain's own defaults are CF_COMPRESS_DEFAULT, for its layers to resolve:
   they bound nothing by themselves. */
const cf_unpacker* cfi_unpack_first(const cf_unpacker* u) {
    const cf_unpacker* first = u;

    while (cfi_unpack_streams(first) && first->open == chain_open) {
        first = ((const cf_unpack_chain*)first->data)->list[0];
    }
    return first;
}

cf_bool cf_unpack_chain_init(cf_unpack_chain* c, const cf_unpacker* const* list,
                             size_t count, cf_error* err) {
    size_t i = 0;

    while (list != NULL && i < count && list[i] != NULL) {
        ++i;
    }
    if (c == NULL || count == 0 || i < count) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, NULL,
                            "a chain needs at least one method");
    }
    memset(c, 0, sizeof *c);
    c->list             = list;
    c->count            = count;
    c->as_unpacker.size = sizeof c->as_unpacker;
    c->as_unpacker.name = "chain";
    cf_unpack_options_init(&c->as_unpacker.defaults);
    c->as_unpacker.data  = c;
    c->as_unpacker.open  = chain_open;
    c->as_unpacker.read  = chain_read;
    c->as_unpacker.close = chain_close;
    return CF_TRUE;
}

#endif /* CF_WITH_COMPRESS */
