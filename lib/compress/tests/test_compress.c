/*
 * test_compress.c - the two interfaces, their options and their bound
 * (Y-15a, D-196, D-197), proved from outside: the methods here are the
 * test's own, a run-length form, written as a program's own method would
 * be. "RL", then <byte><count> pairs, each count 1 to 255.
 */

#include <configforge/cf_compress.h>

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_oom.h"
#include "cf_test.h"

#define BIG ((size_t)-1)

static const unsigned char rl_magic[] = {'R', 'L'};

/* The output a run-length body makes, saturated. */
static size_t rl_total(const unsigned char* in, size_t n) {
    size_t total = 0, i;

    for (i = 2; i + 1 < n; i += 2) {
        size_t c = in[i + 1];
        total    = (total > BIG - c) ? BIG : total + c;
    }
    return total;
}

static cf_bool rl_unpack(const cf_unpacker* self, const cf_unpack_options* o,
                         const unsigned char* in, size_t n, size_t limit, cf_arena* ar,
                         unsigned char** out, size_t* out_n, cf_error* err) {
    size_t         total, make, i, w = 0;
    unsigned char* p;

    (void)self;
    (void)o;
    if (n < 2 || memcmp(in, rl_magic, 2) != 0) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "no RL mark");
    }
    if ((n - 2) % 2 != 0) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "a pair is cut short");
    }
    for (i = 2; i < n; i += 2) {
        if (in[i + 1] == 0) {
            return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "a run of nothing");
        }
    }
    /* Made at most one byte past the limit: enough for cf_unpack to say no. */
    total = rl_total(in, n);
    make  = (total > limit) ? limit + 1u : total;
    p     = (unsigned char*)cf_arena_alloc(ar, (make == 0) ? 1u : make);
    if (p == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room");
    }
    for (i = 2; i < n && w < make; i += 2) {
        size_t c = in[i + 1];
        if (c > make - w) {
            c = make - w;
        }
        memset(p + w, in[i], c);
        w += c;
    }
    *out   = p;
    *out_n = w;
    return CF_TRUE;
}

static cf_bool rl_pack(const cf_packer* self, const cf_pack_options* o,
                       const unsigned char* in, size_t n, cf_arena* ar,
                       unsigned char** out, size_t* out_n, cf_error* err) {
    unsigned char* p;
    size_t         i = 0, w = 2;

    (void)self;
    (void)o;
    /* At most two bytes for each input byte, and the mark. */
    p = (unsigned char*)cf_arena_alloc(ar, 2u + 2u * n);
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
        p[w]     = in[i];
        p[w + 1] = (unsigned char)run;
        w += 2;
        i += run;
    }
    *out   = p;
    *out_n = w;
    return CF_TRUE;
}

/* A method that makes what it likes, whatever the limit: cf_unpack must
   not trust it. */
static cf_bool liar_unpack(const cf_unpacker* self, const cf_unpack_options* o,
                           const unsigned char* in, size_t n, size_t limit,
                           cf_arena* ar, unsigned char** out, size_t* out_n,
                           cf_error* err) {
    unsigned char* p = (unsigned char*)cf_arena_alloc(ar, 4096);

    (void)self;
    (void)o;
    (void)in;
    (void)n;
    (void)limit;
    if (p == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room");
    }
    memset(p, 'x', 4096);
    *out   = p;
    *out_n = 4096;
    return CF_TRUE;
}

static const cf_unpacker rle_unpacker = {
    sizeof(cf_unpacker),
    "rle",
    ".rl",
    rl_magic,
    2,
    {sizeof(cf_unpack_options), CF_UNPACK_DEFAULT_MAX, CF_UNPACK_DEFAULT_RATIO,
     CF_UNPACK_DEFAULT_FLOOR, 0},
    rl_unpack,
    NULL,
    NULL,
    NULL,
    NULL};

/* Its own defaults, which win over the macros. */
static const cf_unpacker rle_big = {
    sizeof(cf_unpacker),
    "rle-big",
    ".rlb;.RLB2",
    NULL,
    0,
    {sizeof(cf_unpack_options), 1073741824u, 1000u, 4194304u, 0},
    rl_unpack,
    NULL,
    NULL,
    NULL,
    NULL};

/* The same method under another name, to see which of two wins. */
static const cf_unpacker rle_copy = {sizeof(cf_unpacker),
                                     "rle-copy",
                                     ".rl",
                                     rl_magic,
                                     2,
                                     {sizeof(cf_unpack_options), CF_UNPACK_DEFAULT_MAX,
                                      CF_UNPACK_DEFAULT_RATIO, CF_UNPACK_DEFAULT_FLOOR,
                                      0},
                                     rl_unpack,
                                     NULL,
                                     NULL,
                                     NULL,
                                     NULL};

static const cf_unpacker liar = {sizeof(cf_unpacker),
                                 "liar",
                                 NULL,
                                 NULL,
                                 0,
                                 {sizeof(cf_unpack_options), 1000u, 0u, 0u, 0},
                                 liar_unpack,
                                 NULL,
                                 NULL,
                                 NULL,
                                 NULL};

static const cf_unpacker rle_none = {sizeof(cf_unpacker),
                                     "rle",
                                     ".rl",
                                     rl_magic,
                                     2,
                                     {sizeof(cf_unpack_options), 0u, 0u, 0u, 0},
                                     NULL,
                                     NULL,
                                     NULL,
                                     NULL,
                                     NULL};

static const cf_packer rle_packer = {sizeof(cf_packer),
                                     "rle",
                                     ".rl",
                                     {sizeof(cf_pack_options), -1, 0, 0},
                                     rl_pack,
                                     NULL,
                                     NULL,
                                     NULL,
                                     NULL,
                                     NULL};

static const cf_packer rle_cannot = {sizeof(cf_packer),
                                     "rle",
                                     ".rl",
                                     {sizeof(cf_pack_options), -1, 0, 0},
                                     NULL,
                                     NULL,
                                     NULL,
                                     NULL,
                                     NULL,
                                     NULL};

/* (a) Detection over the list the program passes, and nothing else. */
static void test_detect(void) {
    const cf_unpacker*         both[2];
    const cf_unpacker*         other[2];
    static const unsigned char rl[]    = {'R', 'L', 'x', 1};
    static const unsigned char plain[] = {'{', '}'};

    both[0]  = &rle_big;
    both[1]  = &rle_unpacker;
    other[0] = &rle_unpacker;
    other[1] = &rle_unpacker;
    check(cf_unpack_detect(both, 2, plain, sizeof plain, "x.toml.rl") == &rle_unpacker,
          "detect: by the outer extension");
    check(cf_unpack_detect(both, 2, plain, sizeof plain, "X.TOML.RL") == &rle_unpacker,
          "detect: the extension's case is ignored");
    check(cf_unpack_detect(both, 2, plain, sizeof plain, "x.rlb2") == &rle_big,
          "detect: any of a method's extensions");
    check(cf_unpack_detect(both, 2, rl, sizeof rl, "settings") == &rle_unpacker,
          "detect: by the magic when the name has no extension");
    check(cf_unpack_detect(both, 2, plain, sizeof plain, "x.toml") == NULL,
          "detect: neither is NULL");
    check(cf_unpack_detect(both, 2, rl, sizeof rl, NULL) == &rle_unpacker,
          "detect: a NULL path uses the magic only");
    check(cf_unpack_detect(both, 2, rl, 1, NULL) == NULL,
          "detect: bytes shorter than the magic do not match");
    other[0] = &rle_copy;
    check(cf_unpack_detect(other, 2, rl, sizeof rl, "x.rl") == &rle_copy,
          "detect: the first of the list that matches wins");
    other[0] = NULL;
    check(cf_unpack_detect(other, 2, rl, sizeof rl, "x.rl") == &rle_unpacker,
          "detect: a NULL entry is skipped");
    check(cf_unpack_detect(NULL, 0, rl, sizeof rl, "x.rl") == NULL,
          "detect: an empty list finds nothing");
}

/* (b) The bound: the method's defaults, member by member. */
static void test_limit(void) {
    cf_unpack_options o;
    cf_unpack_options shorter;

    check(cf_unpack_limit(&rle_unpacker, NULL, 0) == 1048576u,
          "limit: no input allows the floor");
    check(cf_unpack_limit(&rle_unpacker, NULL, 1024) == 64u * 1024u + 1048576u,
          "limit: ratio times input, plus the floor");
    check(cf_unpack_limit(&rle_unpacker, NULL, BIG / 2) == 268435456u,
          "limit: the ceiling, past the saturated ratio");
    cf_unpack_options_init(&o);
    check(o.size == sizeof o && o.max_ratio == CF_COMPRESS_DEFAULT,
          "limit: init leaves every member to the method");
    check(cf_unpack_limit(&rle_unpacker, &o, 1024) == 64u * 1024u + 1048576u,
          "limit: an initialised struct is the method's defaults");
    o.max_ratio = 1;
    check(cf_unpack_limit(&rle_unpacker, &o, 1024) == 1024u + 1048576u,
          "limit: a caller's ratio changes only the ratio");
    o.max_ratio = 0;
    check(cf_unpack_limit(&rle_unpacker, &o, 1024) == 268435456u,
          "limit: no ratio bound leaves max_size");
    cf_unpack_options_init(&o);
    o.max_size = 0;
    check(cf_unpack_limit(&rle_unpacker, &o, 1024) == 64u * 1024u + 1048576u,
          "limit: no max_size leaves the ratio bound");
    o.max_ratio = 0;
    check(cf_unpack_limit(&rle_unpacker, &o, 1024) == BIG,
          "limit: both 0 is unlimited");
    o.max_ratio = 2;
    check(cf_unpack_limit(&rle_unpacker, &o, BIG / 2) == BIG,
          "limit: the ratio bound saturates");
    /* An older caller's struct ends before max_ratio. */
    cf_unpack_options_init(&shorter);
    shorter.size      = offsetof(cf_unpack_options, max_ratio);
    shorter.max_size  = 5000000u;
    shorter.max_ratio = 1;
    check(cf_unpack_limit(&rle_unpacker, &shorter, 1024) == 64u * 1024u + 1048576u,
          "limit: a member past the caller's size is the method's");
    check(cf_unpack_limit(&rle_big, NULL, 1024) == 1000u * 1024u + 4194304u,
          "limit: a method's own defaults, not the macros");
    cf_unpack_options_init(&o);
    o.min_floor = 0;
    check(cf_unpack_limit(&rle_big, &o, 1024) == 1000u * 1024u,
          "limit: a member the caller sets wins over the method's");
    check(cf_unpack_limit(NULL, NULL, 1024) == 0, "limit: no method is 0");
}

/* "RL" then `pairs` pairs of 'x' 255. */
static unsigned char* bomb(size_t pairs, size_t* n) {
    unsigned char* p = (unsigned char*)malloc(2u + 2u * pairs);
    size_t         i;

    if (p == NULL) {
        return NULL;
    }
    p[0] = 'R';
    p[1] = 'L';
    for (i = 0; i < pairs; ++i) {
        p[2 + 2 * i]     = 'x';
        p[2 + 2 * i + 1] = 255u;
    }
    *n = 2u + 2u * pairs;
    return p;
}

/* (c) A bomb, and the options that let it through or stop it sooner. */
static void test_bomb(void) {
    cf_error          err = CF_ERROR_INIT;
    cf_unpack_options o;
    cf_arena*         ar = cf_arena_new(NULL, 0);
    unsigned char*    in;
    unsigned char*    out = NULL;
    size_t            n = 0, out_n = 0;

    in = bomb(5000, &n);
    check(in != NULL && ar != NULL, "bomb: the inputs");
    if (in == NULL || ar == NULL) {
        free(in);
        cf_arena_free(ar);
        return;
    }
    check(cf_unpack(&rle_unpacker, NULL, in, n, ar, &out, &out_n, &err) &&
              out_n == 5000u * 255u,
          "bomb: 1.2 MB from 10 KB is under the bound, and unpacks");
    free(in);
    in = bomb(300000, &n);
    if (in == NULL) {
        check(0, "bomb: the large input");
        cf_arena_free(ar);
        return;
    }
    check(!cf_unpack(&rle_unpacker, NULL, in, n, ar, &out, &out_n, &err),
          "bomb: 76 MB from 600 KB is refused");
    check(err.code == CF_E_SOURCE && err.reason == CF_REASON_UNPACK_BOMB,
          "bomb: CF_E_SOURCE, the reason unpack-bomb");
    check_text(err.message,
               "'rle' would make more than 39448704 bytes (the bound for 600002 "
               "compressed bytes)",
               "bomb: the message names the method and the bound");
    check(strcmp(cf_reason_name(err.reason), "unpack-bomb") == 0,
          "bomb: the reason's name");
    cf_arena_free(ar);
    ar = cf_arena_new(NULL, 0);
    cf_unpack_options_init(&o);
    o.max_ratio = 0;
    check(ar != NULL && cf_unpack(&rle_unpacker, &o, in, n, ar, &out, &out_n, &err) &&
              out_n == 300000u * 255u,
          "bomb: with no ratio bound, 76 MB is under the 256 MiB ceiling");
    o.max_size = 1000;
    check(!cf_unpack(&rle_unpacker, &o, in, n, ar, &out, &out_n, &err) &&
              err.reason == CF_REASON_UNPACK_BOMB,
          "bomb: and a ceiling of 1000 refuses it");
    has(err.message, "more than 1000 bytes", "bomb: the ceiling in the message");
    free(in);
    cf_arena_free(ar);
}

/* (d) Bytes the method cannot read: damaged, in its words. */
static void test_corrupt(void) {
    static const unsigned char cut[] = {'R', 'L', 'x', 3, 'y'};
    cf_error                   err   = CF_ERROR_INIT;
    cf_arena*                  ar    = cf_arena_new(NULL, 0);
    unsigned char*             out   = NULL;
    size_t                     out_n = 0;

    check(ar != NULL &&
              !cf_unpack(&rle_unpacker, NULL, cut, sizeof cut, ar, &out, &out_n, &err),
          "corrupt: a cut body is refused");
    check(err.code == CF_E_SOURCE && err.reason == CF_REASON_UNPACK_CORRUPT,
          "corrupt: CF_E_SOURCE, the reason unpack-corrupt");
    check_text(err.message, "'rle' is damaged: a pair is cut short",
               "corrupt: the method's words, after its name");
    check(strcmp(cf_reason_name(err.reason), "unpack-corrupt") == 0,
          "corrupt: the reason's name");
    cf_arena_free(ar);
}

/* (e) A round trip, and the methods that cannot. (f) A method that makes
   more than it may. (g) The arena owns the output. */
static void test_round_trip(void) {
    static const unsigned char text[] = "[server]\nport = 8080\n\n\n\n#############\n";
    cf_error                   err    = CF_ERROR_INIT;
    cf_arena*                  ar     = cf_arena_new(NULL, 0);
    unsigned char*             packed = NULL;
    unsigned char*             back   = NULL;
    size_t                     np = 0, nb = 0, before;
    cf_pack_options            po;

    if (ar == NULL) {
        check(0, "round trip: an arena");
        return;
    }
    before = cf_arena_used(ar);
    check(cf_pack(&rle_packer, NULL, text, sizeof text - 1, ar, &packed, &np, &err),
          "round trip: packed");
    check(cf_unpack(&rle_unpacker, NULL, packed, np, ar, &back, &nb, &err) &&
              nb == sizeof text - 1 && memcmp(back, text, nb) == 0,
          "round trip: unpacked, the same bytes");
    check(cf_arena_used(ar) > before, "round trip: the output is the arena's");
    cf_pack_options_init(&po);
    check(po.size == sizeof po && po.level == CF_COMPRESS_LEVEL_DEFAULT &&
              po.max_size == CF_COMPRESS_DEFAULT,
          "pack: init leaves every member to the method");
    po.max_size = 4;
    check(!cf_pack(&rle_packer, &po, text, sizeof text - 1, ar, &packed, &np, &err) &&
              err.code == CF_E_VALIDATE,
          "pack: output over max_size is refused");
    has(err.message, "'rle' would write more than 4 bytes", "pack: in those words");
    check(!cf_pack(&rle_cannot, NULL, text, 4, ar, &packed, &np, &err) &&
              err.code == CF_E_CAPABILITY,
          "pack: a method with no pack");
    check_text(err.message, "'rle' cannot pack", "pack: in those words");
    check(!cf_unpack(&rle_none, NULL, packed, np, ar, &back, &nb, &err) &&
              err.code == CF_E_CAPABILITY,
          "unpack: a method with no unpack");
    check_text(err.message, "'rle' cannot unpack", "unpack: in those words");
    check(!cf_unpack(&liar, NULL, text, 8, ar, &back, &nb, &err) &&
              err.reason == CF_REASON_UNPACK_BOMB,
          "unpack: a method that makes more than its limit is refused as a bomb");
    check(!cf_unpack(NULL, NULL, text, 8, ar, &back, &nb, &err) &&
              err.code == CF_E_CAPABILITY,
          "unpack: no method");
    cf_arena_free(ar);
}

/* (h) Every allocation refused in turn: CF_E_MEMORY, and nothing left. */
static int try_unpack(void* ctx, const cf_allocator* a, cf_u64* digest, cf_error* err) {
    static const unsigned char in[] = {'R', 'L', 'a', 200, 'b', 100};
    cf_arena*                  ar   = cf_arena_new(a, 64);
    unsigned char*             out  = NULL;
    size_t                     n    = 0;
    int                        rc;

    (void)ctx;
    *digest = 0;
    if (ar == NULL) {
        cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for an arena");
        return CF_OOM_FAILED;
    }
    if (cf_unpack(&rle_unpacker, NULL, in, sizeof in, ar, &out, &n, err)) {
        *digest = (cf_u64)n * 31u + out[0] + out[n - 1];
        rc      = CF_OOM_DONE;
    } else {
        rc = CF_OOM_FAILED;
    }
    cf_arena_free(ar);
    return rc;
}

static int try_pack(void* ctx, const cf_allocator* a, cf_u64* digest, cf_error* err) {
    static const unsigned char in[] =
        "aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    cf_arena*      ar  = cf_arena_new(a, 64);
    unsigned char* out = NULL;
    size_t         n   = 0;
    int            rc;

    (void)ctx;
    *digest = 0;
    if (ar == NULL) {
        cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for an arena");
        return CF_OOM_FAILED;
    }
    if (cf_pack(&rle_packer, NULL, in, sizeof in - 1, ar, &out, &n, err)) {
        *digest = (cf_u64)n * 31u + out[n - 1];
        rc      = CF_OOM_DONE;
    } else {
        rc = CF_OOM_FAILED;
    }
    cf_arena_free(ar);
    return rc;
}

static void test_oom(void) {
    (void)cf_oom_sweep("cf_unpack", try_unpack, NULL);
    (void)cf_oom_sweep("cf_pack", try_pack, NULL);
}

int main(void) {
    test_detect();
    test_limit();
    test_bomb();
    test_corrupt();
    test_round_trip();
    test_oom();
    return cf_test_done();
}
