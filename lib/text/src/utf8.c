/*
 * utf8.c - UTF-8 decoded, validated and encoded, once (D-102). C89.
 *
 * RFC 3629's: the shortest form only, no surrogate U+D800-U+DFFF, nothing
 * above U+10FFFF.
 */

#include "configforge/cf_text.h"

#include "configforge/cf_port.h"

#include <stddef.h>
#include <string.h>

size_t cf_text_utf8_decode(const char* p, const char* end, cf_u32* cp) {
    const unsigned char* u;
    size_t               k;
    size_t               i;
    cf_u32               v;

    if (p >= end) {
        return 0;
    }
    u = (const unsigned char*)p;
    if (u[0] < 0x80u) {
        *cp = u[0];
        return 1;
    }
    if ((u[0] >= 0xC2u) && (u[0] <= 0xDFu)) {
        k = 2;
        v = u[0] & 0x1Fu;
    } else if ((u[0] >= 0xE0u) && (u[0] <= 0xEFu)) {
        k = 3;
        v = u[0] & 0x0Fu;
    } else if ((u[0] >= 0xF0u) && (u[0] <= 0xF4u)) {
        k = 4;
        v = u[0] & 0x07u;
    } else {
        return 0;
    }
    if ((size_t)(end - p) < k) {
        return 0;
    }
    for (i = 1; i < k; ++i) {
        if ((u[i] & 0xC0u) != 0x80u) {
            return 0;
        }
        v = (v << 6) | (cf_u32)(u[i] & 0x3Fu);
    }
    if (((k == 3u) && (v < 0x800u)) ||
        ((k == 4u) && ((v < 0x10000u) || (v > 0x10FFFFu))) ||
        ((v >= 0xD800u) && (v <= 0xDFFFu))) {
        return 0;
    }
    *cp = v;
    return k;
}

/* Eight bytes as they lie: only their top bits are asked for, all at once, so the
   byte order means nothing. */
#define UTF8_WORD ((size_t)8u)
#define UTF8_TOP ((((cf_u64)0x80808080u) << 32) | (cf_u64)0x80808080u)

static cf_u64 utf8_load(const char* p) {
    cf_u64 w;

    (void)memcpy((void*)&w, (const void*)p, sizeof w);
    return w;
}

/* The bytes below 0x80 that begin at p, two words at a time while they last:
   most documents are nothing else. */
static size_t utf8_ascii(const char* p, size_t n) {
    size_t i = 0u;

    while (((n - i) >= (2u * UTF8_WORD)) &&
           (((utf8_load(&p[i]) | utf8_load(&p[i + UTF8_WORD])) & UTF8_TOP) == 0u)) {
        i += 2u * UTF8_WORD;
    }
    while (((n - i) >= UTF8_WORD) && ((utf8_load(&p[i]) & UTF8_TOP) == 0u)) {
        i += UTF8_WORD;
    }
    while ((i < n) && ((unsigned char)p[i] < 0x80u)) {
        ++i;
    }
    return i;
}

/* The length of the sequence that begins at p, whose first byte is not below
   0x80, or 0: cf_text_utf8_decode's answer without the code point. */
static size_t utf8_length(const unsigned char* p, size_t n) {
    size_t k = 0u;

    if ((n >= 2u) && ((p[1] & 0xC0u) == 0x80u)) {
        const unsigned char a = p[0];
        const unsigned char b = p[1];

        if (a < 0xE0u) {
            k = (a >= 0xC2u) ? 2u : 0u;
        } else if ((n >= 3u) && ((p[2] & 0xC0u) == 0x80u)) {
            if (a < 0xF0u) {
                /* no overlong form, no surrogate */
                k = (((a == 0xE0u) && (b < 0xA0u)) || ((a == 0xEDu) && (b > 0x9Fu)))
                        ? 0u
                        : 3u;
            } else if ((a <= 0xF4u) && (n >= 4u) && ((p[3] & 0xC0u) == 0x80u)) {
                /* no overlong form, nothing above U+10FFFF */
                k = (((a == 0xF0u) && (b < 0x90u)) || ((a == 0xF4u) && (b > 0x8Fu)))
                        ? 0u
                        : 4u;
            } else {
                /* no lead byte, or cut off */
            }
        } else {
            /* cut off */
        }
    }
    return k;
}

size_t cf_text_utf8_valid(const char* p, size_t n) {
    size_t i = utf8_ascii(p, n);
    size_t k = 1u;

    while ((i < n) && (k != 0u)) {
        k = utf8_length((const unsigned char*)&p[i], n - i);
        i += k;
        if ((i < n) && ((unsigned char)p[i] < 0x80u)) {
            i += utf8_ascii(&p[i], n - i);
        }
    }
    return i;
}

size_t cf_text_utf8_encode(cf_u32 cp, char out[4]) {
    if (cp < 0x80u) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800u) {
        out[0] = (char)(0xC0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2;
    }
    if (cp < 0x10000u) {
        out[0] = (char)(0xE0u | (cp >> 12));
        out[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3;
    }
    out[0] = (char)(0xF0u | (cp >> 18));
    out[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
    out[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
    out[3] = (char)(0x80u | (cp & 0x3Fu));
    return 4;
}
