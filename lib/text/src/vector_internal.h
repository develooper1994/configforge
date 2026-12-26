/*
 * vector_internal.h - sixteen bytes at once for the scans of this library, where the
 * compiler's own target has them: SSE2, which every x86-64 processor has, or NEON,
 * which every AArch64 one has, so nothing is asked of the processor at run time
 * (D-309). VECTOR_BYTES is not defined elsewhere, nor with CF_NO_SIMD, and the scans
 * go by words, with the same answers.
 */

#ifndef CONFIGFORGE_TEXT_VECTOR_INTERNAL_H
#define CONFIGFORGE_TEXT_VECTOR_INTERNAL_H

#include "configforge/cf_port.h"

#include <stddef.h>

#if !defined(CF_NO_SIMD) && (defined(__GNUC__) || defined(_MSC_VER))
#if defined(__SSE2__) || (defined(_M_X64) && !defined(_M_ARM64EC))
#define VECTOR_SSE2 1
#elif defined(__aarch64__) && defined(__ARM_NEON) && !defined(__AARCH64EB__)
#define VECTOR_NEON 1
#else
/* words */
#endif
#endif

#if defined(VECTOR_SSE2) || defined(VECTOR_NEON)

#define VECTOR_BYTES ((size_t)16u)

#if defined(VECTOR_SSE2)

#include <emmintrin.h>

typedef __m128i vector;

CF_INLINE vector vector_load(const char* p) {
    return _mm_loadu_si128((const __m128i*)(const void*)p);
}

CF_INLINE vector vector_all(unsigned b) {
    return _mm_set1_epi8((char)(unsigned char)b);
}

CF_INLINE vector vector_or(vector a, vector b) {
    return _mm_or_si128(a, b);
}

CF_INLINE vector vector_and(vector a, vector b) {
    return _mm_and_si128(a, b);
}

/* What b has and a has not. */
CF_INLINE vector vector_without(vector a, vector b) {
    return _mm_andnot_si128(a, b);
}

/* A bit for each byte, the first byte's lowest: its top one. */
CF_INLINE unsigned vector_mask(vector v) {
    return (unsigned)_mm_movemask_epi8(v);
}

/* All ones in each byte that is b, that is at least b, that is at most b. */
CF_INLINE vector vector_is(vector v, unsigned b) {
    return _mm_cmpeq_epi8(v, vector_all(b));
}

CF_INLINE vector vector_from(vector v, unsigned b) {
    return _mm_cmpeq_epi8(_mm_max_epu8(v, vector_all(b)), v);
}

CF_INLINE vector vector_upto(vector v, unsigned b) {
    return _mm_cmpeq_epi8(_mm_min_epu8(v, vector_all(b)), v);
}

/* v moved on by a byte, the last one of `before` coming in. */
CF_INLINE vector vector_later(vector before, vector v) {
    return _mm_or_si128(_mm_slli_si128(v, 1), _mm_srli_si128(before, 15));
}

#else /* NEON */

#include <arm_neon.h>

typedef uint8x16_t vector;

CF_INLINE vector vector_load(const char* p) {
    return vld1q_u8((const uint8_t*)(const void*)p);
}

CF_INLINE vector vector_all(unsigned b) {
    return vdupq_n_u8((uint8_t)b);
}

CF_INLINE vector vector_or(vector a, vector b) {
    return vorrq_u8(a, b);
}

CF_INLINE vector vector_and(vector a, vector b) {
    return vandq_u8(a, b);
}

CF_INLINE vector vector_without(vector a, vector b) {
    return vbicq_u8(b, a);
}

/* NEON has no movemask: a bit of its own is left in each byte, and the bytes of each
   half are added together. */
CF_INLINE unsigned vector_mask(vector v) {
    static const uint8_t places[16] = {1u, 2u, 4u, 8u, 16u, 32u, 64u, 128u,
                                       1u, 2u, 4u, 8u, 16u, 32u, 64u, 128u};
    const uint8x16_t     top        = vandq_u8(
        vreinterpretq_u8_s8(vshrq_n_s8(vreinterpretq_s8_u8(v), 7)), vld1q_u8(places));

    return (unsigned)vaddv_u8(vget_low_u8(top)) |
           ((unsigned)vaddv_u8(vget_high_u8(top)) << 8);
}

CF_INLINE vector vector_is(vector v, unsigned b) {
    return vceqq_u8(v, vector_all(b));
}

CF_INLINE vector vector_from(vector v, unsigned b) {
    return vcgeq_u8(v, vector_all(b));
}

CF_INLINE vector vector_upto(vector v, unsigned b) {
    return vcleq_u8(v, vector_all(b));
}

CF_INLINE vector vector_later(vector before, vector v) {
    return vextq_u8(before, v, 15);
}

#endif

/* The place of the lowest bit of m, and of the highest; m is not 0. */
#if defined(__GNUC__)
CF_INLINE size_t vector_first(unsigned m) {
    return (size_t)__builtin_ctz(m);
}

CF_INLINE size_t vector_last(unsigned m) {
    return (size_t)31u - (size_t)__builtin_clz(m);
}
#else
#include <intrin.h>

CF_INLINE size_t vector_first(unsigned m) {
    unsigned long at = 0u;

    (void)_BitScanForward(&at, (unsigned long)m);
    return (size_t)at;
}

CF_INLINE size_t vector_last(unsigned m) {
    unsigned long at = 0u;

    (void)_BitScanReverse(&at, (unsigned long)m);
    return (size_t)at;
}
#endif

#endif

#endif
