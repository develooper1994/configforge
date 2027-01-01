/*
 * sink_internal.h - what every writer writes with: cf_sink_write and cf_sink_putc
 * without the call, which cost more than the few bytes most of their calls bring.
 */
#ifndef CF_SINK_INTERNAL_H
#define CF_SINK_INTERNAL_H

#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

#include <string.h>

/* Most of what a writer writes is a mark, a name or a number: up to sixteen bytes are
   two halves that may overlap, without a call. All is read before any is written, for a
   caller's bytes may lie in the sink's own buffer. `p` has `n` bytes, which an analyzer
   does not hold against the branch it takes. */
#if defined(CF_ANALYZER_BOUNDS)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wanalyzer-out-of-bounds"
#endif
CF_INLINE void cfi_sink_copy(char* to, const char* p, size_t n) {
    if (n > 16u) {
        (void)memmove(to, p, n);
    } else if (n >= 8u) {
        char first[8];
        char last[8];

        (void)memcpy(first, p, 8u);
        (void)memcpy(last, &p[n - 8u], 8u);
        (void)memcpy(to, first, 8u);
        (void)memcpy(&to[n - 8u], last, 8u);
    } else if (n >= 4u) {
        char first[4];
        char last[4];

        (void)memcpy(first, p, 4u);
        (void)memcpy(last, &p[n - 4u], 4u);
        (void)memcpy(to, first, 4u);
        (void)memcpy(&to[n - 4u], last, 4u);
    } else if (n != 0u) {
        const char first  = p[0];
        const char middle = p[n >> 1];
        const char last   = p[n - 1u];

        to[0]      = first;
        to[n >> 1] = middle;
        to[n - 1u] = last;
    } else {
        /* nothing */
    }
}
#if defined(CF_ANALYZER_BOUNDS)
#pragma GCC diagnostic pop
#endif

/* As cf_sink_write. */
CF_INLINE void cfi_sink_put(cf_sink* s, const char* p, size_t n) {
    if ((s->buf != NULL) && ((s->len + 1u) < s->cap)) {
        const size_t room = s->cap - s->len - 1u;

        cfi_sink_copy(&s->buf[s->len], p, (n < room) ? n : room);
    }
    s->len += n;
}

/* As cf_sink_puts, for a text the compiler sees the length of. */
CF_INLINE void cfi_sink_puts(cf_sink* s, const char* z) {
    cfi_sink_put(s, z, strlen(z));
}

/* As cf_sink_putc. */
CF_INLINE void cfi_sink_putc(cf_sink* s, char c) {
    if ((s->buf != NULL) && ((s->len + 1u) < s->cap)) {
        s->buf[s->len] = c;
    }
    s->len += 1u;
}

/* The low n bytes of v, which are eight at most, the lowest first. With room for all
   eight they go as one word, what is past the n being room that is written later. */
CF_INLINE void cfi_sink_low(cf_sink* s, cf_u64 v, size_t n) {
    cf_u64 left = v;
    char   b[8];
    size_t i;

#if CF_WORD_LITTLE
    if ((s->buf != NULL) && (s->len < s->cap) && ((s->cap - s->len) > 8u)) {
        (void)memcpy(&s->buf[s->len], &v, 8u);
        s->len += n;
        return;
    }
#endif
    b[0] = '\0'; /* what no byte at all is written from */
    for (i = 0; i < n; ++i) {
        b[i] = (char)(unsigned char)(left & 0xFFu);
        left = left >> 8;
    }
    cf_sink_write(s, b, n);
}

/* What a value of a binary format begins with: the byte `first`, and the low n bytes of
   `arg`, which are eight at most, the highest first. */
CF_INLINE void cfi_sink_head(cf_sink* s, unsigned first, cf_u64 arg, size_t n) {
    cf_u64 left = arg;
    char   b[9];
    size_t i;

#if CF_WORD_LITTLE
    /* All eight whatever n is, for that is what a processor cannot foresee; none of
       them counts for an n of 0. */
    if ((s->buf != NULL) && (s->len < s->cap) && ((s->cap - s->len) > 9u)) {
        const cf_u64 w  = CF_WORD_SWAP(arg << (8u * ((8u - (unsigned)n) & 7u)));
        char* const  to = &s->buf[s->len];

        to[0] = (char)(unsigned char)first;
        (void)memcpy(&to[1], &w, 8u);
        s->len += n + 1u;
        return;
    }
#endif
    b[0] = (char)(unsigned char)first;
    for (i = 0; i < n; ++i) {
        b[n - i] = (char)(unsigned char)(left & 0xFFu);
        left     = left >> 8;
    }
    cf_sink_write(s, b, n + 1u);
}

/* The bits of the single that holds the finite real of `bits` exactly, if there is one.
   Told by the bits alone: most reals have some in the low 29, which no single has. */
CF_INLINE cf_bool cfi_real_single(cf_u64 bits, cf_u32* single) {
    const cf_u32  sign  = (cf_u32)((bits >> 63) << 31);
    const cf_u64  below = bits & (((cf_u64)1 << 52) - 1u);
    const cf_u32  e     = (cf_u32)((bits >> 52) & 0x7FFu);
    const cf_bool fine  = ((bits & 0x1FFFFFFFu) != 0u) ? CF_TRUE : CF_FALSE;
    cf_bool       held  = CF_FALSE;

    if (fine != CF_FALSE) {
        /* more digits than a single has */
    } else if ((e >= 897u) && (e <= 1150u)) {
        *single = sign | ((e - 896u) << 23) | (cf_u32)(below >> 29);
        held    = CF_TRUE;
    } else if ((e == 0u) && (below == 0u)) {
        *single = sign;
        held    = CF_TRUE;
    } else if ((e >= 874u) && (e <= 896u)) {
        /* A subnormal single: its bits are counted in 2^-149. */
        const cf_u64   full = ((cf_u64)1 << 52) | below;
        const unsigned down = 29u + (897u - (unsigned)e);

        if ((full & (((cf_u64)1 << down) - 1u)) == 0u) {
            *single = sign | (cf_u32)(full >> down);
            held    = CF_TRUE;
        }
    } else {
        /* past what a single reaches */
    }
    return held;
}

/* The byte b in each of eight, and the top bit of each byte of w, all below 0x80, that
   is 0x80 less `below` or more. */
#define NAME_ALL(b)                                                                    \
    (((((cf_u64)0x01010101u) << 32) | (cf_u64)0x01010101u) * (cf_u64)(b))
#define NAME_FROM(w, below) ((w) + NAME_ALL(below))

/* Whether a name is letters, digits, underscores and hyphens of ASCII alone, as TOML
   and YAML write one without quotes; one of no byte is. All of the last seven are
   looked at, for where a short name ends is what a processor cannot foresee. */
CF_INLINE cf_bool cfi_name_bare(const char* p, size_t n) {
    static const cf_u32 bare[8] = {0u, 0x03FF2000u, 0x87FFFFFEu, 0x07FFFFFEu,
                                   0u, 0u,          0u,          0u};
    cf_u32              all     = 1u;
    size_t              i       = 0u;

    while ((n - i) >= 8u) {
        cf_u64 w;
        cf_u64 low; /* the letters as small ones */
        cf_u64 good;

        (void)memcpy(&w, &p[i], sizeof w);
        low  = w | NAME_ALL(0x20u);
        good = (NAME_FROM(low, 0x1Fu) & ~NAME_FROM(low, 0x05u)) |
               (NAME_FROM(w, 0x50u) & ~NAME_FROM(w, 0x46u)) |
               (NAME_FROM(w, 0x21u) & ~NAME_FROM(w, 0x20u)) |
               (NAME_FROM(w, 0x53u) & ~NAME_FROM(w, 0x52u));
        if ((good & ~w & NAME_ALL(0x80u)) != NAME_ALL(0x80u)) {
            all = 0u;
            i   = n;
        } else {
            i += 8u;
        }
    }
    for (; i < n; ++i) {
        const unsigned char c = (unsigned char)p[i];

        all &= bare[c >> 5] >> (c & 31u);
    }
    return (all != 0u) ? CF_TRUE : CF_FALSE;
}

/* cf_sink_json_string's text at `to`, where six bytes for each of the n and the two
   quotes have room; how long it is. */
size_t cfi_json_string_at(char* to, const char* p, size_t n);

#endif
