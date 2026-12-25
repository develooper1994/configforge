/*
 * plain.c - the run of bytes a quoted string takes as they are, eight at a
 * time: strings are most of a document, and most of a string is this.
 */

#include "configforge/cf_text.h"

#include "configforge/cf_port.h"

#include "word_internal.h"

#include <stddef.h>

/* The top bit of each byte that a string takes as it is, high ones too. */
static cf_u64 plain_bytes(cf_u64 w, cf_u64 quotes) {
    return (((w & WORD_LOW) + WORD_ALL(0x60u)) | w) & word_nonzero(w ^ quotes) &
           word_nonzero(w ^ WORD_ALL(0x5Cu)) & word_nonzero(w ^ WORD_ALL(0x7Fu));
}

size_t cf_text_plain(const char* p, size_t n, char quote) {
    const cf_u64 quotes = WORD_ALL((unsigned char)quote);
    size_t       i      = 0u;

    while ((n - i) >= WORD_BYTES) {
        const cf_u64 stop = ~plain_bytes(word_load(&p[i]), quotes) & WORD_TOP;

        if (stop != (cf_u64)0) {
#if CF_WORD_LITTLE
            return i + word_first(stop);
#else
            break;
#endif
        }
        i += WORD_BYTES;
    }
    while ((i < n) && ((unsigned char)p[i] >= 0x20u) && (p[i] != quote) &&
           (p[i] != '\\') && (p[i] != '\x7F')) {
        ++i;
    }
    return i;
}

size_t cf_text_plain_ascii(const char* p, size_t n, char quote) {
    const cf_u64 quotes = WORD_ALL((unsigned char)quote);
    size_t       i      = 0u;

    while ((n - i) >= WORD_BYTES) {
        const cf_u64 w = word_load(&p[i]);

        const cf_u64 stop = ~(plain_bytes(w, quotes) & ~w) & WORD_TOP;

        if (stop != (cf_u64)0) {
#if CF_WORD_LITTLE
            return i + word_first(stop);
#else
            break;
#endif
        }
        i += WORD_BYTES;
    }
    while ((i < n) && ((unsigned char)p[i] >= 0x20u) && ((unsigned char)p[i] < 0x7Fu) &&
           (p[i] != quote) && (p[i] != '\\')) {
        ++i;
    }
    return i;
}

size_t cfi_text_markup(const char* p, size_t n, char other) {
    const cf_u64 last = WORD_ALL((unsigned char)other);
    size_t       i    = 0u;

    while ((n - i) >= WORD_BYTES) {
        const cf_u64 w = word_load(&p[i]);
        const cf_u64 m = (((w & WORD_LOW) + WORD_ALL(0x60u)) | w) &
                         word_nonzero(w ^ last) & word_nonzero(w ^ WORD_ALL(0x3Cu)) &
                         word_nonzero(w ^ WORD_ALL(0x26u)) &
                         word_nonzero(w ^ WORD_ALL(0xEFu));

        if ((m & WORD_TOP) != WORD_TOP) {
#if CF_WORD_LITTLE
            return i + word_first(~m & WORD_TOP);
#else
            break;
#endif
        }
        i += WORD_BYTES;
    }
    while ((i < n) && ((unsigned char)p[i] >= 0x20u) && (p[i] != '<') &&
           (p[i] != '&') && (p[i] != other) && (p[i] != '\xEF')) {
        ++i;
    }
    return i;
}
