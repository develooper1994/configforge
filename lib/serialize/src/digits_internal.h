/*
 * digits_internal.h - the one loop that the readers of text have for the digits of a
 * number they are at. What the digits are worth past an i64, and every other form of
 * a number, is cf_numeric.h's.
 */

#ifndef CONFIGFORGE_SERIALIZE_DIGITS_INTERNAL_H
#define CONFIGFORGE_SERIALIZE_DIGITS_INTERNAL_H

#include "configforge/cf_port.h"

#include <stddef.h>

/* The most digits whose number an i64 holds whatever they are, and a u64. */
#define DIGITS_I64 ((size_t)18u)
#define DIGITS_U64 ((size_t)19u)

/* The decimal digits at *pp, put after those that *w has: how many they are. *w is
   the number while all its digits are DIGITS_U64 at most; past that it has wrapped,
   as an unsigned number may, and is of no use. */
CF_INLINE size_t digits_read(const char** pp, const char* end, cf_u64* w) {
    const char* const start = *pp;
    const char*       p     = start;
    cf_u64            v     = *w;

    while ((p < end) && cf_is_digit((unsigned char)*p)) {
        v = (v * (cf_u64)10) + (cf_u64)((unsigned)(unsigned char)*p & 0x0Fu);
        ++p;
    }
    *w  = v;
    *pp = p;
    return (size_t)(p - start);
}

#endif
