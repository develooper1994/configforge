/*
 * test_xz.c - xz through liblzma (Y-22-m, D-203): the streams one after
 * another, their checks, the bound on liblzma's memory and on the output, and
 * what a build without CF_WITH_LZMA says. The versions refused are
 * test_xz_version.c's.
 */

#include <configforge/cf_compress.h>

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "unpack_test.h"

#define LINE "port = 8080\n"

/* LINE, by `xz`: a CRC-64 ends it. */
static const unsigned char good[] = {
    0xfd, 0x37, 0x7a, 0x58, 0x5a, 0x00, 0x00, 0x04, 0xe6, 0xd6, 0xb4, 0x46, 0x02, 0x00,
    0x21, 0x01, 0x16, 0x00, 0x00, 0x00, 0x74, 0x2f, 0xe5, 0xa3, 0x01, 0x00, 0x0b, 0x70,
    0x6f, 0x72, 0x74, 0x20, 0x3d, 0x20, 0x38, 0x30, 0x38, 0x30, 0x0a, 0x00, 0x2b, 0xc2,
    0xf0, 0x8e, 0xc9, 0xe9, 0x2f, 0x64, 0x00, 0x01, 0x24, 0x0c, 0xa6, 0x18, 0xd8, 0xd8,
    0x1f, 0xb6, 0xf3, 0x7d, 0x01, 0x00, 0x00, 0x00, 0x00, 0x04, 0x59, 0x5a};

static void test_named(void) {
    const cf_unpacker* list[2];

    list[0] = cf_gzip_unpacker();
    list[1] = cf_xz_unpacker();
    check(list[1] != NULL && list[1] == cf_xz_unpacker(), "xz: a constant");
    check(cf_unpack_detect(list, 2, NULL, 0, "a.toml.XZ") == list[1],
          "xz: found by its extension");
    check(cf_unpack_detect(list, 2, good, sizeof good, "a.toml") == list[1],
          "xz: found by its first bytes");
}

#if CF_WITH_LZMA

/* LINE by `xz -7`, whose dictionary is 16 MiB, and by `xz --check=none`. */
static const unsigned char level7[] = {
    0xfd, 0x37, 0x7a, 0x58, 0x5a, 0x00, 0x00, 0x04, 0xe6, 0xd6, 0xb4, 0x46, 0x02, 0x00,
    0x21, 0x01, 0x18, 0x00, 0x00, 0x00, 0x47, 0x58, 0x3a, 0x43, 0x01, 0x00, 0x0b, 0x70,
    0x6f, 0x72, 0x74, 0x20, 0x3d, 0x20, 0x38, 0x30, 0x38, 0x30, 0x0a, 0x00, 0x2b, 0xc2,
    0xf0, 0x8e, 0xc9, 0xe9, 0x2f, 0x64, 0x00, 0x01, 0x24, 0x0c, 0xa6, 0x18, 0xd8, 0xd8,
    0x1f, 0xb6, 0xf3, 0x7d, 0x01, 0x00, 0x00, 0x00, 0x00, 0x04, 0x59, 0x5a};
static const unsigned char unchecked[] = {
    0xfd, 0x37, 0x7a, 0x58, 0x5a, 0x00, 0x00, 0x00, 0xff, 0x12, 0xd9, 0x41,
    0x02, 0x00, 0x21, 0x01, 0x16, 0x00, 0x00, 0x00, 0x74, 0x2f, 0xe5, 0xa3,
    0x01, 0x00, 0x0b, 0x70, 0x6f, 0x72, 0x74, 0x20, 0x3d, 0x20, 0x38, 0x30,
    0x38, 0x30, 0x0a, 0x00, 0x00, 0x01, 0x1c, 0x0c, 0x5d, 0xa4, 0x47, 0xcf,
    0x06, 0x72, 0x9e, 0x7a, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x59, 0x5a};

/* 10000 zero bytes, and no bytes at all. */
static const unsigned char zeros[] = {
    0xfd, 0x37, 0x7a, 0x58, 0x5a, 0x00, 0x00, 0x04, 0xe6, 0xd6, 0xb4, 0x46, 0x02, 0x00,
    0x21, 0x01, 0x16, 0x00, 0x00, 0x00, 0x74, 0x2f, 0xe5, 0xa3, 0xe0, 0x27, 0x0f, 0x00,
    0x2b, 0x5d, 0x00, 0x00, 0x6f, 0xfd, 0xff, 0xff, 0xa3, 0xb7, 0xff, 0x47, 0x3e, 0x48,
    0x15, 0x72, 0x39, 0x61, 0x51, 0xb8, 0x92, 0x28, 0xe6, 0xa3, 0x86, 0x07, 0xf9, 0xee,
    0xe4, 0x1e, 0x82, 0xd3, 0x2f, 0xc5, 0x3a, 0x3c, 0x01, 0x4b, 0xb1, 0x7e, 0xc9, 0x86,
    0xbc, 0xf4, 0x2a, 0x00, 0x00, 0x00, 0xf3, 0x8b, 0x21, 0xc0, 0xc6, 0x99, 0x3b, 0x64,
    0x00, 0x01, 0x47, 0x90, 0x4e, 0x00, 0x00, 0x00, 0x17, 0xe6, 0xc5, 0x7b, 0xb1, 0xc4,
    0x67, 0xfb, 0x02, 0x00, 0x00, 0x00, 0x00, 0x04, 0x59, 0x5a};
static const unsigned char empty[] = {0xfd, 0x37, 0x7a, 0x58, 0x5a, 0x00, 0x00, 0x04,
                                      0xe6, 0xd6, 0xb4, 0x46, 0x00, 0x00, 0x00, 0x00,
                                      0x1c, 0xdf, 0x44, 0x21, 0x1f, 0xb6, 0xf3, 0x7d,
                                      0x01, 0x00, 0x00, 0x00, 0x00, 0x04, 0x59, 0x5a};

static void test_streams(void) {
    unsigned char      b[2 * sizeof good + sizeof empty + 5];
    const cf_unpacker* u = cf_xz_unpacker();
    size_t             n = sizeof good;

    unpacks(u, good, sizeof good, LINE, "xz: one stream");
    unpacks(u, unchecked, sizeof unchecked, LINE, "xz: a stream with no check");
    unpacks(u, empty, sizeof empty, "", "xz: an empty document");
    memset(b, 0, sizeof b);
    memcpy(b, good, sizeof good);
    memcpy(b + n, empty, sizeof empty);
    n += sizeof empty;
    memcpy(b + n, good, sizeof good);
    n += sizeof good;
    unpacks(u, b, n, LINE LINE, "xz: three streams");
    unpacks(u, b, n + 4u, LINE LINE, "xz: zeros after the last, by fours");
    refuses(u, b, n + 3u, "is damaged", "xz: zeros that are not");
    b[n] = 'x';
    refuses(u, b, n + 1u, "is damaged", "xz: a byte after the last stream");
}

/* `good` with one byte changed. */
static void changed(size_t at, unsigned flip, const char* says, const char* what) {
    unsigned char b[sizeof good];

    memcpy(b, good, sizeof good);
    b[at] = (unsigned char)(b[at] ^ flip);
    refuses(cf_xz_unpacker(), b, sizeof b, says, what);
}

static void test_damaged(void) {
    size_t i;

    refuses_every_cut(cf_xz_unpacker(), good, sizeof good, "xz: cut anywhere");
    changed(0, 1u, "no xz mark", "xz: no mark");
    changed(sizeof good / 2u, 1u, "", "xz: a byte in the middle");
    for (i = 0; i < sizeof good; ++i) {
        changed(i, 0x10u, "is damaged", "xz: any byte changed");
    }
}

static cf_bool with(const cf_unpack_options* o, const unsigned char* in, size_t n,
                    size_t* used, cf_error* err) {
    cf_arena*      ar    = cf_arena_new(NULL, 0);
    unsigned char* out   = NULL;
    size_t         out_n = 0;
    const cf_bool  ok =
        (ar != NULL && cf_unpack(cf_xz_unpacker(), o, in, n, ar, &out, &out_n, err))
            ? CF_TRUE
            : CF_FALSE;

    *used = (ar != NULL) ? cf_arena_capacity(ar) : 0;
    cf_arena_free(ar);
    return ok;
}

static void test_bounds(void) {
    cf_error          err = CF_ERROR_INIT;
    cf_unpack_options o;
    size_t            used;

    cf_unpack_options_init(&o);
    check(!with(&o, level7, sizeof level7, &used, &err) &&
              err.reason == CF_REASON_UNPACK_BOMB,
          "xz: more memory than the bound");
    has(err.message, "KiB of memory; the bound is 16384", "xz: both in the message");
    o.window = 0;
    check(with(&o, level7, sizeof level7, &used, &err), "xz: no bound on the memory");
    check(used < 100000u, "xz: liblzma's memory does not stay in the arena");
    o.window = CF_COMPRESS_DEFAULT;

    o.min_floor = 0;
    check(!with(&o, zeros, sizeof zeros, &used, &err) &&
              err.reason == CF_REASON_UNPACK_BOMB,
          "xz: past the ratio");
    o.max_ratio = 0;
    o.max_size  = 9999;
    check(!with(&o, zeros, sizeof zeros, &used, &err) &&
              err.reason == CF_REASON_UNPACK_BOMB,
          "xz: one byte past the size");
    o.max_size = 10000;
    check(with(&o, zeros, sizeof zeros, &used, &err), "xz: to the byte");
}

/* malloc and free, with what is held and the most that was. */
typedef struct held {
    size_t now;
    size_t most;
} held;

static void* held_alloc(void* ctx, size_t n) {
    held*   h = (held*)ctx;
    size_t* p = (size_t*)malloc(n + 16u);

    if (p == NULL) {
        return NULL;
    }
    *p = n;
    h->now += n;
    h->most = (h->now > h->most) ? h->now : h->most;
    return (unsigned char*)p + 16;
}

static void held_release(void* ctx, void* p) {
    if (p != NULL) {
        size_t* block = (size_t*)(void*)((unsigned char*)p - 16);

        ((held*)ctx)->now -= *block;
        free(block);
    }
}

/* Streams whose dictionaries differ: liblzma gives one back before it asks for
   the next, and so does this. */
static void test_memory(void) {
    unsigned char     b[6 * sizeof good];
    held              h = {0, 0};
    cf_allocator      a;
    cf_arena*         ar;
    cf_unpack_options o;
    cf_error          err   = CF_ERROR_INIT;
    unsigned char*    out   = NULL;
    size_t            out_n = 0;
    size_t            i;

    for (i = 0; i < 6; ++i) {
        memcpy(b + i * sizeof good, (i % 2u == 0) ? good : level7, sizeof good);
    }
    a.alloc   = held_alloc;
    a.release = held_release;
    a.ctx     = &h;
    cf_unpack_options_init(&o);
    o.window = 0;
    ar       = cf_arena_new(&a, 0);
    check(ar != NULL &&
              cf_unpack(cf_xz_unpacker(), &o, b, sizeof b, ar, &out, &out_n, &err) &&
              out_n == 6u * strlen(LINE),
          "xz: dictionaries of 8 and 16 MiB in turn");
    check(h.most < ((size_t)18u << 20), "xz: one is held at a time");
    cf_arena_free(ar);
    check(h.now == 0, "xz: all of it goes back");
}

int main(void) {
    unpack_case c;

    test_named();
    test_streams();
    test_damaged();
    test_bounds();
    test_memory();
    c.u  = cf_xz_unpacker();
    c.in = zeros;
    c.n  = sizeof zeros;
    (void)cf_oom_sweep("cf_unpack xz", try_unpack, &c);
    return unpack_test_done();
}

#else

int main(void) {
    test_named();
    not_built(cf_xz_unpacker(), good, sizeof good,
              "'xz' cannot unpack: this build has no xz: it needs CF_WITH_LZMA");
    return unpack_test_done();
}

#endif
