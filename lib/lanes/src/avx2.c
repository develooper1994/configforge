/* Optional x86-64 backend. Only selected after the generic code checks ISA/OS. */
#include "lanes/lanes.h"

#ifdef LANES_AVX2_EXPERIMENT
#include <immintrin.h>
#include <string.h>

#ifdef LANES_PREFIX_CF
#define lanes_avx2_table cf_lanes_avx2_table
#endif
const lanes_ops* lanes_avx2_table(void);
#define AVX2 __attribute__((target("avx2,no-avx512f")))
#define WIDE __attribute__((target("avx2,no-avx512f"), noinline))
#define WIDTH 32u

static AVX2 __m256i load(const unsigned char* p) {
    return _mm256_loadu_si256((const __m256i_u*)(const void*)p);
}

static WIDE size_t wide_find_byte(const unsigned char* p, size_t n, unsigned char c) {
    size_t        i      = 0;
    const __m256i needle = _mm256_set1_epi8((char)c);

    for (; n - i >= WIDTH; i += WIDTH) {
        const unsigned mask =
            (unsigned)_mm256_movemask_epi8(_mm256_cmpeq_epi8(load(p + i), needle));
        if (mask != 0u)
            return i + (size_t)__builtin_ctz(mask);
    }
    return i == n ? n : i + lanes_scalar()->find_byte(p + i, n - i, c);
}

static WIDE size_t wide_find_lt(const unsigned char* p, size_t n, unsigned char c) {
    size_t        i      = 0;
    const __m256i sign   = _mm256_set1_epi8((char)0x80);
    const __m256i needle = _mm256_set1_epi8((char)(c ^ 0x80u));
    for (; n - i >= WIDTH; i += WIDTH) {
        const __m256i  x = _mm256_xor_si256(load(p + i), sign);
        const unsigned mask =
            (unsigned)_mm256_movemask_epi8(_mm256_cmpgt_epi8(needle, x));
        if (mask != 0u)
            return i + (size_t)__builtin_ctz(mask);
    }
    return i == n ? n : i + lanes_scalar()->find_lt(p + i, n - i, c);
}

static WIDE size_t wide_ascii_run(const unsigned char* p, size_t n) {
    size_t i = 0;
    for (; n - i >= WIDTH; i += WIDTH) {
        const unsigned mask = (unsigned)_mm256_movemask_epi8(load(p + i));
        if (mask != 0u)
            return i + (size_t)__builtin_ctz(mask);
    }
    return i == n ? n : i + lanes_scalar()->ascii_run(p + i, n - i);
}

static WIDE size_t wide_utf8_valid(const unsigned char* p, size_t n) {
    size_t k;
    k = wide_ascii_run(p, n);
    return k == n ? n : k + lanes_scalar()->utf8_valid(p + k, n - k);
}

static WIDE size_t wide_count_byte(const unsigned char* p, size_t n, unsigned char c) {
    size_t        i = 0, count = 0;
    const __m256i needle = _mm256_set1_epi8((char)c);
    for (; n - i >= WIDTH; i += WIDTH) {
        const unsigned mask =
            (unsigned)_mm256_movemask_epi8(_mm256_cmpeq_epi8(load(p + i), needle));
        count += (size_t)__builtin_popcount(mask);
    }
    return i == n ? count : count + lanes_scalar()->count_byte(p + i, n - i, c);
}

static WIDE size_t wide_find_any(const unsigned char* p, size_t n,
                                 const lanes_set* set) {
    unsigned char lo[16], hi[16];
    __m128i       lo16, hi16;
    __m256i       low, high;
    const __m256i mask4 = _mm256_set1_epi8(15);
    const __m256i mask3 = _mm256_set1_epi8(7);
    const __m256i bits = _mm256_setr_epi8(1, 2, 4, 8, 16, 32, 64, (char)128, 1, 2, 4, 8,
                                          16, 32, 64, (char)128, 1, 2, 4, 8, 16, 32, 64,
                                          (char)128, 1, 2, 4, 8, 16, 32, 64, (char)128);
    const __m256i zero = _mm256_setzero_si256();
    size_t        i;
    for (i = 0; i < 16u; ++i) {
        lo[i] = set->bits[2u * i];
        hi[i] = set->bits[2u * i + 1u];
    }
    memcpy(&lo16, lo, sizeof lo16);
    memcpy(&hi16, hi, sizeof hi16);
    low  = _mm256_broadcastsi128_si256(lo16);
    high = _mm256_broadcastsi128_si256(hi16);
    for (i = 0; n - i >= WIDTH; i += WIDTH) {
        const __m256i x     = load(p + i);
        const __m256i upper = _mm256_and_si256(_mm256_srli_epi16(x, 4), mask4);
        /* Byte bit 3 chooses one of the two bytes for this upper nibble. */
        const __m256i member = _mm256_blendv_epi8(_mm256_shuffle_epi8(low, upper),
                                                  _mm256_shuffle_epi8(high, upper),
                                                  _mm256_slli_epi16(x, 4));
        const __m256i which  = _mm256_shuffle_epi8(bits, _mm256_and_si256(x, mask3));
        const __m256i missing =
            _mm256_cmpeq_epi8(_mm256_and_si256(member, which), zero);
        const unsigned mask = ~(unsigned)_mm256_movemask_epi8(missing);
        if (mask != 0u)
            return i + (size_t)__builtin_ctz(mask);
    }
    return i == n ? n : i + lanes_scalar()->find_any(p + i, n - i, set);
}

/* Keep tiny spans out of ISA-targeted code entirely. Dispatch once to an
 * immutable table; use the existing portable operation below its vector
 * horizon. This avoids an AVX prologue or vzeroupper for a tiny span. */
static size_t avx_find_byte(const unsigned char* p, size_t n, unsigned char c) {
    if (n < 32u) {
        const lanes_ops* fallback = lanes_swar();
        if (fallback == NULL)
            fallback = lanes_scalar();
        return fallback->find_byte(p, n, c);
    }
    return wide_find_byte(p, n, c);
}

static size_t avx_find_any(const unsigned char* p, size_t n, const lanes_set* set) {
    if (n < 128u) {
        return lanes_scalar()->find_any(p, n, set);
    }
    return wide_find_any(p, n, set);
}

static size_t avx_find_lt(const unsigned char* p, size_t n, unsigned char c) {
    if (n < 32u) {
        const lanes_ops* fallback = lanes_swar();
        if (fallback == NULL)
            fallback = lanes_scalar();
        return fallback->find_lt(p, n, c);
    }
    return wide_find_lt(p, n, c);
}

static size_t avx_ascii_run(const unsigned char* p, size_t n) {
    if (n < 32u) {
        const lanes_ops* fallback = lanes_swar();
        if (fallback == NULL)
            fallback = lanes_scalar();
        return fallback->ascii_run(p, n);
    }
    return wide_ascii_run(p, n);
}

static size_t avx_utf8_valid(const unsigned char* p, size_t n) {
    if (n < 64u) {
        return lanes_scalar()->utf8_valid(p, n);
    }
    return wide_utf8_valid(p, n);
}

static size_t avx_count_byte(const unsigned char* p, size_t n, unsigned char c) {
    if (n < 32u) {
        const lanes_ops* fallback = lanes_swar();
        if (fallback == NULL)
            fallback = lanes_scalar();
        return fallback->count_byte(p, n, c);
    }
    return wide_count_byte(p, n, c);
}

static int avx_digits8_fallback(const unsigned char* p, unsigned long* value) {
    return lanes_scalar()->digits8(p, value);
}

static const lanes_ops avx2_ops = {sizeof(lanes_ops),   "avx2",         LANES_ISA_AVX2,
                                   avx_find_byte,       avx_find_any,   avx_find_lt,
                                   avx_ascii_run,       avx_utf8_valid, avx_count_byte,
                                   avx_digits8_fallback};

const lanes_ops* lanes_avx2_table(void) {
    return &avx2_ops;
}
#endif
