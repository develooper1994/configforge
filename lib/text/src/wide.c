/*
 * wide.c - thirty-two bytes at once for the long runs of this library's scans, on an
 * x86-64 processor that has AVX2, and sixty-four for the check of UTF-8 on one that has
 * AVX-512, which is asked for when the program runs (D-309). Each function here only
 * says how far a scan may go on: from a place where fewer than a block is left, or
 * where the block has a byte that the scan stops at, the scan by sixteen finds the
 * answer as it does without this file. C89.
 */

#include "configforge/cf_port.h"

#include "vector_internal.h"

#include <stddef.h>

#ifdef VECTOR_WIDE

#include <emmintrin.h>
#include <immintrin.h>

/* The instructions are for these functions alone: the rest of the library runs on every
   processor of its target. */
#define WIDE __attribute__((target("avx2")))

#define WIDE_BYTES ((size_t)32u)
#define WIDE_STEP ((size_t)64u)
#define WIDE_ASCII_STEP ((size_t)128u)

WIDE CF_INLINE __m256i wide_load(const char* p) {
    const void* const at = p;

    return _mm256_loadu_si256((const __m256i*)at);
}

WIDE CF_INLINE __m256i wide_all(unsigned b) {
    return _mm256_set1_epi8((char)(unsigned char)b);
}

/* All ones in each byte that is b, and that is at most b. */
WIDE CF_INLINE __m256i wide_is(__m256i v, unsigned b) {
    return _mm256_cmpeq_epi8(v, wide_all(b));
}

WIDE CF_INLINE __m256i wide_upto(__m256i v, unsigned b) {
    return _mm256_cmpeq_epi8(_mm256_min_epu8(v, wide_all(b)), v);
}

/* Each byte of v less b, 0 where b is more. */
WIDE CF_INLINE __m256i wide_less(__m256i v, unsigned b) {
    return _mm256_subs_epu8(v, wide_all(b));
}

WIDE CF_INLINE __m256i wide_or(__m256i a, __m256i b) {
    return _mm256_or_si256(a, b);
}

WIDE CF_INLINE __m256i wide_xor(__m256i a, __m256i b) {
    return _mm256_xor_si256(a, b);
}

/* A bit for each byte, the first byte's lowest: its top one. */
WIDE CF_INLINE unsigned wide_mask(__m256i v) {
    return (unsigned)_mm256_movemask_epi8(v);
}

/* cf_text_plain's: `quote` is one of 0x20 to 0x3F. Turned about 0x20 with the quote,
   what is below 0x20 stays there and the quote is 0x20: one question for both. */
WIDE size_t cfi_wide_plain(const char* p, size_t n, char quote) {
    const __m256i turn = wide_all((unsigned)(unsigned char)quote ^ 0x20u);
    size_t        i    = 0u;

    while ((n - i) >= WIDE_STEP) {
        const __m256i a     = wide_load(&p[i]);
        const __m256i b     = wide_load(&p[i + WIDE_BYTES]);
        const __m256i least = _mm256_min_epu8(wide_xor(a, turn), wide_xor(b, turn));
        const __m256i slash = wide_or(wide_is(a, 0x5Cu), wide_is(b, 0x5Cu));
        const __m256i del   = wide_or(wide_is(a, 0x7Fu), wide_is(b, 0x7Fu));

        if (wide_mask(wide_or(wide_upto(least, 0x20u), wide_or(slash, del))) != 0u) {
            break;
        }
        i += WIDE_STEP;
    }
    return i;
}

/* cf_text_plain_ascii's, for any quote. */
WIDE size_t cfi_wide_plain_ascii(const char* p, size_t n, char quote) {
    size_t i = 0u;

    while ((n - i) >= WIDE_STEP) {
        const __m256i a = wide_load(&p[i]);
        const __m256i b = wide_load(&p[i + WIDE_BYTES]);
        const __m256i ends =
            wide_or(wide_is(a, (unsigned char)quote), wide_is(b, (unsigned char)quote));
        const __m256i slash = wide_or(wide_is(a, 0x5Cu), wide_is(b, 0x5Cu));
        const __m256i del   = wide_or(wide_is(a, 0x7Fu), wide_is(b, 0x7Fu));
        const __m256i low   = wide_upto(_mm256_min_epu8(a, b), 0x1Fu);

        if (wide_mask(wide_or(wide_or(wide_or(ends, slash), wide_or(del, low)),
                              wide_or(a, b))) != 0u) {
            break;
        }
        i += WIDE_STEP;
    }
    return i;
}

/* cfi_text_markup's. */
WIDE size_t cfi_wide_markup(const char* p, size_t n, char other) {
    size_t i = 0u;

    while ((n - i) >= WIDE_STEP) {
        const __m256i a = wide_load(&p[i]);
        const __m256i b = wide_load(&p[i + WIDE_BYTES]);
        const __m256i ends =
            wide_or(wide_is(a, (unsigned char)other), wide_is(b, (unsigned char)other));
        const __m256i tag  = wide_or(wide_is(a, 0x3Cu), wide_is(b, 0x3Cu));
        const __m256i ref  = wide_or(wide_is(a, 0x26u), wide_is(b, 0x26u));
        const __m256i none = wide_or(wide_is(a, 0xEFu), wide_is(b, 0xEFu));
        const __m256i low  = wide_upto(_mm256_min_epu8(a, b), 0x1Fu);

        if (wide_mask(wide_or(wide_or(wide_or(ends, tag), wide_or(ref, none)), low)) !=
            0u) {
            break;
        }
        i += WIDE_STEP;
    }
    return i;
}

/* A byte is a blank where the table gives it back for its low half: simdjson's question
   for white space, one look for the three. The first is for 0x20, 9 and 10 for the tab
   and the line feed; no other byte is the one at its place. */
static const unsigned char wide_blank[16] = {0x20u, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
                                             0xFFu, 0xFFu, 0xFFu, 0x09u, 0x0Au, 0xFFu,
                                             0xFFu, 0xFFu, 0xFFu, 0xFFu};

#define WIDE_COUNTS __attribute__((target("avx2,popcnt")))

/* A bit for each of the sixty-four bytes at p that is a blank, and in *feeds for each
   that is a line feed. */
WIDE_COUNTS CF_INLINE cf_u64 wide_blanks(const char* p, __m256i table, cf_u64* feeds) {
    const __m256i a = wide_load(p);
    const __m256i b = wide_load(p + WIDE_BYTES);

    *feeds =
        ((cf_u64)wide_mask(wide_is(b, 0x0Au)) << 32) | wide_mask(wide_is(a, 0x0Au));
    return ((cf_u64)wide_mask(_mm256_cmpeq_epi8(b, _mm256_shuffle_epi8(table, b)))
            << 32) |
           wide_mask(_mm256_cmpeq_epi8(a, _mm256_shuffle_epi8(table, a)));
}

/* Past the spaces, tabs and line feeds at p, to the first other byte or to where fewer
   than sixty-four are left. The lines are counted, and *line_start is behind the last
   line feed; it stays where there is none. */
WIDE_COUNTS const char* cfi_wide_blanks(const char* p, const char* end, unsigned* lines,
                                        const char** line_start) {
    const void* const at = wide_blank;
    const __m256i     table =
        _mm256_broadcastsi128_si256(_mm_loadu_si128((const __m128i*)at));

    while ((size_t)(end - p) >= WIDE_STEP) {
        cf_u64       feeds;
        const cf_u64 other = ~wide_blanks(p, table, &feeds);

        if (other != (cf_u64)0) {
            feeds &= (other - (cf_u64)1) & ~other; /* those below its first */
        }
        if (feeds != (cf_u64)0) {
            *lines += (unsigned)__builtin_popcountll(feeds);
            *line_start = &p[64 - __builtin_clzll(feeds)];
        }
        if (other != (cf_u64)0) {
            return &p[__builtin_ctzll(other)];
        }
        p += WIDE_STEP;
    }
    return p;
}

WIDE CF_INLINE cf_u64 wide_both(__m256i a, __m256i b, unsigned c) {
    return ((cf_u64)wide_mask(wide_is(b, c)) << 32) | wide_mask(wide_is(a, c));
}

WIDE void cfi_wide_marks(const char* p, cf_u64* m) {
    const __m256i low = wide_all(0x20u);
    const __m256i a   = wide_load(p);
    const __m256i b   = wide_load(p + WIDE_BYTES);
    const __m256i x   = wide_or(a, low); /* '[' as '{', ']' as '}' */
    const __m256i y   = wide_or(b, low);

    m[0] = wide_both(a, b, 0x22u);
    m[1] = wide_both(a, b, 0x5Cu);
    m[2] = wide_both(x, y, 0x7Bu);
    m[3] = wide_both(x, y, 0x7Du);
}

WIDE_COUNTS const char* cfi_wide_quote(const char* p, const char* end, cf_u64* carry) {
    while ((size_t)(end - p) >= WIDE_STEP) {
        const __m256i a     = wide_load(p);
        const __m256i b     = wide_load(p + WIDE_BYTES);
        const cf_u64  back  = wide_both(a, b, 0x5Cu);
        cf_u64        quote = wide_both(a, b, 0x22u);

        if ((back | *carry) != (cf_u64)0) {
            quote &= ~vector_escaped(back, carry);
        }
        if (quote != (cf_u64)0) {
            *carry = 0;
            return &p[__builtin_ctzll(quote)];
        }
        p += WIDE_STEP;
    }
    return p;
}

/* The run of ASCII. */
WIDE size_t cfi_wide_ascii(const char* p, size_t n) {
    size_t i = 0u;

    while ((n - i) >= WIDE_ASCII_STEP) {
        const __m256i a = wide_or(wide_load(&p[i]), wide_load(&p[i + WIDE_BYTES]));
        const __m256i b = wide_or(wide_load(&p[i + (2u * WIDE_BYTES)]),
                                  wide_load(&p[i + (3u * WIDE_BYTES)]));

        if (wide_mask(wide_or(a, b)) != 0u) {
            break;
        }
        i += WIDE_ASCII_STEP;
    }
    return i;
}

/* What a byte and the one before it can be wrong by, a bit for each, as Keiser and
   Lemire have it ("Validating UTF-8 In Less Than One Instruction Per Byte", 2021): the
   bit is set in all three tables only where the pair is so. The tables are asked by the
   halves of the first byte and the upper half of the second. */
#define WIDE_SHORT 0x01u /* no continuation where one is due */
#define WIDE_LONG 0x02u  /* a continuation behind ASCII */
#define WIDE_OVER3 0x04u /* E0 and below A0 */
#define WIDE_HALF 0x08u  /* ED and A0 or more */
#define WIDE_MORE 0x10u  /* F4 and 90 or more, or above F4 */
#define WIDE_OVER2 0x20u /* C0 or C1 */
#define WIDE_OVER4 0x40u /* F0 and below 90; above F4 and below 90 too */
#define WIDE_TWO 0x80u   /* two continuations: right behind E0 or more, and then only */
#define WIDE_ANY (WIDE_SHORT | WIDE_LONG | WIDE_TWO) /* the lower half says nothing */
#define WIDE_HIGH (WIDE_ANY | WIDE_MORE | WIDE_OVER4)

/* By the upper and the lower half of the first byte, and the upper half of the second.
 */
static const unsigned char wide_upper1[16] = {WIDE_LONG,
                                              WIDE_LONG,
                                              WIDE_LONG,
                                              WIDE_LONG,
                                              WIDE_LONG,
                                              WIDE_LONG,
                                              WIDE_LONG,
                                              WIDE_LONG,
                                              WIDE_TWO,
                                              WIDE_TWO,
                                              WIDE_TWO,
                                              WIDE_TWO,
                                              WIDE_SHORT | WIDE_OVER2,
                                              WIDE_SHORT,
                                              WIDE_SHORT | WIDE_OVER3 | WIDE_HALF,
                                              WIDE_SHORT | WIDE_MORE | WIDE_OVER4};
static const unsigned char wide_lower1[16] = {WIDE_ANY | WIDE_OVER3 | WIDE_OVER2 |
                                                  WIDE_OVER4,
                                              WIDE_ANY | WIDE_OVER2,
                                              WIDE_ANY,
                                              WIDE_ANY,
                                              WIDE_ANY | WIDE_MORE,
                                              WIDE_HIGH,
                                              WIDE_HIGH,
                                              WIDE_HIGH,
                                              WIDE_HIGH,
                                              WIDE_HIGH,
                                              WIDE_HIGH,
                                              WIDE_HIGH,
                                              WIDE_HIGH,
                                              WIDE_HIGH | WIDE_HALF,
                                              WIDE_HIGH,
                                              WIDE_HIGH};
static const unsigned char wide_upper2[16] = {
    WIDE_SHORT,
    WIDE_SHORT,
    WIDE_SHORT,
    WIDE_SHORT,
    WIDE_SHORT,
    WIDE_SHORT,
    WIDE_SHORT,
    WIDE_SHORT,
    WIDE_LONG | WIDE_OVER2 | WIDE_TWO | WIDE_OVER3 | WIDE_OVER4,
    WIDE_LONG | WIDE_OVER2 | WIDE_TWO | WIDE_OVER3 | WIDE_MORE,
    WIDE_LONG | WIDE_OVER2 | WIDE_TWO | WIDE_HALF | WIDE_MORE,
    WIDE_LONG | WIDE_OVER2 | WIDE_TWO | WIDE_HALF | WIDE_MORE,
    WIDE_SHORT,
    WIDE_SHORT,
    WIDE_SHORT,
    WIDE_SHORT};

/* The table of sixteen bytes at t, for each half of a vector. */
WIDE CF_INLINE __m256i wide_table(const unsigned char* t) {
    const void* const at = t;

    return _mm256_broadcastsi128_si256(_mm_loadu_si128((const __m128i*)at));
}

/* The upper half of each byte. */
WIDE CF_INLINE __m256i wide_upper(__m256i v) {
    return _mm256_and_si256(_mm256_srli_epi16(v, 4), wide_all(0x0Fu));
}

/* What the tables say of each byte and the one before it. */
WIDE CF_INLINE __m256i wide_pair(__m256i one, __m256i v, __m256i first_upper,
                                 __m256i first_lower, __m256i second_upper) {
    const __m256i low = _mm256_and_si256(one, wide_all(0x0Fu));

    return _mm256_and_si256(
        _mm256_and_si256(_mm256_shuffle_epi8(first_upper, wide_upper(one)),
                         _mm256_shuffle_epi8(first_lower, low)),
        _mm256_shuffle_epi8(second_upper, wide_upper(v)));
}

/* The top bit, where the byte two before is E0 or more or the one three before F0. */
WIDE CF_INLINE __m256i wide_due(const char* p) {
    const __m256i due =
        wide_or(wide_less(wide_load(p - 2), 0x60u), wide_less(wide_load(p - 3), 0x70u));

    return _mm256_and_si256(due, wide_all(0x80u));
}

/* Not zero in each byte of the thirty-two at p that is wrong, given the three before.
   In three parts, for each step has a place of its own on the stack where a compiler is
   told not to optimise. */
WIDE CF_INLINE __m256i wide_wrong(const char* p, __m256i v, __m256i first_upper,
                                  __m256i first_lower, __m256i second_upper) {
    return wide_xor(wide_due(p), wide_pair(wide_load(p - 1), v, first_upper,
                                           first_lower, second_upper));
}

#ifdef VECTOR_WIDEST
/* The same by sixty-four, for this check alone: it has some twenty operations a block,
   where the scans above have few, and those were 5 to 14% slower by registers of this
   width in runs of up to four thousand bytes (D-309). */
#define WIDEST __attribute__((target("avx512f,avx512bw")))
#define WIDEST_BYTES ((size_t)64u)

WIDEST CF_INLINE __m512i widest_load(const char* p) {
    const void* const at = p;

    return _mm512_loadu_si512(at);
}

WIDEST CF_INLINE __m512i widest_all(unsigned b) {
    return _mm512_set1_epi8((char)(unsigned char)b);
}

WIDEST CF_INLINE __m512i widest_table(const unsigned char* t) {
    const void* const at = t;

    return _mm512_broadcast_i32x4(_mm_loadu_si128((const __m128i*)at));
}

WIDEST CF_INLINE __m512i widest_upper(__m512i v) {
    return _mm512_and_si512(_mm512_srli_epi16(v, 4), widest_all(0x0Fu));
}

/* cfi_wide_utf8's, a block at a time. */
WIDEST static size_t widest_utf8(const char* p, size_t at, size_t n) {
    const __m512i first_upper  = widest_table(wide_upper1);
    const __m512i first_lower  = widest_table(wide_lower1);
    const __m512i second_upper = widest_table(wide_upper2);
    size_t        i            = at;

    while ((n - i) >= WIDEST_BYTES) {
        const __m512i v    = widest_load(&p[i]);
        const __m512i one  = widest_load(&p[i - 1u]);
        const __m512i pair = _mm512_and_si512(
            _mm512_and_si512(
                _mm512_shuffle_epi8(first_upper, widest_upper(one)),
                _mm512_shuffle_epi8(first_lower,
                                    _mm512_and_si512(one, widest_all(0x0Fu)))),
            _mm512_shuffle_epi8(second_upper, widest_upper(v)));
        const __m512i due = _mm512_or_si512(
            _mm512_subs_epu8(widest_load(&p[i - 2u]), widest_all(0x60u)),
            _mm512_subs_epu8(widest_load(&p[i - 3u]), widest_all(0x70u)));
        const __m512i wrong =
            _mm512_xor_si512(_mm512_and_si512(due, widest_all(0x80u)), pair);

        if (_mm512_test_epi8_mask(wrong, wrong) != 0u) {
            break;
        }
        i += WIDEST_BYTES;
        if (_mm512_movepi8_mask(v) == 0u) {
            break;
        }
    }
    return i;
}
#endif

/* utf8_steps of utf8.c without its last word: the blocks from `at` on that have nothing
   wrong, up to one that is all ASCII. A character may be cut where they end. */
WIDE size_t cfi_wide_utf8(const char* p, size_t at, size_t n) {
    const __m256i first_upper  = wide_table(wide_upper1);
    const __m256i first_lower  = wide_table(wide_lower1);
    const __m256i second_upper = wide_table(wide_upper2);
    size_t        i            = at;

#ifdef VECTOR_WIDEST
    if (((n - i) >= WIDEST_BYTES) && vector_widest()) {
        i = widest_utf8(p, i, n);
    }
#endif
    while ((n - i) >= WIDE_STEP) {
        const __m256i a     = wide_load(&p[i]);
        const __m256i b     = wide_load(&p[i + WIDE_BYTES]);
        const __m256i wrong = wide_or(
            wide_wrong(&p[i], a, first_upper, first_lower, second_upper),
            wide_wrong(&p[i + WIDE_BYTES], b, first_upper, first_lower, second_upper));

        if (_mm256_testz_si256(wrong, wrong) == 0) {
            break;
        }
        i += WIDE_STEP;
        if (wide_mask(wide_or(a, b)) == 0u) {
            break;
        }
    }
    return i;
}

#else

/* No function is here: a translation unit has to have something in it. */
typedef int cfi_wide_none;

#endif
