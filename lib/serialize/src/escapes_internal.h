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

/* The four hexadecimal digits at p, or CF_FALSE. All four are looked at together, a
   byte of the word for each: a digit has its top bit set by the first pair of sums, a
   letter by the second, and a word where one byte has neither is refused. */
CF_INLINE cf_bool escapes_hex4(const char* p, cf_u32* out) {
    const cf_u32 w = (cf_u32)(unsigned char)p[0] | ((cf_u32)(unsigned char)p[1] << 8) |
                     ((cf_u32)(unsigned char)p[2] << 16) |
                     ((cf_u32)(unsigned char)p[3] << 24);
    const cf_u32 low   = w & 0x7F7F7F7Fu;
    const cf_u32 small = low | 0x20202020u;
    const cf_u32 digit = (low + 0x50505050u) & ~(low + 0x46464646u);
    const cf_u32 alpha = ((low & 0x40404040u) << 1) & (small + 0x1F1F1F1Fu) &
                         ~(small + 0x19191919u) & 0x80808080u;
    cf_u32       v     = (w & 0x0F0F0F0Fu) + ((alpha >> 7) * 9u);

    v    = ((v << 4) | (v >> 8)) & 0x00FF00FFu;
    *out = ((v & 0xFFu) << 8) | (v >> 16);
    return ((((digit | alpha) & ~w) & 0x80808080u) == 0x80808080u) ? CF_TRUE : CF_FALSE;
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
    const char* p = *pp;
    size_t      n = from;
    char        spare[4];

    while (((end - p) >= 12) && (*p == '\\') && ((cap - n) > sizeof spare)) {
        char*       to = spare;
        const char  e  = escapes_letter(letters, p[1]);
        const char* after;
        cf_u32      cp = 0u;

        if ((dst != NULL) && (n < room)) {
            if ((room - n) <= sizeof spare) {
                break;
            }
            to = &dst[n];
        }
        if (e != '\0') {
            *to = e;
            ++n;
            p += 2;
            continue;
        }
        after = escapes_unicode(p, pairs, &cp);
        if (after == NULL) {
            break;
        }
        n += cf_text_utf8_encode(cp, to);
        p = after;
    }
    *pp = p;
    return n;
}

#endif
