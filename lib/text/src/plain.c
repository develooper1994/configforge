/*
 * plain.c - the run of bytes a quoted string takes as they are, eight at a
 * time: strings are most of a document, and most of a string is this.
 */

#include "configforge/cf_text.h"

#include "configforge/cf_port.h"

#include "vector_internal.h"
#include "word_internal.h"

#include <stddef.h>

/* The top bit of each byte that a string takes as it is, high ones too. */
static cf_u64 plain_bytes(cf_u64 w, cf_u64 quotes) {
    return (((w & WORD_LOW) + WORD_ALL(0x60u)) | w) & word_nonzero(w ^ quotes) &
           word_nonzero(w ^ WORD_ALL(0x5Cu)) & word_nonzero(w ^ WORD_ALL(0x7Fu));
}

#ifdef VECTOR_BYTES
/* All ones in each byte that a string does not take as it is. */
static vector plain_stops(vector v, char quote) {
    return vector_or(vector_or(vector_is(v, (unsigned char)quote), vector_is(v, 0x5Cu)),
                     vector_or(vector_is(v, 0x7Fu), vector_upto(v, 0x1Fu)));
}
#endif

#ifdef VECTOR_BYTES
#define PLAIN_STEP ((size_t)64u)
/* From here on 32 bytes at once are asked for: names of 200 bytes paid for the call. */
#define PLAIN_LONG (VECTOR_BYTES + (3u * PLAIN_STEP))

/* The first of the 32 bytes of a and b that a string does not take, or 32. `turn` makes
   the quote 20 and leaves what is below 20 there, so that one question is for both. */
CF_INLINE size_t plain_first(vector a, vector b, vector turn) {
    const vector   x = vector_or(vector_upto(vector_xor(a, turn), 0x20u),
                                 vector_or(vector_is(a, 0x5Cu), vector_is(a, 0x7Fu)));
    const vector   y = vector_or(vector_upto(vector_xor(b, turn), 0x20u),
                                 vector_or(vector_is(b, 0x5Cu), vector_is(b, 0x7Fu)));
    const unsigned m = vector_mask(x) | (vector_mask(y) << 16);

    return (m != 0u) ? vector_first(m) : (2u * VECTOR_BYTES);
}

/* cf_text_plain of a string whose first sixteen go on as they are, by 64 bytes while
   there are as many: apart, so that a short one, as most names are, pays for nothing of
   it. The place in the 64 that end it is found in what was read of them. */
static CF_NOINLINE size_t plain_long(const char* p, size_t n, char quote) {
    const vector turn = vector_all((unsigned)(unsigned char)quote ^ 0x20u);
    size_t       i    = VECTOR_BYTES;
    size_t       from;
    unsigned     stop;

    while (((n - i) >= PLAIN_STEP) && (((unsigned char)quote & 0xE0u) == 0x20u)) {
        const vector a = vector_load(&p[i]);
        const vector b = vector_load(&p[i + 16u]);
        const vector c = vector_load(&p[i + 32u]);
        const vector d = vector_load(&p[i + 48u]);
        const vector least =
            vector_min(vector_min(vector_xor(a, turn), vector_xor(b, turn)),
                       vector_min(vector_xor(c, turn), vector_xor(d, turn)));
        const vector slash =
            vector_or(vector_or(vector_is(a, 0x5Cu), vector_is(b, 0x5Cu)),
                      vector_or(vector_is(c, 0x5Cu), vector_is(d, 0x5Cu)));
        const vector del =
            vector_or(vector_or(vector_is(a, 0x7Fu), vector_is(b, 0x7Fu)),
                      vector_or(vector_is(c, 0x7Fu), vector_is(d, 0x7Fu)));

        if (vector_mask(vector_or(vector_upto(least, 0x20u), vector_or(slash, del))) !=
            0u) {
            const size_t k = plain_first(a, b, turn);

            return (k < (2u * VECTOR_BYTES)) ? (i + k)
                                             : (i + k + plain_first(c, d, turn));
        }
        i += PLAIN_STEP;
#ifdef VECTOR_WIDE
        if ((i == PLAIN_LONG) && vector_wide()) {
            i += cfi_wide_plain(&p[i], n - i, quote);
        }
#endif
    }
    while ((n - i) >= VECTOR_BYTES) {
        stop = vector_mask(plain_stops(vector_load(&p[i]), quote));
        if (stop != 0u) {
            return i + vector_first(stop);
        }
        i += VECTOR_BYTES;
    }
    from = n - VECTOR_BYTES; /* the last sixteen again, without what was seen */
    stop = vector_mask(plain_stops(vector_load(&p[from]), quote)) >> (i - from);
    return (stop != 0u) ? (i + vector_first(stop)) : n;
}
#endif

size_t cf_text_plain(const char* p, size_t n, char quote) {
    const cf_u64 quotes = WORD_ALL((unsigned char)quote);
    size_t       i      = 0u;

#ifdef VECTOR_BYTES
    if (n >= VECTOR_BYTES) {
        const unsigned stop = vector_mask(plain_stops(vector_load(p), quote));

        return (stop != 0u) ? vector_first(stop) : plain_long(p, n, quote);
    }
#endif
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
#if CF_WORD_LITTLE
    /* A zero is no plain byte, so the first past the end stops it. */
    return i + word_first(~plain_bytes(word_short(&p[i], n - i), quotes) & WORD_TOP);
#else
    while ((i < n) && ((unsigned char)p[i] >= 0x20u) && (p[i] != quote) &&
           (p[i] != '\\') && (p[i] != '\x7F')) {
        ++i;
    }
    return i;
#endif
}

#ifdef VECTOR_BYTES
/* cf_text_plain_ascii of n bytes, sixteen of them or more, whose first i go on as they
   are. `ask`: a long one goes to ascii_long. */
CF_IN_PLACE size_t ascii_from(const char* p, size_t n, char quote, size_t i,
                              cf_bool ask);

#ifdef VECTOR_WIDE
/* Apart, so that a short one pays for nothing of the call. */
static CF_NOINLINE size_t ascii_long(const char* p, size_t n, char quote) {
    const size_t i =
        VECTOR_LONG + cfi_wide_plain_ascii(&p[VECTOR_LONG], n - VECTOR_LONG, quote);

    return ascii_from(p, n, quote, i, CF_FALSE);
}
#endif

CF_IN_PLACE size_t ascii_from(const char* p, size_t n, char quote, size_t i,
                              cf_bool ask) {
    size_t   from;
    vector   v;
    unsigned stop;

    while ((n - i) >= VECTOR_BYTES) {
        v    = vector_load(&p[i]);
        stop = vector_mask(vector_or(plain_stops(v, quote), v));
        if (stop != 0u) {
            return i + vector_first(stop);
        }
        i += VECTOR_BYTES;
#ifdef VECTOR_WIDE
        if (ask && (i == VECTOR_LONG) && vector_wide()) {
            return ascii_long(p, n, quote);
        }
#else
        (void)ask;
#endif
    }
    from = n - VECTOR_BYTES; /* the last sixteen again, without what was seen */
    v    = vector_load(&p[from]);
    stop = vector_mask(vector_or(plain_stops(v, quote), v)) >> (i - from);
    return (stop != 0u) ? (i + vector_first(stop)) : n;
}
#endif

size_t cf_text_plain_ascii(const char* p, size_t n, char quote) {
    const cf_u64 quotes = WORD_ALL((unsigned char)quote);
    size_t       i      = 0u;

#ifdef VECTOR_BYTES
    if (n >= VECTOR_BYTES) {
        return ascii_from(p, n, quote, 0u, CF_TRUE);
    }
#endif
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
#if CF_WORD_LITTLE
    {
        const cf_u64 w = word_short(&p[i], n - i);

        return i + word_first(~(plain_bytes(w, quotes) & ~w) & WORD_TOP);
    }
#else
    while ((i < n) && ((unsigned char)p[i] >= 0x20u) && ((unsigned char)p[i] < 0x7Fu) &&
           (p[i] != quote) && (p[i] != '\\')) {
        ++i;
    }
    return i;
#endif
}

#ifdef VECTOR_BYTES
/* All ones in each byte that XML's text does not take as it is. */
static vector markup_stops(vector v, char other) {
    return vector_or(
        vector_or(vector_or(vector_is(v, (unsigned char)other), vector_is(v, 0x3Cu)),
                  vector_or(vector_is(v, 0x26u), vector_is(v, 0xEFu))),
        vector_upto(v, 0x1Fu));
}
#endif

#ifdef VECTOR_BYTES
/* cfi_text_markup of n bytes, sixteen of them or more, whose first i go on as they
   are. `ask`: a long one goes to markup_long. */
CF_IN_PLACE size_t markup_from(const char* p, size_t n, char other, size_t i,
                               cf_bool ask);

#ifdef VECTOR_WIDE
/* Apart, so that a short one pays for nothing of the call. */
static CF_NOINLINE size_t markup_long(const char* p, size_t n, char other) {
    const size_t i =
        VECTOR_LONG + cfi_wide_markup(&p[VECTOR_LONG], n - VECTOR_LONG, other);

    return markup_from(p, n, other, i, CF_FALSE);
}
#endif

CF_IN_PLACE size_t markup_from(const char* p, size_t n, char other, size_t i,
                               cf_bool ask) {
    size_t   from;
    vector   v;
    unsigned stop;

    while ((n - i) >= VECTOR_BYTES) {
        v    = vector_load(&p[i]);
        stop = vector_mask(markup_stops(v, other));
        if (stop != 0u) {
            return i + vector_first(stop);
        }
        i += VECTOR_BYTES;
#ifdef VECTOR_WIDE
        if (ask && (i == VECTOR_LONG) && vector_wide()) {
            return markup_long(p, n, other);
        }
#else
        (void)ask;
#endif
    }
    from = n - VECTOR_BYTES; /* the last sixteen again, without what was seen */
    v    = vector_load(&p[from]);
    stop = vector_mask(markup_stops(v, other)) >> (i - from);
    return (stop != 0u) ? (i + vector_first(stop)) : n;
}
#endif

/* The top bit of each byte that XML's text takes as it is. */
static cf_u64 markup_bytes(cf_u64 w, cf_u64 last) {
    return (((w & WORD_LOW) + WORD_ALL(0x60u)) | w) & word_nonzero(w ^ last) &
           word_nonzero(w ^ WORD_ALL(0x3Cu)) & word_nonzero(w ^ WORD_ALL(0x26u)) &
           word_nonzero(w ^ WORD_ALL(0xEFu));
}

size_t cfi_text_markup(const char* p, size_t n, char other) {
    const cf_u64 last = WORD_ALL((unsigned char)other);
    size_t       i    = 0u;

#ifdef VECTOR_BYTES
    if (n >= VECTOR_BYTES) {
        return markup_from(p, n, other, 0u, CF_TRUE);
    }
#endif
    while ((n - i) >= WORD_BYTES) {
        const cf_u64 w = word_load(&p[i]);
        const cf_u64 m = markup_bytes(w, last);

        if ((m & WORD_TOP) != WORD_TOP) {
#if CF_WORD_LITTLE
            return i + word_first(~m & WORD_TOP);
#else
            break;
#endif
        }
        i += WORD_BYTES;
    }
#if CF_WORD_LITTLE
    return i + word_first(~markup_bytes(word_short(&p[i], n - i), last) & WORD_TOP);
#else
    while ((i < n) && ((unsigned char)p[i] >= 0x20u) && (p[i] != '<') &&
           (p[i] != '&') && (p[i] != other) && (p[i] != '\xEF')) {
        ++i;
    }
    return i;
#endif
}
