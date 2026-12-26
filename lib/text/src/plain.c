/*
 * plain.c - the run of bytes a quoted string takes as they are, eight at a
 * time: strings are most of a document, and most of a string is this.
 */

#include "configforge/cf_text.h"

#include "configforge/cf_port.h"

#include "vector_internal.h"
#include "word_internal.h"

#include <stddef.h>

/* The top bit of each byte that a string takes as it is, high ones too. */
static cf_u64 plain_bytes(cf_u64 w, cf_u64 quotes) {
    return (((w & WORD_LOW) + WORD_ALL(0x60u)) | w) & word_nonzero(w ^ quotes) &
           word_nonzero(w ^ WORD_ALL(0x5Cu)) & word_nonzero(w ^ WORD_ALL(0x7Fu));
}

#ifdef VECTOR_BYTES
/* All ones in each byte that a string does not take as it is. */
static __m128i plain_stops(__m128i v, char quote) {
    return _mm_or_si128(
        _mm_or_si128(vector_is(v, (unsigned char)quote), vector_is(v, 0x5Cu)),
        _mm_or_si128(vector_is(v, 0x7Fu), vector_upto(v, 0x1Fu)));
}
#endif

size_t cf_text_plain(const char* p, size_t n, char quote) {
    const cf_u64 quotes = WORD_ALL((unsigned char)quote);
    size_t       i      = 0u;

#ifdef VECTOR_BYTES
    while ((n - i) >= VECTOR_BYTES) {
        const __m128i  v    = vector_load(&p[i]);
        const unsigned stop = vector_mask(plain_stops(v, quote));

        if (stop != 0u) {
            return i + vector_first(stop);
        }
        i += VECTOR_BYTES;
    }
    if (i != 0u) { /* the last sixteen again, without what was seen */
        const size_t   from = n - VECTOR_BYTES;
        const __m128i  v    = vector_load(&p[from]);
        const unsigned stop = vector_mask(plain_stops(v, quote)) >> (i - from);

        return (stop != 0u) ? (i + vector_first(stop)) : n;
    }
#endif
    while ((n - i) >= WORD_BYTES) {
        const cf_u64 stop = ~plain_bytes(word_load(&p[i]), quotes) & WORD_TOP;

        if (stop != (cf_u64)0) {
#if CF_WORD_LITTLE
            return i + word_first(stop);
#else
            break;
#endif
        }
        i += WORD_BYTES;
    }
    while ((i < n) && ((unsigned char)p[i] >= 0x20u) && (p[i] != quote) &&
           (p[i] != '\\') && (p[i] != '\x7F')) {
        ++i;
    }
    return i;
}

size_t cf_text_plain_ascii(const char* p, size_t n, char quote) {
    const cf_u64 quotes = WORD_ALL((unsigned char)quote);
    size_t       i      = 0u;

#ifdef VECTOR_BYTES
    while ((n - i) >= VECTOR_BYTES) {
        const __m128i  v    = vector_load(&p[i]);
        const unsigned stop = vector_mask(_mm_or_si128(plain_stops(v, quote), v));

        if (stop != 0u) {
            return i + vector_first(stop);
        }
        i += VECTOR_BYTES;
    }
    if (i != 0u) { /* the last sixteen again, without what was seen */
        const size_t   from = n - VECTOR_BYTES;
        const __m128i  v    = vector_load(&p[from]);
        const unsigned stop =
            vector_mask(_mm_or_si128(plain_stops(v, quote), v)) >> (i - from);

        return (stop != 0u) ? (i + vector_first(stop)) : n;
    }
#endif
    while ((n - i) >= WORD_BYTES) {
        const cf_u64 w = word_load(&p[i]);

        const cf_u64 stop = ~(plain_bytes(w, quotes) & ~w) & WORD_TOP;

        if (stop != (cf_u64)0) {
#if CF_WORD_LITTLE
            return i + word_first(stop);
#else
            break;
#endif
        }
        i += WORD_BYTES;
    }
    while ((i < n) && ((unsigned char)p[i] >= 0x20u) && ((unsigned char)p[i] < 0x7Fu) &&
           (p[i] != quote) && (p[i] != '\\')) {
        ++i;
    }
    return i;
}

#ifdef VECTOR_BYTES
/* All ones in each byte that XML's text does not take as it is. */
static __m128i markup_stops(__m128i v, char other) {
    return _mm_or_si128(
        _mm_or_si128(
            _mm_or_si128(vector_is(v, (unsigned char)other), vector_is(v, 0x3Cu)),
            _mm_or_si128(vector_is(v, 0x26u), vector_is(v, 0xEFu))),
        vector_upto(v, 0x1Fu));
}
#endif

size_t cfi_text_markup(const char* p, size_t n, char other) {
    const cf_u64 last = WORD_ALL((unsigned char)other);
    size_t       i    = 0u;

#ifdef VECTOR_BYTES
    while ((n - i) >= VECTOR_BYTES) {
        const __m128i  v    = vector_load(&p[i]);
        const unsigned stop = vector_mask(markup_stops(v, other));

        if (stop != 0u) {
            return i + vector_first(stop);
        }
        i += VECTOR_BYTES;
    }
    if (i != 0u) { /* the last sixteen again, without what was seen */
        const size_t   from = n - VECTOR_BYTES;
        const __m128i  v    = vector_load(&p[from]);
        const unsigned stop = vector_mask(markup_stops(v, other)) >> (i - from);

        return (stop != 0u) ? (i + vector_first(stop)) : n;
    }
#endif
    while ((n - i) >= WORD_BYTES) {
        const cf_u64 w = word_load(&p[i]);
        const cf_u64 m = (((w & WORD_LOW) + WORD_ALL(0x60u)) | w) &
                         word_nonzero(w ^ last) & word_nonzero(w ^ WORD_ALL(0x3Cu)) &
                         word_nonzero(w ^ WORD_ALL(0x26u)) &
                         word_nonzero(w ^ WORD_ALL(0xEFu));

        if ((m & WORD_TOP) != WORD_TOP) {
#if CF_WORD_LITTLE
            return i + word_first(~m & WORD_TOP);
#else
            break;
#endif
        }
        i += WORD_BYTES;
    }
    while ((i < n) && ((unsigned char)p[i] >= 0x20u) && (p[i] != '<') &&
           (p[i] != '&') && (p[i] != other) && (p[i] != '\xEF')) {
        ++i;
    }
    return i;
}
