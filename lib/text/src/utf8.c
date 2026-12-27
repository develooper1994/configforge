/*
 * utf8.c - UTF-8 decoded, validated and encoded, once (D-102). C89.
 *
 * RFC 3629's: the shortest form only, no surrogate U+D800-U+DFFF, nothing
 * above U+10FFFF.
 */

#include "configforge/cf_text.h"

#include "configforge/cf_port.h"

#include "vector_internal.h"
#include "word_internal.h"

#include <stddef.h>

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

#ifdef VECTOR_BYTES
#define UTF8_ASCII_STEP ((size_t)64u)
#endif

/* The bytes below 0x80 that begin at p, by 64 with vectors and then two words at a time
   while they last: most documents are nothing else. */
CF_IN_PLACE size_t utf8_ascii_from(const char* p, size_t n, size_t i) {
#ifdef VECTOR_BYTES
    while ((i != 0u) && ((n - i) >= UTF8_ASCII_STEP)) {
        const vector low =
            vector_or(vector_or(vector_load(&p[i]), vector_load(&p[i + 16u])),
                      vector_or(vector_load(&p[i + 32u]), vector_load(&p[i + 48u])));

        if (vector_mask(vector_below(low, 0u)) != 0u) {
            break; /* the words find where */
        }
        i += UTF8_ASCII_STEP;
    }
#endif
    while (((n - i) >= (2u * WORD_BYTES)) &&
           (((word_load(&p[i]) | word_load(&p[i + WORD_BYTES])) & WORD_TOP) == 0u)) {
        i += 2u * WORD_BYTES;
    }
    while ((n - i) >= WORD_BYTES) {
        const cf_u64 high = word_load(&p[i]) & WORD_TOP;

        if (high != (cf_u64)0) {
#if CF_WORD_LITTLE
            return i + word_first(high);
#else
            break;
#endif
        }
        i += WORD_BYTES;
    }
    while ((i < n) && ((unsigned char)p[i] < 0x80u)) {
        ++i;
    }
    return i;
}

#ifdef VECTOR_WIDE
#define UTF8_ASCII_LONG ((size_t)256u)

/* Apart, so that a short text pays for nothing of the call. */
static CF_NOINLINE size_t utf8_ascii_long(const char* p, size_t n) {
    const size_t i = 2u * WORD_BYTES;

    return utf8_ascii_from(p, n, i + cfi_wide_ascii(&p[i], n - i));
}
#endif

static size_t utf8_ascii(const char* p, size_t n) {
    size_t i = 0u;

#ifdef VECTOR_BYTES
    /* From 16 to 64 bytes by four loads that lie over each other, whatever n is: a loop
       would guess its end wrong once for each short document. */
    if ((n >= VECTOR_BYTES) && (n <= UTF8_ASCII_STEP)) {
        const size_t rest = n - VECTOR_BYTES;
        const size_t a    = (rest < VECTOR_BYTES) ? rest : VECTOR_BYTES;
        const vector top =
            vector_or(vector_or(vector_load(p), vector_load(&p[a])),
                      vector_or(vector_load(&p[rest - a]), vector_load(&p[rest])));

        if (vector_mask(top) == 0u) {
            return n;
        }
    }
    /* The first two words are asked alone: a run between two letters is often short. */
    if ((n >= UTF8_ASCII_STEP) &&
        (((word_load(p) | word_load(&p[WORD_BYTES])) & WORD_TOP) == 0u)) {
#ifdef VECTOR_WIDE
        if ((n >= UTF8_ASCII_LONG) && vector_wide()) {
            return utf8_ascii_long(p, n);
        }
#endif
        i = 2u * WORD_BYTES;
    }
#endif
    return utf8_ascii_from(p, n, i);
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

/* One byte at a time without a branch: Per Vognsen's automaton, whose state is the
   shift that picks the next one out of the byte's row. A row for each of twelve
   classes of bytes for one for each byte: 352 bytes of tables, not two thousand, and
   what looks up the class is not what the next byte waits for. State 0 is refused and
   stays, 6 is between two characters, the others are inside one. */
#define UTF8_ROW(hi, lo) (((cf_u64)(hi) << 32) | (cf_u64)(lo))
#define UTF8_BETWEEN 6u
#define UTF8_BLOCK ((size_t)16u)

static const cf_u64 utf8_rows[12] = {
    UTF8_ROW(0x00000000u, 0x00000180u), UTF8_ROW(0x001200C0u, 0x12306000u),
    UTF8_ROW(0x000048C0u, 0x12306000u), UTF8_ROW(0x00004803u, 0x12306000u),
    UTF8_ROW(0x00000000u, 0x00000300u), UTF8_ROW(0x00000000u, 0x00000780u),
    UTF8_ROW(0x00000000u, 0x00000900u), UTF8_ROW(0x00000000u, 0x00000480u),
    UTF8_ROW(0x00000000u, 0x00000A80u), UTF8_ROW(0x00000000u, 0x00000600u),
    UTF8_ROW(0x00000000u, 0x00000C00u), UTF8_ROW(0x00000000u, 0x00000000u)};

/* The class of each byte: 0 below 0x80. */
static const unsigned char utf8_class[256] = {
    0,  0,  0, 0, 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0, 0, 0, 0, 0, 0, 0, 0, 0,
    0,  0,  0, 0, 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0, 0, 0, 0, 0, 0, 0, 0, 0,
    0,  0,  0, 0, 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0, 0, 0, 0, 0, 0, 0, 0, 0,
    0,  0,  0, 0, 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0, 0, 0, 0, 0, 0, 0, 0, 0,
    0,  0,  0, 0, 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0, 0, 0, 0, 0, 0, 0, 0, 0,
    0,  0,  0, 0, 0,  0,  0,  0,  1,  1,  1,  1,  1,  1,  1,  1, 1, 1, 1, 1, 1, 1, 1, 1,
    2,  2,  2, 2, 2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2,  2, 3, 3, 3, 3, 3, 3, 3, 3,
    3,  3,  3, 3, 3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3,  3, 3, 3, 3, 3, 3, 3, 3, 3,
    11, 11, 4, 4, 4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4,  4, 4, 4, 4, 4, 4, 4, 4, 4,
    4,  4,  4, 4, 4,  4,  4,  4,  5,  7,  7,  7,  7,  7,  7,  7, 7, 7, 7, 7, 7, 6, 7, 7,
    8,  9,  9, 9, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11};

/* How many of the n bytes at p are whole characters, by blocks: it stops after a block
   that has a wrong one, or before one that is not there in full, or where plain ASCII
   begins again. The bytes past what it answers are for utf8_length to judge. */
static size_t utf8_blocks(const char* p, size_t n) {
    size_t good  = 0u;
    size_t i     = 0u;
    cf_u64 state = UTF8_BETWEEN;

    while ((n - i) >= UTF8_BLOCK) {
        const size_t stop = i + UTF8_BLOCK;

        while (i < stop) {
            const cf_u64 row = utf8_rows[utf8_class[(unsigned char)p[i]]];

            state = row >> (state & 0x3Fu); /* only its low six bits count */
            ++i;
        }
        state &= 0x3Fu;
        if (state == UTF8_BETWEEN) {
            good = i;
            if (((n - i) >= WORD_BYTES) && ((word_load(&p[i]) & WORD_TOP) == 0u)) {
                break;
            }
        } else if (state == 0u) {
            break;
        } else {
            /* the block ends inside a character */
        }
    }
    return good;
}

#ifdef VECTOR_BYTES
#define UTF8_STEP ((size_t)64u)
#define UTF8_BEHIND ((size_t)3u)

/* The top bit of a byte is set where the sixteen at p are wrong, given the three before
   them. A byte continues a character exactly where the one before it is C0 or more, the
   one two before E0 or more, or the one three before F0 or more: less 0x40, 0x60 and
   0x70 each of those has its top bit. After E0 a byte is not below A0 and after ED it
   is, after F0 not below 90 and after F4 it is: turned about where it is below, E0 and
   ED are one question, and so are F0 and F4. C0, C1 and what is above F4 are never
   there: utf8_steps asks for those once for 64. */
CF_INLINE vector utf8_wrong(const char* p, vector v) {
    const vector one   = vector_load(p - 1);
    const vector asked = vector_or(vector_less(one, 0x40u),
                                   vector_or(vector_less(vector_load(p - 2), 0x60u),
                                             vector_less(vector_load(p - 3), 0x70u)));
    const vector three =
        vector_xor(one, vector_and(vector_below(v, 0xA0u), vector_all(0x0Du)));
    const vector four =
        vector_xor(one, vector_and(vector_below(v, 0x90u), vector_all(0x04u)));

    return vector_or(vector_xor(asked, vector_below(v, 0xC0u)),
                     vector_or(vector_is(three, 0xEDu), vector_is(four, 0xF4u)));
}

/* How many of the bytes from `at` to n are whole characters, by 64 bytes and as
   utf8_blocks has it, 0 when the first 64 are wrong. A character begins at `at`, and
   three bytes that were looked at are before it (D-309). */
static size_t utf8_steps(const char* p, size_t at, size_t n) {
    size_t i = at;

#ifdef VECTOR_WIDE
    if (vector_wide()) {
        i = cfi_wide_utf8(p, at, n);
        n = i; /* the blocks are its, and what follows here is for both */
    }
#endif
    while ((n - i) >= UTF8_STEP) {
        const vector a = vector_load(&p[i]);
        const vector b = vector_load(&p[i + 16u]);
        const vector c = vector_load(&p[i + 32u]);
        const vector d = vector_load(&p[i + 48u]);
        const vector x = vector_all(0xC0u);
        const vector most =
            vector_max(vector_max(a, b), vector_max(c, d)); /* the greatest there is */
        const vector least = vector_min(vector_min(vector_xor(a, x), vector_xor(b, x)),
                                        vector_min(vector_xor(c, x), vector_xor(d, x)));
        const vector wrong = vector_or(
            vector_or(utf8_wrong(&p[i], a), utf8_wrong(&p[i + 16u], b)),
            vector_or(utf8_wrong(&p[i + 32u], c), utf8_wrong(&p[i + 48u], d)));

        /* C0 and C1 turned about C0 are 0 and 1. */
        if ((vector_mask(vector_or(wrong, vector_upto(least, 1u))) != 0u) ||
            (vector_mask(vector_upto(most, 0xF4u)) != 0xFFFFu)) {
            break;
        }
        i += UTF8_STEP;
        if (vector_mask(most) == 0u) {
            break; /* plain ASCII again */
        }
    }
    if ((i != at) && ((unsigned char)p[i - 1u] >= 0x80u)) {
        do { /* the last one may be cut: back to where it begins */
            --i;
        } while (((unsigned char)p[i] & 0xC0u) == 0x80u);
    }
    return i - at;
}
#endif

size_t cf_text_utf8_valid(const char* p, size_t n) {
    size_t i = utf8_ascii(p, n);
    size_t k = 1u;

    while ((i < n) && (k != 0u)) {
        size_t blocks;

#ifdef VECTOR_BYTES
        if (i >= UTF8_BEHIND) {
            blocks = utf8_steps(p, i, n);
        } else if ((n - i) >= UTF8_STEP) {
            blocks = utf8_length((const unsigned char*)&p[i], n - i);
        } else {
            blocks = 0u; /* too short for a step */
        }
        if (blocks == 0u) {
            blocks = utf8_blocks(&p[i], n - i);
        }
#else
        blocks = utf8_blocks(&p[i], n - i);
#endif
        i += blocks;
        if (blocks == 0u) {
            k = utf8_length((const unsigned char*)&p[i], n - i);
            i += k;
        }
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
