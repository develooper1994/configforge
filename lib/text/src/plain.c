/*
 * plain.c - the run of bytes a quoted string takes as they are, eight at a
 * time: strings are most of a document, and most of a string is this.
 */

#include "configforge/cf_port.h"
#include "configforge/cf_text.h"

#include <string.h>

/* The byte b in each of a word's eight. */
#define PLAIN_WORD 8u
#define PLAIN_ALL(b)                                                                   \
    (((((cf_u64)0x01010101u) << 32) | (cf_u64)0x01010101u) * (cf_u64)(b))
#define PLAIN_LOW PLAIN_ALL(0x7Fu)
#define PLAIN_TOP PLAIN_ALL(0x80u)

/* The top bit of each byte that is not zero. No byte carries into the next,
   so the answer is exact and does not hang on the byte order. */
static cf_u64 plain_nonzero(cf_u64 w) {
    return ((w & PLAIN_LOW) + PLAIN_LOW) | w;
}

static cf_u64 plain_load(const char* p) {
    cf_u64 w;

    (void)memcpy((void*)&w, (const void*)p, sizeof w);
    return w;
}

/* The top bit of each byte that a string takes as it is, high ones too. */
static cf_u64 plain_bytes(cf_u64 w, cf_u64 quotes) {
    return (((w & PLAIN_LOW) + PLAIN_ALL(0x60u)) | w) & plain_nonzero(w ^ quotes) &
           plain_nonzero(w ^ PLAIN_ALL(0x5Cu));
}

size_t cf_text_plain(const char* p, size_t n, char quote) {
    const cf_u64 quotes = PLAIN_ALL((unsigned char)quote);
    size_t       i      = 0u;

    while (((n - i) >= PLAIN_WORD) &&
           ((plain_bytes(plain_load(&p[i]), quotes) & PLAIN_TOP) == PLAIN_TOP)) {
        i += PLAIN_WORD;
    }
    while ((i < n) && ((unsigned char)p[i] >= 0x20u) && (p[i] != quote) &&
           (p[i] != '\\')) {
        ++i;
    }
    return i;
}

size_t cf_text_plain_ascii(const char* p, size_t n, char quote) {
    const cf_u64 quotes = PLAIN_ALL((unsigned char)quote);
    size_t       i      = 0u;

    while ((n - i) >= PLAIN_WORD) {
        const cf_u64 w = plain_load(&p[i]);

        /* DEL and one is past ASCII, as every byte past it is. */
        if ((plain_bytes(w, quotes) & ~(w | ((w & PLAIN_LOW) + PLAIN_ALL(1u))) &
             PLAIN_TOP) != PLAIN_TOP) {
            break;
        }
        i += PLAIN_WORD;
    }
    while ((i < n) && ((unsigned char)p[i] >= 0x20u) && ((unsigned char)p[i] < 0x7Fu) &&
           (p[i] != quote) && (p[i] != '\\')) {
        ++i;
    }
    return i;
}
