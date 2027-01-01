/*
 * eight_internal.h - eight digits at once, for port.c, which writes integers, and
 * numeric.c, which writes reals. C89.
 */
#ifndef CONFIGFORGE_EIGHT_INTERNAL_H
#define CONFIGFORGE_EIGHT_INTERNAL_H

#include "configforge/cf_port.h"

#if CF_WORD_LITTLE
#define EIGHT_ZEROS (((cf_u64)0x30303030u << 32) | (cf_u64)0x30303030u)

/* The eight digits of v, which is below 10^8, one a byte and the first in the lowest:
   fours, then twos, then ones, each step on all parts of the word at once. */
CF_INLINE cf_u64 u64_eight(cf_u32 v) {
    cf_u64 part = (cf_u64)(v / 10000u) | ((cf_u64)(v % 10000u) << 32);
    cf_u64 up =
        ((part * (cf_u64)10486) >> 20) & (((cf_u64)0x7Fu << 32) | (cf_u64)0x7Fu);

    part = up | ((part - (up * (cf_u64)100)) << 16);
    up   = ((part * (cf_u64)103) >> 10) &
           (((cf_u64)0x000F000Fu << 32) | (cf_u64)0x000F000Fu);
    return up | ((part - (up * (cf_u64)10)) << 8);
}
#endif

#endif /* CONFIGFORGE_EIGHT_INTERNAL_H */
