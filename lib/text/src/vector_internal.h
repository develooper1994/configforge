/*
 * vector_internal.h - sixteen bytes at once for the scans of this library, where the
 * compiler's own target has them: SSE2, which every x86-64 processor has, NEON, which
 * every AArch64 one has, or WebAssembly's simd128, where the module is built with it
 * (-msimd128), so nothing is asked of the processor at run time (D-309). VECTOR_BYTES
 * is not defined elsewhere, nor with CF_NO_SIMD, and the scans go by words, with the
 * same answers.
 */

#ifndef CONFIGFORGE_TEXT_VECTOR_INTERNAL_H
#define CONFIGFORGE_TEXT_VECTOR_INTERNAL_H

#include "configforge/cf_port.h"

#include <stddef.h>

/* Only MSVC and what stands in for it define _M_X64 without CF_GNUC. */
#if !defined(CF_NO_SIMD)
#if (CF_GNUC && defined(__SSE2__)) || (defined(_M_X64) && !defined(_M_ARM64EC))
#define VECTOR_SSE2 1
#elif CF_GNUC && defined(__aarch64__) && defined(__ARM_NEON) && !defined(__AARCH64EB__)
#define VECTOR_NEON 1
#elif CF_GNUC && defined(__wasm_simd128__)
#define VECTOR_WASM 1
#else
/* words */
#endif
#endif

#if defined(VECTOR_SSE2) || defined(VECTOR_NEON) || defined(VECTOR_WASM)

#define VECTOR_BYTES ((size_t)16u)

#if defined(VECTOR_SSE2)

#include <emmintrin.h>

typedef __m128i vector;

CF_INLINE vector vector_load(const char* p) {
    const void* const at = p;

    return _mm_loadu_si128((const __m128i*)at);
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

/* A bit for each byte, the first byte's lowest: its top one. */
CF_INLINE unsigned vector_mask(vector v) {
    return (unsigned)_mm_movemask_epi8(v);
}

/* All ones in each byte that is b, that is at least b, that is at most b. */
CF_INLINE vector vector_is(vector v, unsigned b) {
    return _mm_cmpeq_epi8(v, vector_all(b));
}

CF_INLINE vector vector_upto(vector v, unsigned b) {
    return _mm_cmpeq_epi8(_mm_min_epu8(v, vector_all(b)), v);
}

CF_INLINE vector vector_xor(vector a, vector b) {
    return _mm_xor_si128(a, b);
}

/* Each byte of v less b, 0 where b is more. */
CF_INLINE vector vector_less(vector v, unsigned b) {
    return _mm_subs_epu8(v, vector_all(b));
}

/* All ones in each byte that is below b, both with a sign: 0x80 is the lowest. */
CF_INLINE vector vector_below(vector v, unsigned b) {
    return _mm_cmplt_epi8(v, vector_all(b));
}

/* Each byte of a less that of b, modulo 256; and the sum of the bytes of v. */
CF_INLINE vector vector_minus(vector a, vector b) {
    return _mm_sub_epi8(a, b);
}

/* The greater, and the lesser, of each two bytes. */
CF_INLINE vector vector_max(vector a, vector b) {
    return _mm_max_epu8(a, b);
}

CF_INLINE vector vector_min(vector a, vector b) {
    return _mm_min_epu8(a, b);
}

CF_INLINE unsigned vector_sum(vector v) {
    const __m128i two = _mm_sad_epu8(v, _mm_setzero_si128());

    return (unsigned)_mm_cvtsi128_si32(two) + (unsigned)_mm_extract_epi16(two, 4);
}

#elif defined(VECTOR_WASM)

#include <wasm_simd128.h>

typedef v128_t vector;

CF_INLINE vector vector_load(const char* p) {
    return wasm_v128_load(p);
}

CF_INLINE vector vector_all(unsigned b) {
    return wasm_u8x16_splat((unsigned char)b);
}

CF_INLINE vector vector_or(vector a, vector b) {
    return wasm_v128_or(a, b);
}

CF_INLINE vector vector_and(vector a, vector b) {
    return wasm_v128_and(a, b);
}

CF_INLINE unsigned vector_mask(vector v) {
    return (unsigned)wasm_i8x16_bitmask(v);
}

CF_INLINE vector vector_is(vector v, unsigned b) {
    return wasm_i8x16_eq(v, vector_all(b));
}

CF_INLINE vector vector_upto(vector v, unsigned b) {
    return wasm_u8x16_le(v, vector_all(b));
}

CF_INLINE vector vector_xor(vector a, vector b) {
    return wasm_v128_xor(a, b);
}

CF_INLINE vector vector_less(vector v, unsigned b) {
    return wasm_u8x16_sub_sat(v, vector_all(b));
}

CF_INLINE vector vector_below(vector v, unsigned b) {
    return wasm_i8x16_lt(v, vector_all(b));
}

CF_INLINE vector vector_minus(vector a, vector b) {
    return wasm_i8x16_sub(a, b);
}

CF_INLINE vector vector_max(vector a, vector b) {
    return wasm_u8x16_max(a, b);
}

CF_INLINE vector vector_min(vector a, vector b) {
    return wasm_u8x16_min(a, b);
}

CF_INLINE unsigned vector_sum(vector v) {
    const vector four =
        wasm_u32x4_extadd_pairwise_u16x8(wasm_u16x8_extadd_pairwise_u8x16(v));

    return (unsigned)wasm_i32x4_extract_lane(four, 0) +
           (unsigned)wasm_i32x4_extract_lane(four, 1) +
           (unsigned)wasm_i32x4_extract_lane(four, 2) +
           (unsigned)wasm_i32x4_extract_lane(four, 3);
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

CF_INLINE vector vector_upto(vector v, unsigned b) {
    return vcleq_u8(v, vector_all(b));
}

CF_INLINE vector vector_xor(vector a, vector b) {
    return veorq_u8(a, b);
}

CF_INLINE vector vector_less(vector v, unsigned b) {
    return vqsubq_u8(v, vector_all(b));
}

CF_INLINE vector vector_below(vector v, unsigned b) {
    return vcltq_s8(vreinterpretq_s8_u8(v), vreinterpretq_s8_u8(vector_all(b)));
}

CF_INLINE vector vector_minus(vector a, vector b) {
    return vsubq_u8(a, b);
}

CF_INLINE vector vector_max(vector a, vector b) {
    return vmaxq_u8(a, b);
}

CF_INLINE vector vector_min(vector a, vector b) {
    return vminq_u8(a, b);
}

CF_INLINE unsigned vector_sum(vector v) {
    return (unsigned)vaddlvq_u8(v);
}

#endif

/* The place of the lowest bit of m, and of the highest; m is not 0. */
#if CF_GNUC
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

/* Thirty-two bytes at once, for long runs (wide.c): AVX2, which not every x86-64
   processor has, so it is asked of the one that the program runs on. The compiler's own
   question reads a word that its runtime made before main, and asks whether the system
   keeps the registers too. CF_NO_AVX2 leaves it out. MSVC has no such way here. */
#if defined(VECTOR_SSE2) && CF_HAVE_AVX2_ASKED && !defined(CF_NO_AVX2)
#define VECTOR_WIDE 1

/* The bytes that a scan by sixteen looks at itself before it asks for more. */
#define VECTOR_LONG ((size_t)128u)

CF_INLINE cf_bool vector_wide(void) {
    return (__builtin_cpu_supports("avx2") != 0) ? CF_TRUE : CF_FALSE;
}

/* Sixty-four, inside cfi_wide_utf8: AVX-512, on a processor that has VBMI2 too.
   Those before it slow down for registers of this width, and stay with AVX2.
   CF_NO_AVX512 leaves it out, and so does a build that is not optimized, where each
   register is kept on the stack: 2.4 KB of it. */
#if CF_HAVE_AVX512_ASKED && !defined(CF_NO_AVX512) && defined(__OPTIMIZE__)
#define VECTOR_WIDEST 1

CF_INLINE cf_bool vector_widest(void) {
    return ((__builtin_cpu_supports("avx512bw") != 0) &&
            (__builtin_cpu_supports("avx512vbmi2") != 0))
               ? CF_TRUE
               : CF_FALSE;
}
#endif

size_t cfi_wide_plain(const char* p, size_t n, char quote);
size_t cfi_wide_plain_ascii(const char* p, size_t n, char quote);
size_t cfi_wide_markup(const char* p, size_t n, char other);
size_t cfi_wide_ascii(const char* p, size_t n);
/* The bytes of the sixty-four at p that are a quote, a backslash, an opening bracket
   and a closing one, of either kind: a bit for each, in that order in m. */
void cfi_wide_marks(const char* p, cf_u64* m);
/* The first quote at p or behind it that no backslash escapes, or where fewer than
   sixty-four bytes are left; *carry is whether the byte there is escaped. */
const char* cfi_wide_quote(const char* p, const char* end, cf_u64* carry);
const char* cfi_wide_blanks(const char* p, const char* end, unsigned* lines,
                            const char** line_start);
size_t      cfi_wide_utf8(const char* p, size_t at, size_t n);
#endif

#endif

/* The bytes that a backslash before them escapes; *carry is whether the last one of the
   block before does. simdjson's, by an addition that runs through each row of them. */
CF_INLINE cf_u64 vector_escaped(cf_u64 back, cf_u64* carry) {
    const cf_u64 even  = ((cf_u64)0x55555555u << 32) | (cf_u64)0x55555555u;
    const cf_u64 b     = back & ~*carry;
    const cf_u64 after = (b << 1) | *carry;
    const cf_u64 odd   = b & ~even & ~after;
    const cf_u64 sum   = odd + b;

    *carry = (sum < b) ? (cf_u64)1 : (cf_u64)0;
    return (even ^ (sum << 1)) & after;
}

#endif
