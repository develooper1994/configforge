/*
 * lanes_simd.c - `cf_bench lanes-simd`: hand-written SSE2 (x86-64) and NEON
 * (AArch64) forms of four of lanes' operations against its word backend and
 * its loops (P-13, D-169). They are here and nowhere in the library: this is
 * the measurement a backend would have to be decided by.
 *
 *   cf_bench lanes-simd            the table: MB/s as ratios, best of fifteen
 *   cf_bench lanes-simd --check    every operation against the loops, over
 *                                  every length to 70 and offset to 15
 *
 * Both are the baseline of their processors, so nothing is detected.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "lanes/lanes.h"

/* Called by bench.c's main. */
int run_lanes_simd(int argc, char** argv);

#if defined(__SSE2__) || defined(_M_X64)
#define SIMD_NAME "sse2"
#define SIMD_ISA LANES_ISA_SSE2
#include <emmintrin.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif

typedef __m128i simd_v;

static simd_v simd_load(const unsigned char* p) {
    return _mm_loadu_si128((const __m128i*)(const void*)p);
}

/* The index of the first byte of a compare's answer that is set; 16: none. */
static size_t simd_first(simd_v v) {
    const unsigned mask = (unsigned)_mm_movemask_epi8(v);

    if (mask == 0u) {
        return 16u;
    }
#if defined(_MSC_VER)
    {
        unsigned long at;

        (void)_BitScanForward(&at, mask);
        return (size_t)at;
    }
#else
    return (size_t)__builtin_ctz(mask);
#endif
}

static simd_v simd_all(unsigned char c) {
    return _mm_set1_epi8((char)c);
}

static simd_v simd_eq(simd_v a, simd_v b) {
    return _mm_cmpeq_epi8(a, b);
}

/* Bytes of `a` not above `bound`, unsigned. */
static simd_v simd_le(simd_v a, simd_v bound) {
    return _mm_cmpeq_epi8(_mm_min_epu8(a, bound), a);
}

/* The bytes from 0x80: their own top bit is what simd_first asks for. */
static simd_v simd_high(simd_v a) {
    return a;
}

/* How many bytes of `blocks` blocks, 255 at most, are c. */
static size_t simd_count(const unsigned char* p, size_t blocks, simd_v c) {
    simd_v        acc = _mm_setzero_si128();
    unsigned char sums[16];
    size_t        i;
    size_t        low = 0, high = 0;

    for (i = 0; i < blocks; ++i) {
        acc = _mm_sub_epi8(acc, simd_eq(simd_load(p + 16u * i), c));
    }
    _mm_storeu_si128((__m128i*)(void*)sums, _mm_sad_epu8(acc, _mm_setzero_si128()));
    low  = (size_t)sums[0] | ((size_t)sums[1] << 8);
    high = (size_t)sums[8] | ((size_t)sums[9] << 8);
    return low + high;
}

#elif defined(__aarch64__)
#define SIMD_NAME "neon"
#define SIMD_ISA LANES_ISA_NEON
#include <arm_neon.h>

typedef uint8x16_t simd_v;

static simd_v simd_load(const unsigned char* p) {
    return vld1q_u8(p);
}

/* Four bits a byte: NEON has no movemask. */
static size_t simd_first(simd_v v) {
    const uint64_t mask =
        vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(v), 4)), 0);

    return (mask == 0u) ? 16u : (size_t)__builtin_ctzl((unsigned long)mask) / 4u;
}

static simd_v simd_all(unsigned char c) {
    return vdupq_n_u8(c);
}

static simd_v simd_eq(simd_v a, simd_v b) {
    return vceqq_u8(a, b);
}

static simd_v simd_le(simd_v a, simd_v bound) {
    return vcleq_u8(a, bound);
}

static simd_v simd_high(simd_v a) {
    return vcgeq_u8(a, vdupq_n_u8(0x80u));
}

static size_t simd_count(const unsigned char* p, size_t blocks, simd_v c) {
    simd_v acc = vdupq_n_u8(0u);
    size_t i;

    for (i = 0; i < blocks; ++i) {
        acc = vsubq_u8(acc, simd_eq(simd_load(p + 16u * i), c));
    }
    return (size_t)vaddlvq_u8(acc);
}
#endif

#if defined(SIMD_NAME)

static size_t simd_find_byte(const unsigned char* p, size_t n, unsigned char c) {
    const simd_v want = simd_all(c);
    size_t       i    = 0;

    for (; n - i >= 16u; i += 16u) {
        const size_t at = simd_first(simd_eq(simd_load(p + i), want));

        if (at < 16u) {
            return i + at;
        }
    }
    while (i < n && p[i] != c) {
        ++i;
    }
    return i;
}

static size_t simd_find_lt(const unsigned char* p, size_t n, unsigned char c) {
    simd_v bound;
    size_t i = 0;

    if (c == 0u) {
        return n;
    }
    bound = simd_all((unsigned char)(c - 1u));
    for (; n - i >= 16u; i += 16u) {
        const size_t at = simd_first(simd_le(simd_load(p + i), bound));

        if (at < 16u) {
            return i + at;
        }
    }
    while (i < n && p[i] >= c) {
        ++i;
    }
    return i;
}

static size_t simd_ascii_run(const unsigned char* p, size_t n) {
    size_t i = 0;

    for (; n - i >= 16u; i += 16u) {
        const size_t at = simd_first(simd_high(simd_load(p + i)));

        if (at < 16u) {
            return i + at;
        }
    }
    while (i < n && p[i] < 0x80u) {
        ++i;
    }
    return i;
}

static size_t simd_count_byte(const unsigned char* p, size_t n, unsigned char c) {
    const simd_v want  = simd_all(c);
    size_t       i     = 0;
    size_t       count = 0;

    while (n - i >= 16u) {
        const size_t left = (n - i) / 16u;
        const size_t take = (left < 255u) ? left : 255u;

        count += simd_count(p + i, take, want);
        i += 16u * take;
    }
    for (; i < n; ++i) {
        count += (p[i] == c) ? 1u : 0u;
    }
    return count;
}

enum { OP_FIND_BYTE, OP_FIND_LT, OP_ASCII_RUN, OP_COUNT_BYTE, OPS };

static const char* const g_op[OPS] = {"find_byte", "find_lt", "ascii_run",
                                      "count_byte"};

static size_t simd_call(const lanes_ops* o, int op, const unsigned char* p, size_t n,
                        unsigned char c) {
    switch (op) {
    case OP_FIND_BYTE:
        return o->find_byte(p, n, c);
    case OP_FIND_LT:
        return o->find_lt(p, n, c);
    case OP_ASCII_RUN:
        return o->ascii_run(p, n);
    default:
        return o->count_byte(p, n, c);
    }
}

/* The four, in a table as a backend's would be: what is measured has the call
   through a pointer in it, as the word backend's figures have. */
static void simd_table(lanes_ops* o) {
    *o            = *lanes_scalar();
    o->name       = SIMD_NAME;
    o->isa        = SIMD_ISA;
    o->find_byte  = simd_find_byte;
    o->find_lt    = simd_find_lt;
    o->ascii_run  = simd_ascii_run;
    o->count_byte = simd_count_byte;
}

/* Every length to 70 and offset to 15, in a block of exactly that size, so that
   valgrind or ASan sees a byte read past it. */
static int simd_check(const lanes_ops* o) {
    static const unsigned char wanted[] = {0, 1, 0x20, 0x7F, 0x80, 0xFF};
    unsigned long              x        = 1;
    size_t                     n, off, i, w;
    int                        op;

    for (n = 0; n <= 70u; ++n) {
        for (off = 0; off <= 15u; ++off) {
            unsigned char* b = (unsigned char*)malloc(off + n + 1u);
            int            round;

            if (b == NULL) {
                printf("lanes-simd: out of memory\n");
                return 1;
            }
            for (round = 0; round < 6; ++round) {
                memset(b, 0xA5, off);
                for (i = 0; i < n; ++i) {
                    x = (x * 1103515245UL + 12345UL) & 0xFFFFFFFFUL;
                    /* odd rounds: letters but for one byte, so that a run is long */
                    b[off + i] = (unsigned char)((round & 1) ? 'a' + (int)(i % 26u)
                                                             : (int)(x >> 16 & 0xFFu));
                }
                if ((round & 1) && n != 0u) {
                    b[off + (size_t)(x >> 8) % n] = wanted[(size_t)round];
                }
                b[off + n] = 0xA5; /* past the end: never the answer's */
                for (op = 0; op < OPS; ++op) {
                    for (w = 0; w < sizeof wanted; ++w) {
                        const size_t s =
                            simd_call(lanes_scalar(), op, b + off, n, wanted[w]);
                        const size_t v = simd_call(o, op, b + off, n, wanted[w]);

                        if (s != v) {
                            printf("lanes-simd: %s n=%lu off=%lu c=%u: scalar %lu, "
                                   "%s %lu\n",
                                   g_op[op], (unsigned long)n, (unsigned long)off,
                                   (unsigned)wanted[w], (unsigned long)s, o->name,
                                   (unsigned long)v);
                            free(b);
                            return 1;
                        }
                    }
                }
            }
            free(b);
        }
    }
    printf("lanes-simd: %s answers as the loops do\n", o->name);
    return 0;
}

static volatile size_t g_simd_sink;

static double simd_rate(const lanes_ops* o, int op, const unsigned char* d, size_t n,
                        unsigned char c) {
    const size_t iters = (size_t)(16u * 1024u * 1024u) / n;
    double       best  = 0.0;
    int          rep;

    for (rep = 0; rep < 15; ++rep) {
        const clock_t t0  = clock();
        size_t        acc = 0;
        size_t        i;
        double        sec;

        for (i = 0; i < iters; ++i) {
            acc += simd_call(o, op, d, n, c);
        }
        sec         = (double)(clock() - t0) / (double)CLOCKS_PER_SEC;
        g_simd_sink = acc;
        sec         = (sec > 0.0) ? sec : 1e-9;
        if ((double)n * (double)iters / sec > best) {
            best = (double)n * (double)iters / sec;
        }
    }
    return best;
}

/* Read again before each measurement: a compiler that saw which function is
   called would inline it here and take it out of the loop, and the library's
   own backends, in other files, would be measured by another rule. */
static const lanes_ops* volatile g_simd;

int run_lanes_simd(int argc, char** argv) {
    static const size_t        spans[] = {8, 16, 64, 256, 4096};
    static const unsigned char c[OPS]  = {';', 0x20, 0, ';'};
    static unsigned char       d[4096];
    static lanes_ops           simd;
    size_t                     s, i;
    int                        op;

    simd_table(&simd);
    g_simd = &simd;
    if (argc > 2 && strcmp(argv[2], "--check") == 0) {
        return simd_check(g_simd);
    }
    if (lanes_swar() == NULL) {
        printf("cf_bench lanes-simd: this build has no word backend\n");
        return 0;
    }
    printf("| Operation | %s against |", g_simd->name);
    for (s = 0; s < sizeof spans / sizeof spans[0]; ++s) {
        printf(" %lu |", (unsigned long)spans[s]);
    }
    printf("\n|---|---|---:|---:|---:|---:|---:|\n");
    for (op = 0; op < OPS; ++op) {
        double   swar[5], loops[5];
        unsigned who;

        for (i = 0; i < sizeof d; ++i) {
            d[i] =
                (unsigned char)((op == OP_COUNT_BYTE && i % 8u == 0u)
                                    ? ';'
                                    : "abcdefghijklmnopqrstuvwxyz0123456789"[i % 36u]);
        }
        for (s = 0; s < 5u; ++s) {
            const double v = simd_rate(g_simd, op, d, spans[s], c[op]);

            swar[s]  = v / simd_rate(lanes_swar(), op, d, spans[s], c[op]);
            loops[s] = v / simd_rate(lanes_scalar(), op, d, spans[s], c[op]);
        }
        for (who = 0; who < 2u; ++who) {
            printf("| `%s` | %s |", g_op[op],
                   (who == 0u) ? lanes_swar()->name : "the loop");
            for (s = 0; s < 5u; ++s) {
                printf(" %.2f |", (who == 0u) ? swar[s] : loops[s]);
            }
            printf("\n");
        }
    }
    return 0;
}

#else

int run_lanes_simd(int argc, char** argv) {
    (void)argc;
    (void)argv;
    printf("cf_bench lanes-simd: neither x86-64 nor AArch64: nothing to measure\n");
    return 0;
}

#endif
