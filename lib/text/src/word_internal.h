/*
 * word_internal.h - eight bytes as one number for the scans of this library, and where
 * in it the first byte is that a scan stops at. C89, but for the one builtin that is
 * asked for.
 */

#ifndef CONFIGFORGE_TEXT_WORD_INTERNAL_H
#define CONFIGFORGE_TEXT_WORD_INTERNAL_H

#include "configforge/cf_port.h"

#include <stddef.h>
#include <string.h>

#define WORD_BYTES ((size_t)8u)

/* The byte b in each of the eight. */
#define WORD_ALL(b)                                                                    \
    (((((cf_u64)0x01010101u) << 32) | (cf_u64)0x01010101u) * (cf_u64)(b))
#define WORD_LOW WORD_ALL(0x7Fu)
#define WORD_TOP WORD_ALL(0x80u)

#if CF_WORD_LITTLE
/* The place of the first byte whose top bit is set in m, which is not 0. */
CF_INLINE size_t word_first(cf_u64 m) {
    return (size_t)__builtin_ctzll(m) / 8u;
}
#endif

CF_INLINE cf_u64 word_load(const char* p) {
    cf_u64 w;

    (void)memcpy((void*)&w, (const void*)p, sizeof w);
    return w;
}

#if CF_WORD_LITTLE
/* The n bytes at p, fewer than eight, as the first of a word whose others are zero:
   two or three reads that may overlap, and no loop. */
CF_INLINE cf_u64 word_short(const char* p, size_t n) {
    cf_u64 w = (cf_u64)0;

    if (n >= 4u) {
        cf_u32 first;
        cf_u32 last;

        (void)memcpy((void*)&first, (const void*)p, sizeof first);
        (void)memcpy((void*)&last, (const void*)&p[n - 4u], sizeof last);
        w = (cf_u64)first | ((cf_u64)last << (8u * (n - 4u)));
    } else if (n != 0u) {
        w = (cf_u64)(unsigned char)p[0] |
            ((cf_u64)(unsigned char)p[n >> 1] << (8u * (n >> 1))) |
            ((cf_u64)(unsigned char)p[n - 1u] << (8u * (n - 1u)));
    } else {
        /* nothing */
    }
    return w;
}
#endif

/* The top bit of each byte that is not zero, and no other bit's worth. No byte carries
   into the next, so the answer is exact and does not hang on the byte order. */
CF_INLINE cf_u64 word_nonzero(cf_u64 w) {
    return ((w & WORD_LOW) + WORD_LOW) | w;
}

#endif
