/*
 * test_compress_stream.c - the streaming form and the chain (Y-15b, D-196,
 * D-197), proved from outside with methods of the test's own: the run-length
 * form of test_compress.c read and written in steps, "RL" and then
 * <byte><count> pairs. Its source gives three bytes at a time, so that a pair
 * is cut in the middle.
 */

#include <configforge/cf_compress.h>

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "cf_oom.h"
#include "cf_test.h"

/* ---- the method, in steps ------------------------------------------- */

typedef struct rs_state {
    const cf_allocator* a;
    cf_read_fn          src;
    void*               ctx;
    unsigned char       pair[2];
    size_t              have; /* bytes of the pair, or of the mark */
    cf_bool             marked;
    size_t              left; /* of the run being written */
} rs_state;

static void* rs_open(const cf_unpacker* self, const cf_unpack_options* o,
                     cf_read_fn src, void* ctx, const cf_allocator* a, cf_error* err) {
    rs_state* s = (rs_state*)a->alloc(a->ctx, sizeof *s);

    (void)self;
    (void)o;
    if (s == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room");
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->a   = a;
    s->src = src;
    s->ctx = ctx;
    return s;
}

/* The next two bytes: 1, 0 at the end, -1. */
static int rs_pair(rs_state* s, cf_error* err) {
    while (s->have < 2) {
        long got = s->src(s->ctx, s->pair + s->have, 2 - s->have, err);

        if (got < 0) {
            return -1;
        }
        if (got == 0) {
            if (s->have != 0 || !s->marked) {
                (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                                   s->marked ? "a pair is cut short" : "no RL mark");
                return -1;
            }
            return 0;
        }
        s->have += (size_t)got;
    }
    s->have = 0;
    return 1;
}

static long rs_read(void* state, unsigned char* buf, size_t cap, cf_error* err) {
    rs_state* s = (rs_state*)state;

    while (s->left == 0) {
        int rc = rs_pair(s, err);

        if (rc <= 0) {
            return rc;
        }
        if (!s->marked) {
            if (s->pair[0] != 'R' || s->pair[1] != 'L') {
                (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "no RL mark");
                return -1;
            }
            s->marked = CF_TRUE;
        } else {
            s->left = s->pair[1];
        }
    }
    if (cap > s->left) {
        cap = s->left;
    }
    memset(buf, s->pair[0], cap);
    s->left -= cap;
    return (long)cap;
}

static void rs_close(void* state) {
    rs_state* s = (rs_state*)state;

    s->a->release(s->a->ctx, s);
}

typedef struct ps_state {
    const cf_allocator* a;
    cf_write_fn         dst;
    void*               ctx;
    unsigned char       byte;
    size_t              run;
} ps_state;

static void* ps_open(const cf_packer* self, const cf_pack_options* o, cf_write_fn dst,
                     void* ctx, const cf_allocator* a, cf_error* err) {
    ps_state* s = (ps_state*)a->alloc(a->ctx, sizeof *s);

    (void)self;
    (void)o;
    if (s == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room");
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->a   = a;
    s->dst = dst;
    s->ctx = ctx;
    if (!dst(ctx, (const unsigned char*)"RL", 2, err)) {
        a->release(a->ctx, s);
        return NULL;
    }
    return s;
}

static cf_bool ps_flush(ps_state* s, cf_error* err) {
    unsigned char pair[2];

    if (s->run == 0) {
        return CF_TRUE;
    }
    pair[0] = s->byte;
    pair[1] = (unsigned char)s->run;
    s->run  = 0;
    return s->dst(s->ctx, pair, 2, err);
}

static cf_bool ps_write(void* state, const unsigned char* p, size_t n, cf_error* err) {
    ps_state* s = (ps_state*)state;
    size_t    i;

    for (i = 0; i < n; ++i) {
        if ((s->run == 255 || p[i] != s->byte) && !ps_flush(s, err)) {
            return CF_FALSE;
        }
        s->byte = p[i];
        ++s->run;
    }
    return CF_TRUE;
}

static cf_bool ps_finish(void* state, cf_error* err) {
    return ps_flush((ps_state*)state, err);
}

static void ps_close(void* state) {
    ps_state* s = (ps_state*)state;

    s->a->release(s->a->ctx, s);
}

/* The same method in one call. */
static cf_bool one_unpack(const cf_unpacker* self, const cf_unpack_options* o,
                          const unsigned char* in, size_t n, size_t limit, cf_arena* ar,
                          unsigned char** out, size_t* out_n, cf_error* err) {
    unsigned char* p;
    size_t         i, w = 0;

    (void)self;
    (void)o;
    if (n < 2 || n % 2 != 0 || in[0] != 'R' || in[1] != 'L') {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "no RL mark");
    }
    for (i = 2; i < n; i += 2) {
        w += in[i + 1];
    }
    p = (unsigned char*)cf_arena_alloc(ar, w + 1);
    if (p == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room");
    }
    w = 0;
    for (i = 2; i < n && w <= limit; i += 2) {
        memset(p + w, in[i], in[i + 1]);
        w += in[i + 1];
    }
    *out   = p;
    *out_n = w;
    return CF_TRUE;
}

static cf_bool one_pack(const cf_packer* self, const cf_pack_options* o,
                        const unsigned char* in, size_t n, cf_arena* ar,
                        unsigned char** out, size_t* out_n, cf_error* err) {
    unsigned char* p = (unsigned char*)cf_arena_alloc(ar, 2u + 2u * n);
    size_t         i = 0, w = 2;

    (void)self;
    (void)o;
    if (p == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room");
    }
    p[0] = 'R';
    p[1] = 'L';
    while (i < n) {
        size_t run = 1;

        while (i + run < n && in[i + run] == in[i] && run < 255u) {
            ++run;
        }
        p[w++] = in[i];
        p[w++] = (unsigned char)run;
        i += run;
    }
    *out   = p;
    *out_n = w;
    return CF_TRUE;
}

/* What a value's `size` leaves out must not be called. */
static void* never_open(const cf_unpacker* self, const cf_unpack_options* o,
                        cf_read_fn src, void* ctx, const cf_allocator* a,
                        cf_error* err) {
    (void)self;
    (void)o;
    (void)src;
    (void)ctx;
    (void)a;
    (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "opened past its size");
    return NULL;
}

#define DEFAULTS                                                                       \
    {sizeof(cf_unpack_options), CF_UNPACK_DEFAULT_MAX, CF_UNPACK_DEFAULT_RATIO,        \
     CF_UNPACK_DEFAULT_FLOOR, 0}

static const cf_unpacker steps = {sizeof(cf_unpacker),
                                  "steps",
                                  NULL,
                                  NULL,
                                  0,
                                  DEFAULTS,
                                  NULL,
                                  NULL,
                                  rs_open,
                                  rs_read,
                                  rs_close};
static const cf_unpacker once = {sizeof(cf_unpacker), "once", NULL, NULL, 0,   DEFAULTS,
                                 one_unpack,          NULL,   NULL, NULL, NULL};
/* A value from before the streaming form: what is past `size` is not read. */
static const cf_unpacker older      = {offsetof(cf_unpacker, open),
                                       "older",
                                       NULL,
                                       NULL,
                                       0,
                                       DEFAULTS,
                                       one_unpack,
                                       NULL,
                                       never_open,
                                       rs_read,
                                       rs_close};
static const cf_packer   pack_steps = {sizeof(cf_packer),
                                       "steps",
                                       NULL,
                                       {sizeof(cf_pack_options), -1, 0, 0},
                                       NULL,
                                       NULL,
                                       ps_open,
                                       ps_write,
                                       ps_finish,
                                       ps_close};
static const cf_packer   pack_once  = {sizeof(cf_packer),
                                       "once",
                                       NULL,
                                       {sizeof(cf_pack_options), -1, 0, 0},
                                       one_pack,
                                       NULL,
                                       NULL,
                                       NULL,
                                       NULL,
                                       NULL};

/* ---- the ends -------------------------------------------------------- */

typedef struct feed {
    const unsigned char* p;
    size_t               n;
    size_t               at;
    size_t               fail_at; /* 0: never */
} feed;

/* Three bytes at a time. */
static long feed_read(void* ctx, unsigned char* buf, size_t cap, cf_error* err) {
    feed*  f = (feed*)ctx;
    size_t n = f->n - f->at;

    if (f->fail_at != 0 && f->at >= f->fail_at) {
        (void)cf_error_set(err, CF_E_VALIDATE, NULL, NULL, "the disk is gone");
        return -1;
    }
    n = (n > 3) ? 3 : n;
    n = (n > cap) ? cap : n;
    if (n != 0) {
        memcpy(buf, f->p + f->at, n);
    }
    f->at += n;
    return (long)n;
}

static feed feed_of(const unsigned char* p, size_t n) {
    feed f;

    f.p       = p;
    f.n       = n;
    f.at      = 0;
    f.fail_at = 0;
    return f;
}

typedef struct tank {
    unsigned char p[8192];
    size_t        n;
    size_t        room;
} tank;

static cf_bool tank_write(void* ctx, const unsigned char* p, size_t n, cf_error* err) {
    tank* t = (tank*)ctx;

    if (n > t->room - t->n) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "the tank is full");
    }
    memcpy(t->p + t->n, p, n);
    t->n += n;
    return CF_TRUE;
}

/* Read to the end, `cap` bytes at a time. -1 when refused. */
static long drain(cf_unpack_stream* s, unsigned char* out, size_t cap, size_t step,
                  cf_error* err) {
    size_t n = 0;

    for (;;) {
        long got = cf_unpack_read(s, out + n, (step < cap - n) ? step : cap - n, err);

        if (got <= 0) {
            return (got < 0) ? -1 : (long)n;
        }
        n += (size_t)got;
        if (n == cap) {
            return -1;
        }
    }
}

static const unsigned char rl[]     = {'R', 'L', 'a', 200, 'b', 3, 'c', 1, 'd', 255};
static const size_t        rl_plain = 200 + 3 + 1 + 255;

/* ---- the cases ------------------------------------------------------- */

/* (a), (b) Either form, opened or in one call, gives the same bytes. */
static void test_unpack(void) {
    static unsigned char out[1024];
    const cf_unpacker*   all[3];
    cf_error             err  = CF_ERROR_INIT;
    cf_arena*            ar   = cf_arena_new(NULL, 0);
    unsigned char*       want = NULL;
    size_t               n    = 0, i, step;

    all[0] = &steps;
    all[1] = &once;
    all[2] = &older;
    if (ar == NULL || !cf_unpack(&once, NULL, rl, sizeof rl, ar, &want, &n, &err)) {
        check(0, "the one-call result");
        cf_arena_free(ar);
        return;
    }
    check(n == rl_plain, "the one-call result's length");
    for (i = 0; i < 3; ++i) {
        for (step = 1; step < 500; step += 83) {
            feed              f = feed_of(rl, sizeof rl);
            cf_unpack_stream* s =
                cf_unpack_open(all[i], NULL, feed_read, &f, NULL, &err);
            unsigned char one;

            check(s != NULL && drain(s, out, sizeof out, step, &err) == (long)n &&
                      memcmp(out, want, n) == 0,
                  "a stream gives the one-call bytes");
            check(s != NULL && cf_unpack_read(s, &one, 1, &err) == 0,
                  "and stays at its end");
            cf_unpack_close(s);
        }
    }
    {
        unsigned char* got = NULL;
        size_t         m   = 0;

        check(cf_unpack(&steps, NULL, rl, sizeof rl, ar, &got, &m, &err) && m == n &&
                  memcmp(got, want, n) == 0,
              "cf_unpack over a method with only the streaming form");
        check(cf_unpack(&steps, NULL, rl, 2, ar, &got, &m, &err) && m == 0,
              "and nothing out of nothing");
        check(!cf_unpack(&steps, NULL, rl, 5, ar, &got, &m, &err) &&
                  err.reason == CF_REASON_UNPACK_CORRUPT,
              "and a damaged one refused");
        check_text(err.message, "'steps' is damaged: a pair is cut short",
                   "in the method's words");
    }
    cf_unpack_close(NULL);
    cf_arena_free(ar);
}

/* (c) The bound as it flows. */
static void test_bomb(void) {
    static unsigned char in[600002];
    static unsigned char out[4096];
    cf_error             err = CF_ERROR_INIT;
    cf_unpack_options    o;
    feed                 f = feed_of(in, sizeof in);
    cf_unpack_stream*    s;
    size_t               total = 0, i;
    long                 got   = 1;

    in[0] = 'R';
    in[1] = 'L';
    for (i = 2; i < sizeof in; i += 2) {
        in[i]     = 'x';
        in[i + 1] = 255u;
    }
    s = cf_unpack_open(&steps, NULL, feed_read, &f, NULL, &err);
    while (s != NULL && got > 0) {
        got = cf_unpack_read(s, out, sizeof out, &err);
        if (got > 0) {
            total += (size_t)got;
        }
    }
    check(got == -1 && err.code == CF_E_SOURCE && err.reason == CF_REASON_UNPACK_BOMB,
          "a bomb is refused");
    check(f.at < 30000u, "long before its end");
    check(total <= 64u * f.at + 1048576u && total + 255u > 64u * f.at + 1048576u,
          "at the bound for the bytes taken so far");
    {
        char want[160];

        (void)cf_fmt(want, sizeof want,
                     "'steps' would make more than %zu bytes (the bound for %zu "
                     "compressed bytes)",
                     (size_t)(64u * f.at + 1048576u), f.at);
        check_text(err.message, want, "named for those bytes");
    }
    cf_unpack_close(s);
    f = feed_of(rl, sizeof rl);
    cf_unpack_options_init(&o);
    o.max_size = 200;
    s          = cf_unpack_open(&steps, &o, feed_read, &f, NULL, &err);
    check(s != NULL && cf_unpack_read(s, out, sizeof out, &err) == 200,
          "max_size lets its own number through");
    check(s != NULL && cf_unpack_read(s, out, sizeof out, &err) == -1 &&
              err.reason == CF_REASON_UNPACK_BOMB,
          "and no more");
    cf_unpack_close(s);
}

/* (d) Pieces of any size make cf_pack's bytes; the sink's refusals. */
static void test_pack(void) {
    static const size_t  piece[] = {1, 7, 1000};
    static unsigned char in[3000];
    static tank          t;
    const cf_packer*     both[2];
    cf_error             err  = CF_ERROR_INIT;
    cf_arena*            ar   = cf_arena_new(NULL, 0);
    unsigned char*       want = NULL;
    size_t               n    = 0, i, k;
    cf_pack_options      o;
    cf_pack_stream*      s;

    both[0] = &pack_steps;
    both[1] = &pack_once;
    for (i = 0; i < sizeof in; ++i) {
        in[i] = (unsigned char)('a' + (i / 300) + (i % 97 == 0));
    }
    if (ar == NULL || !cf_pack(&pack_once, NULL, in, sizeof in, ar, &want, &n, &err)) {
        check(0, "the one-call packing");
        cf_arena_free(ar);
        return;
    }
    for (k = 0; k < 6; ++k) {
        size_t  at = 0, len;
        cf_bool ok;

        t.n    = 0;
        t.room = sizeof t.p;
        s      = cf_pack_open(both[k / 3], NULL, tank_write, &t, NULL, &err);
        ok     = (cf_bool)(s != NULL);
        while (ok && at < sizeof in) {
            len = piece[k % 3];
            len = (len > sizeof in - at) ? sizeof in - at : len;
            ok  = cf_pack_write(s, in + at, len, &err);
            at += len;
        }
        check(ok && cf_pack_write(s, NULL, 0, &err) && cf_pack_finish(s, &err) &&
                  t.n == n && memcmp(t.p, want, n) == 0,
              "the pieces make the whole's bytes");
        check(s != NULL && !cf_pack_finish(s, &err) && err.code == CF_E_CAPABILITY,
              "and it is finished once");
        cf_pack_close(s);
        /* The sink refuses. */
        t.n    = 0;
        t.room = 5;
        s      = cf_pack_open(both[k / 3], NULL, tank_write, &t, NULL, &err);
        check(s != NULL &&
                  !(cf_pack_write(s, in, sizeof in, &err) && cf_pack_finish(s, &err)),
              "a full sink is a failure");
        has(err.message, "': the tank is full", "in the sink's words");
        cf_error_clear(&err);
        check(s != NULL && !cf_pack_write(s, in, 1, &err) && err.code == CF_E_SOURCE,
              "and stays one");
        cf_pack_close(s);
        /* max_size, before the byte that is too much is written. */
        t.n    = 0;
        t.room = sizeof t.p;
        cf_pack_options_init(&o);
        o.max_size = 9;
        s          = cf_pack_open(both[k / 3], &o, tank_write, &t, NULL, &err);
        check(s != NULL &&
                  !(cf_pack_write(s, in, sizeof in, &err) && cf_pack_finish(s, &err)) &&
                  err.code == CF_E_VALIDATE && t.n <= 9,
              "past max_size nothing is written");
        has(err.message, "' would write more than 9 bytes", "as cf_pack says it");
        cf_pack_close(s);
    }
    {
        unsigned char* got = NULL;
        size_t         m   = 0;

        check(cf_pack(&pack_steps, NULL, in, sizeof in, ar, &got, &m, &err) && m == n &&
                  memcmp(got, want, n) == 0,
              "cf_pack over a method with only the streaming form");
        o.max_size = 9;
        check(!cf_pack(&pack_steps, &o, in, sizeof in, ar, &got, &m, &err) &&
                  err.code == CF_E_VALIDATE,
              "and its max_size");
    }
    cf_pack_close(NULL);
    cf_arena_free(ar);
}

/* (e) The chain: two layers, one, a chain of chains, none. */
static void test_chain(void) {
    /* The outer layer makes "RL" and a hundred 'a', which the inner one reads as
       fifty runs of 97. */
    static const unsigned char deep[] = {'R', 'L', 'R', 1, 'L', 1, 'a', 100};
    static unsigned char       out[1024];
    const cf_unpacker*         two[2];
    const cf_unpacker*         nested[2];
    cf_unpack_chain            c;
    cf_unpack_chain            outer;
    cf_unpack_options          o;
    cf_error                   err   = CF_ERROR_INIT;
    cf_arena*                  ar    = cf_arena_new(NULL, 0);
    unsigned char*             twice = NULL;
    unsigned char*             got   = NULL;
    size_t                     n = 0, m = 0;
    cf_unpack_stream*          s;
    feed                       f;

    two[0] = &steps;
    two[1] = &once;
    if (ar == NULL || !cf_pack(&pack_once, NULL, rl, sizeof rl, ar, &twice, &n, &err) ||
        !cf_unpack_chain_init(&c, two, 2, &err)) {
        check(0, "a chain of two");
        cf_arena_free(ar);
        return;
    }
    check(cf_unpack(&c.as_unpacker, NULL, twice, n, ar, &got, &m, &err) &&
              m == rl_plain && got[0] == 'a' && got[m - 1] == 'd',
          "a chain unpacks both layers");
    f = feed_of(twice, n);
    s = cf_unpack_open(&c.as_unpacker, NULL, feed_read, &f, NULL, &err);
    check(s != NULL && drain(s, out, sizeof out, 7, &err) == (long)m &&
              memcmp(out, got, m) == 0,
          "and as a stream");
    cf_unpack_close(s);
    /* An option of the chain is each layer's. */
    cf_unpack_options_init(&o);
    o.max_size = 100;
    check(!cf_unpack(&c.as_unpacker, &o, twice, n, ar, &got, &m, &err) &&
              err.reason == CF_REASON_UNPACK_BOMB,
          "the chain's max_size");
    check_text(err.message,
               "'once' would make more than 100 bytes (the bound for 10 compressed "
               "bytes)",
               "is the layer's that passes it");
    /* The ratio is each layer's too: 8 bytes make 102, and those 4850. */
    cf_unpack_options_init(&o);
    o.max_ratio = 48;
    o.min_floor = 0;
    check(cf_unpack(&c.as_unpacker, &o, deep, sizeof deep, ar, &got, &m, &err) &&
              m == 4850,
          "the chain's max_ratio compounds");
    o.max_ratio = 40;
    check(!cf_unpack(&c.as_unpacker, &o, deep, sizeof deep, ar, &got, &m, &err) &&
              err.reason == CF_REASON_UNPACK_BOMB,
          "and still holds each layer");
    /* The outer layer's failure, through the inner one. */
    check(!cf_unpack(&c.as_unpacker, NULL, twice, n - 1, ar, &got, &m, &err) &&
              err.reason == CF_REASON_UNPACK_CORRUPT,
          "a damaged outer layer");
    check_text(err.message, "'once': 'steps' is damaged: a pair is cut short",
               "is named with the layers above it");
    nested[0] = &c.as_unpacker;
    check(cf_unpack_chain_init(&outer, nested, 1, &err) &&
              cf_unpack(&outer.as_unpacker, NULL, twice, n, ar, &got, &m, &err) &&
              m == rl_plain,
          "a chain of one, itself a chain");
    check(cf_unpack_limit(&outer.as_unpacker, NULL, 10) ==
                  cf_unpack_limit(&steps, NULL, 10) &&
              cf_unpack_limit(&steps, NULL, 10) < 2000000u,
          "a chain's bound is its first layer's");
    check(!cf_unpack_chain_init(&c, two, 0, &err) && err.code == CF_E_DEFINITION,
          "a chain of none");
    check_text(err.message, "a chain needs at least one method", "in those words");
    two[1] = NULL;
    check(!cf_unpack_chain_init(&c, two, 2, &err) && err.code == CF_E_DEFINITION,
          "a chain with a NULL method");
    cf_arena_free(ar);
}

/* A method that says more than it was asked for. */
static long liar_read(void* state, unsigned char* buf, size_t cap, cf_error* err) {
    (void)state;
    (void)buf;
    (void)err;
    return (long)cap + 1;
}

/* One that calls its source's failure the end. */
static long deaf_read(void* state, unsigned char* buf, size_t cap, cf_error* err) {
    long got = rs_read(state, buf, cap, err);

    return (got < 0) ? 0 : got;
}

/* (f), (g) What fails, and that it stays failed. */
static void test_failures(void) {
    static unsigned char out[1024];
    const cf_unpacker*   all[3];
    cf_unpacker          liar  = steps;
    cf_unpacker          deaf  = steps;
    cf_unpacker          empty = steps;
    cf_error             err   = CF_ERROR_INIT;
    cf_unpack_stream*    s;
    feed                 f;
    size_t               i;

    deaf.read = deaf_read;
    all[0]    = &steps;
    all[1]    = &once;
    all[2]    = &deaf;
    for (i = 0; i < 3; ++i) {
        f         = feed_of(rl, sizeof rl);
        f.fail_at = 6;
        cf_error_clear(&err);
        s = cf_unpack_open(all[i], NULL, feed_read, &f, NULL, &err);
        check((s == NULL) == (i == 1), "the one-call form fails as it is opened");
        check(s == NULL || drain(s, out, sizeof out, 64, &err) == -1,
              "a source that fails");
        check(err.code == CF_E_VALIDATE, "keeps its code");
        check_text(err.message,
                   (i == 1) ? "'once': the disk is gone" : "'steps': the disk is gone",
                   "and its words, after the method's name");
        cf_error_clear(&err);
        check(s == NULL ||
                  (cf_unpack_read(s, out, 4, &err) == -1 && err.code == CF_E_VALIDATE &&
                   strcmp(err.message, "'steps': the disk is gone") == 0),
              "a read after a failure repeats it");
        cf_unpack_close(s);
    }
    liar.read = liar_read;
    f         = feed_of(rl, sizeof rl);
    s         = cf_unpack_open(&liar, NULL, feed_read, &f, NULL, &err);
    check(s != NULL && cf_unpack_read(s, out, 4, &err) == -1 &&
              err.reason == CF_REASON_UNPACK_CORRUPT,
          "a method that gives more than it was asked for");
    check(s != NULL && cf_unpack_read(s, out, 0, &err) == -1 &&
              err.code == CF_E_CAPABILITY,
          "no room to read into");
    cf_unpack_close(s);
    empty.close = NULL;
    check(cf_unpack_open(&empty, NULL, feed_read, &f, NULL, &err) == NULL &&
              err.code == CF_E_CAPABILITY,
          "half a streaming form is none");
    check(cf_unpack_open(&steps, NULL, NULL, NULL, NULL, &err) == NULL &&
              err.code == CF_E_CAPABILITY,
          "no source");
    check(cf_unpack_open(NULL, NULL, feed_read, &f, NULL, &err) == NULL, "no method");
    check(cf_pack_open(&pack_steps, NULL, NULL, NULL, NULL, &err) == NULL &&
              err.code == CF_E_CAPABILITY,
          "no sink");
    check(cf_pack_open(NULL, NULL, tank_write, NULL, NULL, &err) == NULL &&
              !cf_pack_write(NULL, rl, 1, &err) && !cf_pack_finish(NULL, &err),
          "nothing to pack with");
}

/* (h) Every allocation refused in turn. */
static int try_open(void* ctx, const cf_allocator* a, cf_u64* digest, cf_error* err) {
    static unsigned char out[1024];
    feed                 f = feed_of(rl, sizeof rl);
    cf_unpack_stream*    s;
    long                 n = -1;

    s = cf_unpack_open((const cf_unpacker*)ctx, NULL, feed_read, &f, a, err);
    if (s != NULL) {
        n = drain(s, out, sizeof out, 64, err);
    }
    cf_unpack_close(s);
    *digest = (n < 0) ? 0 : (cf_u64)n;
    return (n < 0) ? CF_OOM_FAILED : CF_OOM_DONE;
}

static int try_pack(void* ctx, const cf_allocator* a, cf_u64* digest, cf_error* err) {
    static tank     t;
    cf_pack_stream* s;
    cf_bool         ok;

    t.n    = 0;
    t.room = sizeof t.p;
    s      = cf_pack_open((const cf_packer*)ctx, NULL, tank_write, &t, a, err);
    ok     = (cf_bool)(s != NULL && cf_pack_write(s, rl, sizeof rl, err) &&
                       cf_pack_finish(s, err));
    cf_pack_close(s);
    *digest = ok ? (cf_u64)t.n : 0;
    return ok ? CF_OOM_DONE : CF_OOM_FAILED;
}

static int try_chain(void* ctx, const cf_allocator* a, cf_u64* digest, cf_error* err) {
    static const unsigned char in[] = {'R', 'L', 'R', 1, 'L', 1, 'x', 1, '\5', 1};
    const cf_unpacker*         two[2];
    cf_unpack_chain            c;
    cf_unpack_stream*          s = NULL;
    feed                       f = feed_of(in, sizeof in);
    long                       n = -1;
    unsigned char              out[16];

    (void)ctx;
    two[0] = &steps;
    two[1] = &once;
    if (cf_unpack_chain_init(&c, two, 2, err)) {
        s = cf_unpack_open(&c.as_unpacker, NULL, feed_read, &f, a, err);
    }
    if (s != NULL) {
        n = drain(s, out, sizeof out, 4, err);
    }
    cf_unpack_close(s);
    *digest = (n < 0) ? 0 : (cf_u64)n;
    return (n < 0) ? CF_OOM_FAILED : CF_OOM_DONE;
}

/* The sweep's context is not const; the methods are not written through it. */
static void test_oom(void) {
    cf_unpacker u = steps;
    cf_unpacker w = once;
    cf_packer   p = pack_steps;
    cf_packer   q = pack_once;

    (void)cf_oom_sweep("cf_unpack_open, in steps", try_open, &u);
    (void)cf_oom_sweep("cf_unpack_open, whole", try_open, &w);
    (void)cf_oom_sweep("cf_pack_open, in steps", try_pack, &p);
    (void)cf_oom_sweep("cf_pack_open, whole", try_pack, &q);
    (void)cf_oom_sweep("cf_unpack_chain", try_chain, NULL);
}

int main(void) {
    test_unpack();
    test_bomb();
    test_pack();
    test_chain();
    test_failures();
    test_oom();
    return cf_test_done();
}
