/*
 * digits_internal.h - the one loop that the readers of text have for the digits of a
 * number they are at. What the digits are worth past an i64, and every other form of
 * a number, is cf_numeric.h's.
 */

#ifndef CONFIGFORGE_SERIALIZE_DIGITS_INTERNAL_H
#define CONFIGFORGE_SERIALIZE_DIGITS_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_text.h"

#include <stddef.h>

/* The most digits whose number a u64 holds, whatever they are. */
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

/* The same of what is mostly long, as a fraction is: eight digits at once while there
   are as many, by fast_float's way of adding a word's digits up in pairs. The word is
   put together from its bytes, which a compiler makes one load of. */
CF_INLINE size_t digits_read_long(const char** pp, const char* end, cf_u64* w) {
    const cf_u64      ones  = CF_U64_MAX / (cf_u64)0xFFu;
    const char* const start = *pp;
    const char*       p     = start;
    cf_u64            v     = *w;

    while ((size_t)(end - p) >= 8u) {
        const unsigned char* const b = (const unsigned char*)p;
        const cf_u64 low  = (cf_u64)b[0] | ((cf_u64)b[1] << 8) | ((cf_u64)b[2] << 16) |
                            ((cf_u64)b[3] << 24) | ((cf_u64)b[4] << 32) |
                            ((cf_u64)b[5] << 40) | ((cf_u64)b[6] << 48) |
                            ((cf_u64)b[7] << 56);
        const cf_u64 high = ones * 0xF0u;
        cf_u64       d;

        /* '0' to '9' are 0x30 to 0x39: six more leaves those in the row of 3. */
        if (((low & high) != (ones * 0x30u)) ||
            (((low + (ones * 0x06u)) & high) != (ones * 0x30u))) {
            break;
        }
        d = low - (ones * 0x30u);
        d = (d * 10u) + (d >> 8); /* pairs, in every other byte */
        {
            const cf_u64 pairs  = ((cf_u64)0xFFu << 32) | 0xFFu;
            const cf_u64 first  = ((cf_u64)1000000u << 32) | 100u;
            const cf_u64 second = ((cf_u64)10000u << 32) | 1u;

            d = (((d & pairs) * first) + (((d >> 16) & pairs) * second)) >> 32;
        }
        v = (v * (cf_u64)100000000u) + (d & (cf_u64)0xFFFFFFFFu);
        p += 8;
    }
    *w  = v;
    *pp = p;
    return (size_t)(p - start) + digits_read(pp, end, w);
}

/* One digit more of *w: CF_FALSE, and *w as it was, where a u64 does not hold it. For
   digits that are not beside each other in memory, or not decimal. */
CF_INLINE cf_bool digits_put(cf_u64* w, unsigned d, unsigned base) {
    if (*w > ((CF_U64_MAX - (cf_u64)d) / (cf_u64)base)) {
        return CF_FALSE;
    }
    *w = (*w * (cf_u64)base) + (cf_u64)d;
    return CF_TRUE;
}

/* The digits of `base`, 16 at most, at *pp, put after those that *w has: how many they
   are. They are read to their end where a u64 does not hold them, which *over says. */
CF_INLINE size_t digits_read_base(const char** pp, const char* end, unsigned base,
                                  cf_u64* w, cf_bool* over) {
    const char* const start = *pp;
    const char*       p     = start;

    while (p < end) {
        const int d = cf_text_hex_value((int)(unsigned char)*p);

        if ((d < 0) || ((unsigned)d >= base)) {
            break;
        }
        if (!digits_put(w, (unsigned)d, base)) {
            *over = CF_TRUE;
        }
        ++p;
    }
    *pp = p;
    return (size_t)(p - start);
}

/* The integer that n digits, worth w, are: CF_FALSE where an i64 does not hold it. */
CF_INLINE cf_bool digits_i64(size_t n, cf_u64 w, cf_bool neg, cf_i64* out) {
    if ((n > DIGITS_U64) || (w > (cf_u64)CF_I64_MAX)) {
        return CF_FALSE;
    }
    /* Times 1 or -1: signs come in no order that a processor could guess. */
    *out = (cf_i64)w * ((cf_i64)1 - ((cf_i64)neg * 2));
    return CF_TRUE;
}

#if CF_WITH_REAL
/* The real of n digits worth w, the last `frac` of them after the point, times ten to
   the en digits worth e, or to minus them. CF_FALSE where its text has to be read:
   more digits than a word holds, or a number that one step does not settle. */
CF_INLINE cf_bool digits_f64(size_t n, cf_u64 w, size_t frac, size_t en, cf_u64 e,
                             cf_bool less, cf_bool neg, double* out) {
    double d = 0.0;
    int    exp10;

    if ((n > DIGITS_U64) || (en > 4u)) {
        return CF_FALSE;
    }
    exp10 = ((less != CF_FALSE) ? -(int)e : (int)e) - (int)frac;
    if (!cf_f64_from_decimal(w, exp10, &d)) {
        return CF_FALSE;
    }
    *out = (neg != CF_FALSE) ? -d : d;
    return CF_TRUE;
}
#endif

#endif
