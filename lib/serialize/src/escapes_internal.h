/*
 * escapes_internal.h - a run of escapes in a string, for the readers of JSON, TOML and
 * YAML: the ones that a string most often has, at the cursor's speed. Whatever is not
 * among them is left to cf_text_esc_decode, which has every rule and every refusal.
 */
#ifndef CF_ESCAPES_INTERNAL_H
#define CF_ESCAPES_INTERNAL_H

#include "configforge/cf_port.h"
#include "configforge/cf_text.h"

#include <stddef.h>

/* The letters from the space on that a reader's table says one byte of. */
#define ESCAPES_LETTERS 96

/* The most that a block for the strings that the stack has no room for grows to. */
#define ESCAPES_BLOCK ((size_t)16384)

CF_INLINE char escapes_letter(const char* letters, char c) {
    const int k = (int)(unsigned char)c - 0x20;

    if ((k < 0) || (k >= ESCAPES_LETTERS)) {
        return '\0';
    }
    return letters[k];
}

/* What a hexadecimal digit stands for, from '0' to 'g', and 16 for no digit. */
#define ESCAPES_DIGITS 56u
static const cf_u8 escapes_digits[ESCAPES_DIGITS] = {
    0u,  1u,  2u,  3u,  4u,  5u,  6u,  7u,  8u,  9u,  16u, 16u, 16u, 16u,
    16u, 16u, 16u, 10u, 11u, 12u, 13u, 14u, 15u, 16u, 16u, 16u, 16u, 16u,
    16u, 16u, 16u, 16u, 16u, 16u, 16u, 16u, 16u, 16u, 16u, 16u, 16u, 16u,
    16u, 16u, 16u, 16u, 16u, 16u, 16u, 10u, 11u, 12u, 13u, 14u, 15u, 16u};

/* A byte that is no digit, whatever it is, is the last of the table's. */
CF_INLINE cf_u32 escapes_digit(char c) {
    const unsigned k = (unsigned)(unsigned char)c - 0x30u;

    return (cf_u32)escapes_digits[(k < ESCAPES_DIGITS) ? k : (ESCAPES_DIGITS - 1u)];
}

/* The four hexadecimal digits at p, or CF_FALSE. */
CF_INLINE cf_bool escapes_hex4(const char* p, cf_u32* out) {
    const cf_u32 a = escapes_digit(p[0]);
    const cf_u32 b = escapes_digit(p[1]);
    const cf_u32 c = escapes_digit(p[2]);
    const cf_u32 d = escapes_digit(p[3]);

    *out = (a << 12) | (b << 8) | (c << 4) | d;
    return ((a | b | c | d) < 16u) ? CF_TRUE : CF_FALSE;
}

/* A character that is no surrogate, as cf_text_utf8_encode writes it, without a call.
 */
CF_INLINE size_t escapes_write(cf_u32 cp, char* to) {
    if (cp < 0x80u) {
        to[0] = (char)cp;
        return 1u;
    }
    if (cp < 0x800u) {
        to[0] = (char)(0xC0u | (cp >> 6));
        to[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2u;
    }
    if (cp < 0x10000u) {
        to[0] = (char)(0xE0u | (cp >> 12));
        to[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        to[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3u;
    }
    to[0] = (char)(0xF0u | (cp >> 18));
    to[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
    to[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
    to[3] = (char)(0x80u | (cp & 0x3Fu));
    return 4u;
}

/* The \u at p, twelve bytes before the end or more: past it, or NULL. With `pairs` a
   character past U+FFFF is two of them (JSON), without it eight digits after a \U. */
CF_INLINE const char* escapes_unicode(const char* p, cf_bool pairs, cf_u32* cp) {
    cf_u32 v  = 0u;
    cf_u32 lo = 0u;

    if (((p[1] != 'u') && ((p[1] != 'U') || (pairs != CF_FALSE))) ||
        (escapes_hex4(&p[2], &v) == CF_FALSE)) {
        return NULL;
    }
    if (p[1] == 'U') {
        if ((v > 0x10u) || (escapes_hex4(&p[6], &lo) == CF_FALSE)) {
            return NULL;
        }
        *cp = (v << 16) | lo;
        return ((*cp < 0xD800u) || (*cp > 0xDFFFu)) ? &p[10] : NULL;
    }
    if ((v < 0xD800u) || (v > 0xDFFFu)) {
        *cp = v;
        return &p[6];
    }
    if ((pairs == CF_FALSE) || (v > 0xDBFFu) || (p[6] != '\\') || (p[7] != 'u') ||
        (escapes_hex4(&p[8], &lo) == CF_FALSE) || (lo < 0xDC00u) || (lo > 0xDFFFu)) {
        return NULL;
    }
    *cp = 0x10000u + ((v - 0xD800u) << 10) + (lo - 0xDC00u);
    return &p[12];
}

/* The escapes that follow one another at *pp, without a look for plain text between
   two, as simdjson takes them; the string's length after them, `from` before. `dst` is
   NULL to measure, and has nothing written past `room`; the length stays below `cap`.
   It stops at whatever is not one that it knows, at one too near the end of the text,
   and where the four bytes that it may write have no room. */
CF_INLINE size_t escapes_run(const char* letters, cf_bool pairs, const char** pp,
                             const char* end, char* dst, size_t room, size_t cap,
                             size_t from) {
    const size_t least = (room < cap) ? room : cap;
    const char*  p     = *pp;
    size_t       n     = from;
    char         spare[4];

    /* Where the four bytes have room before either end, one test asks for both. */
    if ((dst != NULL) && (least > sizeof spare)) {
        const size_t stop = least - sizeof spare;

        while (((end - p) >= 12) && (n < stop) && (*p == '\\')) {
            const char  e     = escapes_letter(letters, p[1]);
            cf_u32      cp    = 0u;
            const char* after = NULL;

            if (e != '\0') {
                dst[n] = e;
                ++n;
                p += 2;
                continue;
            }
            after = escapes_unicode(p, pairs, &cp);
            if (after == NULL) {
                break;
            }
            n += escapes_write(cp, &dst[n]);
            p = after;
        }
    }
    /* Past the room, or without any, the rest is measured. */
    while (((end - p) >= 12) && (*p == '\\') && ((dst == NULL) || (n >= room)) &&
           ((cap - n) > sizeof spare)) {
        cf_u32      cp    = 0u;
        const char* after = NULL;

        if (escapes_letter(letters, p[1]) != '\0') {
            ++n;
            p += 2;
            continue;
        }
        after = escapes_unicode(p, pairs, &cp);
        if (after == NULL) {
            break;
        }
        n += escapes_write(cp, spare);
        p = after;
    }
    *pp = p;
    return n;
}

#endif
