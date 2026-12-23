/*
 * test_inflate.c - the built-in inflate alone (Y-21-m, D-202): the three kinds
 * of block, a match that is longer than its distance and one that crosses from
 * one buffer to the next, and every way a stream can be wrong. What gzip makes
 * of it is test_gzip.c's, in a build with CF_WITH_INFLATE. Compiled here with
 * the option on, whatever the build says.
 */

#include "configforge/cf_build_options.h"

#undef CF_WITH_INFLATE
#define CF_WITH_INFLATE 1
#include "../src/inflate.c" /* NOLINT(bugprone-suspicious-include) */

#include "cf_test.h"

#if CF_WITH_COMPRESS

#include <stdlib.h>

static const char text[] = "log.ttl = 8916\n"
                           "log.level = 7766\n"
                           "server.ttl = 215\n"
                           "cache.level = 3839\n"
                           "log.size = 8863\n"
                           "cache.size = 2467\n"
                           "log.host = 8571\n"
                           "cache.port = 1049\n"
                           "log.ttl = 701\n"
                           "db.port = 4414\n"
                           "cache.ttl = 6350\n"
                           "cache.size = 7284\n";

/* `text` in one dynamic block, and in one of the fixed codes. */
static const unsigned char dynamic[] = {
    0x55, 0x8d, 0x41, 0x0e, 0xc3, 0x20, 0x0c, 0x04, 0xef, 0x7e, 0x45, 0x5e, 0x50, 0x61,
    0x30, 0x36, 0x39, 0xf4, 0x31, 0x6d, 0x6a, 0x25, 0x95, 0x90, 0xa8, 0x00, 0xe5, 0xd0,
    0xd7, 0xb7, 0x04, 0x5a, 0x29, 0x47, 0xcf, 0x8e, 0x77, 0x63, 0x5a, 0x2f, 0xb5, 0xc6,
    0xe9, 0x3a, 0x85, 0x19, 0x19, 0xe2, 0xf7, 0x8c, 0xba, 0x6b, 0x03, 0x22, 0xcc, 0x50,
    0x34, 0xef, 0x9a, 0x87, 0x62, 0xd1, 0xc3, 0x72, 0x5b, 0x36, 0xfd, 0x3b, 0x2e, 0xb8,
    0xf9, 0x78, 0x2a, 0xcf, 0xb7, 0xb6, 0x92, 0xc0, 0x6e, 0x28, 0x83, 0x58, 0x62, 0x39,
    0x8c, 0x2d, 0x95, 0xda, 0x0c, 0x2f, 0x38, 0x8c, 0x57, 0xca, 0x8d, 0xa0, 0xa1, 0xde,
    0xd1, 0x47, 0xc4, 0x20, 0x3c, 0xee, 0xbf, 0x90, 0x08, 0x69, 0xe8, 0x3d, 0x66, 0xe7,
    0xcd, 0x79, 0x41, 0x6c, 0x20, 0xf8, 0x00};
static const unsigned char fixed[] = {
    0xcb, 0xc9, 0x4f, 0xd7, 0x2b, 0x29, 0xc9, 0x51, 0xb0, 0x55, 0xb0, 0xb0, 0x34, 0x34,
    0xe3, 0xca, 0x01, 0x72, 0x73, 0x52, 0xcb, 0x52, 0x41, 0x02, 0xe6, 0xe6, 0x66, 0x66,
    0x5c, 0xc5, 0xa9, 0x45, 0x65, 0xa9, 0x45, 0x50, 0x25, 0x46, 0x86, 0xa6, 0x5c, 0xc9,
    0x89, 0xc9, 0x19, 0xa9, 0x70, 0x35, 0xc6, 0x16, 0xc6, 0x96, 0x60, 0x4d, 0xc5, 0x99,
    0x55, 0xa9, 0x20, 0x43, 0x2c, 0xcc, 0x8c, 0xa1, 0x4a, 0xa0, 0x22, 0x46, 0x26, 0x66,
    0xe6, 0x60, 0x15, 0x19, 0xf9, 0xc5, 0x25, 0x20, 0x15, 0xa6, 0xe6, 0x86, 0x50, 0x15,
    0x05, 0xf9, 0x45, 0x20, 0x11, 0x43, 0x03, 0x13, 0x88, 0x19, 0x10, 0x4b, 0xcc, 0x0d,
    0x0c, 0xb9, 0x52, 0x92, 0x60, 0x92, 0x26, 0x26, 0x86, 0x26, 0x50, 0xe5, 0x10, 0x69,
    0x33, 0x63, 0x53, 0x03, 0x54, 0x1b, 0xcc, 0x8d, 0x2c, 0x4c, 0xb8, 0x00};

static size_t g_step; /* how much room `more` adds */
static size_t g_most;

static cf_bool more(cfi_inflate_io* io) {
    size_t         want = io->room + g_step;
    unsigned char* p;

    want = (want > g_most) ? g_most : want;
    if (want == io->room) {
        return CF_FALSE;
    }
    p = (unsigned char*)realloc(io->out, want);
    if (p == NULL) {
        return CF_FALSE;
    }
    io->out  = p;
    io->room = want;
    return CF_TRUE;
}

/* `in` decoded in steps of `step`, up to `most`; the caller frees io->out. */
static cfi_inflated run(cfi_inflate_io* io, const unsigned char* in, size_t n,
                        size_t step, size_t most) {
    static if_work work;

    memset(io, 0, sizeof *io);
    io->in   = in;
    io->n    = n;
    io->more = more;
    g_step   = step;
    g_most   = most;
    return cfi_inflate(io, &work);
}

static void makes(const unsigned char* in, size_t n, const char* want, size_t want_n,
                  const char* what) {
    static const size_t steps[] = {1, 3, 64, 100000};
    size_t              i;

    for (i = 0; i < sizeof steps / sizeof steps[0]; ++i) {
        cfi_inflate_io io;
        cfi_inflated   got = run(&io, in, n, steps[i], 100000);

        check(got == CFI_INFLATE_DONE && io.at == n && io.used == want_n &&
                  (want_n == 0 || memcmp(io.out, want, want_n) == 0),
              what);
        free(io.out);
    }
    for (i = 0; i < n; ++i) {
        cfi_inflate_io io;
        check(run(&io, in, i, 64, 100000) != CFI_INFLATE_DONE, "cut anywhere");
        free(io.out);
    }
}

static void refuses(const unsigned char* in, size_t n, const char* what) {
    cfi_inflate_io io;

    check(run(&io, in, n, 64, 100000) == CFI_INFLATE_BAD, what);
    free(io.out);
}

/* A stream stopped at `most` bytes, which are those of `want`. */
static void full(const unsigned char* in, size_t n, const char* want, size_t most,
                 const char* what) {
    cfi_inflate_io io;
    cfi_inflated   got = run(&io, in, n, 64, most);

    check(got == CFI_INFLATE_FULL && io.used == most && memcmp(io.out, want, most) == 0,
          what);
    free(io.out);
}

static void test_blocks(void) {
    static const unsigned char stored[] = {0x00, 0x03, 0x00, 0xfc, 0xff, 'a', 'b', 'c',
                                           0x01, 0x02, 0x00, 0xfd, 0xff, 'd', 'e'};
    static const unsigned char none[]   = {0x03, 0x00};
    static const unsigned char no_end[] = {0x01, 0x00, 0x00, 0xff, 0xff};
    /* 'a', then 258 bytes from one back. */
    static const unsigned char same[] = {0x4b, 0x1c, 0x05, 0x00};
    char                       a[259];

    makes(dynamic, sizeof dynamic, text, sizeof text - 1, "a dynamic block");
    makes(fixed, sizeof fixed, text, sizeof text - 1, "a block of the fixed codes");
    makes(stored, sizeof stored, "abcde", 5, "two stored blocks");
    makes(none, sizeof none, "", 0, "nothing but an end");
    makes(no_end, sizeof no_end, "", 0, "a stored block of nothing");
    memset(a, 'a', sizeof a);
    makes(same, sizeof same, a, sizeof a, "a match longer than its distance");

    full(dynamic, sizeof dynamic, text, 100, "a limit, with what is before it");
    full(same, sizeof same, a, 1, "a limit inside a match");
    full(stored, sizeof stored, "ab", 2, "and inside a stored block");
}

/* Bits, first bit lowest, as RFC 1951 numbers them. */
static unsigned char g_bits[64];
static size_t        g_at;

static void put(unsigned v, unsigned n) {
    for (; n != 0; --n, v >>= 1, ++g_at) {
        g_bits[g_at / 8u] =
            (unsigned char)(g_bits[g_at / 8u] | ((v & 1u) << (g_at % 8u)));
    }
}

static void start(void) {
    memset(g_bits, 0, sizeof g_bits);
    g_at = 0;
}

/* A dynamic block whose length codes are 0, 1 and 18, of 2, 1 and 2 bits:
   0 is 10, 1 is 0 and 18 is 11, written first bit first. */
static void lengths_begin(unsigned nlen, unsigned ndist) {
    unsigned i;

    start();
    put(5, 3);
    put(nlen - 257u, 5);
    put(ndist - 1u, 5);
    put(18u - 4u, 4);
    for (i = 0; i < 18u; ++i) { /* 16 17 18 0 8 7 9 6 10 5 11 4 12 3 13 2 14 1 */
        put((i == 2u || i == 3u) ? 2u : (i == 17u) ? 1u : 0u, 3);
    }
}

static void lengths_zero(unsigned n) {
    put(3, 2);
    put(n - 11u, 7);
}

/* The lengths of 'a' and of the end, one bit each, then `ndist` distances. */
static void codes_a_end(unsigned ndist) {
    lengths_begin(257, ndist);
    lengths_zero(97);
    put(0, 1);
    lengths_zero(138);
    lengths_zero(20);
    put(0, 1);
}

static void test_wrong(void) {
    static const unsigned char kind[]     = {0x07};
    static const unsigned char length[]   = {0x01, 0x01, 0x00, 0xff, 0xff, 'x'};
    static const unsigned char far[]      = {0x4b, 0x04, 0x12, 0x00};
    static const unsigned char litlen[]   = {0x1b, 0x03};       /* symbol 286 */
    static const unsigned char dist30[]   = {0x4b, 0x04, 0x3d}; /* distance code 30 */
    static const unsigned char too_many[] = {0xfd, 0x00, 0x00, 0x00};
    cfi_inflate_io             io;

    refuses(kind, sizeof kind, "a block of the fourth kind");
    refuses(length, sizeof length, "a stored block whose lengths differ");
    refuses(far, sizeof far, "a distance before the start");
    refuses(litlen, sizeof litlen, "a length code there is not");
    refuses(dist30, sizeof dist30, "a distance code there is not");
    refuses(too_many, sizeof too_many, "more than 286 codes");

    /* One distance code, unused, is a set that is not full and allowed. */
    codes_a_end(1);
    put(0, 1);
    put(0, 1); /* 'a' */
    put(1, 1); /* the end */
    makes(g_bits, (g_at + 7u) / 8u, "a", 1, "one code of one bit");

    codes_a_end(2);
    put(1, 2);
    put(1, 2); /* no distance at all */
    put(0, 1);
    put(1, 1);
    makes(g_bits, (g_at + 7u) / 8u, "a", 1, "no distance code");

    codes_a_end(3);
    put(0, 1);
    put(0, 1);
    put(0, 1); /* three codes of one bit */
    refuses(g_bits, sizeof g_bits, "a set too full");

    /* No end: 'a' and 'b' only. */
    lengths_begin(257, 1);
    lengths_zero(97);
    put(0, 1);
    put(0, 1);
    lengths_zero(138);
    lengths_zero(20);
    put(1, 2);
    refuses(g_bits, sizeof g_bits, "a block with no end");

    /* Lengths that run past the last code. */
    lengths_begin(257, 1);
    lengths_zero(138);
    lengths_zero(138);
    refuses(g_bits, sizeof g_bits, "lengths past the last code");

    /* 16 repeats the length before it, and there is none: 16 and 0, a bit each. */
    start();
    put(5, 3);
    put(0, 5);
    put(0, 5);
    put(0, 4);
    put(1, 3);
    put(0, 3);
    put(0, 3);
    put(1, 3);
    put(1, 1);
    refuses(g_bits, sizeof g_bits, "a repeat with nothing before it");

    /* One length code only: not a full set. */
    start();
    put(5, 3);
    put(0, 5);
    put(0, 5);
    put(0, 4);
    put(0, 9);
    put(1, 3);
    refuses(g_bits, sizeof g_bits, "length codes that are not a full set");

    check(run(&io, kind, sizeof kind, 64, 10) == CFI_INFLATE_BAD && io.block == 1,
          "the block is counted");
    free(io.out);
}

int main(void) {
    test_blocks();
    test_wrong();
    return cf_test_done();
}

#else

int main(void) {
    return cf_test_done();
}

#endif
