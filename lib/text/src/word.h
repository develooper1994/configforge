/*
 * word.h - eight bytes as one number for the scans of this library, and where in it the
 * first byte is that a scan stops at. C89, but for the one builtin that is asked for.
 */

#ifndef CONFIGFORGE_TEXT_WORD_H
#define CONFIGFORGE_TEXT_WORD_H

#include "configforge/cf_port.h"

#include <stddef.h>
#include <string.h>

#define WORD_BYTES ((size_t)8u)

/* The byte b in each of the eight. */
#define WORD_ALL(b)                                                                    \
    (((((cf_u64)0x01010101u) << 32) | (cf_u64)0x01010101u) * (cf_u64)(b))
#define WORD_LOW WORD_ALL(0x7Fu)
#define WORD_TOP WORD_ALL(0x80u)

/* 1 where the first byte in memory is a word's lowest, and the lowest bit set is one
   instruction away: word_first is there then. */
#if defined(__GNUC__) && defined(__BYTE_ORDER__) &&                                    \
    (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__) && defined(__SIZEOF_LONG_LONG__) &&    \
    (__SIZEOF_LONG_LONG__ == 8)
#define WORD_FIRST 1

/* The place of the first byte whose top bit is set in m, which is not 0. */
CF_INLINE size_t word_first(cf_u64 m) {
    return (size_t)__builtin_ctzll(m) / 8u;
}
#else
#define WORD_FIRST 0
#endif

CF_INLINE cf_u64 word_load(const char* p) {
    cf_u64 w;

    (void)memcpy((void*)&w, (const void*)p, sizeof w);
    return w;
}

/* The top bit of each byte that is not zero, and no other bit's worth. No byte carries
   into the next, so the answer is exact and does not hang on the byte order. */
CF_INLINE cf_u64 word_nonzero(cf_u64 w) {
    return ((w & WORD_LOW) + WORD_LOW) | w;
}

#endif
