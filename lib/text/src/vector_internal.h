/*
 * vector_internal.h - sixteen bytes at once for the scans of this library, where the
 * compiler's own target has them: SSE2, which every x86-64 processor has, so nothing
 * is asked of the processor at run time (D-309). VECTOR_BYTES is not defined
 * elsewhere, and the scans go by words, with the same answers.
 */

#ifndef CONFIGFORGE_TEXT_VECTOR_INTERNAL_H
#define CONFIGFORGE_TEXT_VECTOR_INTERNAL_H

#include "configforge/cf_port.h"

#include "word_internal.h"

#if CF_WORD_LITTLE && defined(__SSE2__) && !defined(CF_NO_SIMD)

#include <emmintrin.h>
#include <stddef.h>

#define VECTOR_BYTES ((size_t)16u)

CF_INLINE __m128i vector_load(const char* p) {
    return _mm_loadu_si128((const __m128i*)(const void*)p);
}

CF_INLINE __m128i vector_all(unsigned b) {
    return _mm_set1_epi8((char)(unsigned char)b);
}

/* A bit for each byte, the first byte's lowest: its top one. */
CF_INLINE unsigned vector_mask(__m128i v) {
    return (unsigned)_mm_movemask_epi8(v);
}

/* All ones in each byte that is b, that is at least b, that is at most b. */
CF_INLINE __m128i vector_is(__m128i v, unsigned b) {
    return _mm_cmpeq_epi8(v, vector_all(b));
}

CF_INLINE __m128i vector_from(__m128i v, unsigned b) {
    return _mm_cmpeq_epi8(_mm_max_epu8(v, vector_all(b)), v);
}

CF_INLINE __m128i vector_upto(__m128i v, unsigned b) {
    return _mm_cmpeq_epi8(_mm_min_epu8(v, vector_all(b)), v);
}

/* The place of the lowest bit of m, which is not 0. */
CF_INLINE size_t vector_first(unsigned m) {
    return (size_t)__builtin_ctz(m);
}

#endif

#endif
