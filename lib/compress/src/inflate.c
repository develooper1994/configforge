/*
 * inflate.c - deflate (RFC 1951) decoded with no dependency (Y-21-m, D-202).
 *
 * Read only, one call, the whole output kept: it is the window, so there is no
 * other. A code of up to 9 bits is one table look-up and a longer one is
 * counted down (canonical codes, RFC 1951 3.2.2). What zlib refuses is refused
 * here: a set of lengths that is too full, or not full and more than one code
 * of one bit; a block with no end; a distance before the start of the stream.
 * tests/fuzz/inflate_diff.c holds the two to each other.
 */

#include "inflate.h"

#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_COMPRESS && CF_WITH_INFLATE

#define IF_FAST_BITS 9u
#define IF_FAST_SIZE (1u << IF_FAST_BITS)
#define IF_BITS_MAX 15u
#define IF_LITLEN 288u
#define IF_DIST 32u
#define IF_END 256u

/* One set of codes. */
typedef struct if_code {
    cf_u16 fast[IF_FAST_SIZE]; /* symbol * 16 + length; 0: longer, or none */
    cf_u16 count[IF_BITS_MAX + 1u];
    cf_u16 most; /* the longest code's bits, 1 when there is none */
    cf_u16 symbol[IF_LITLEN];
} if_code;

typedef struct if_work {
    if_code       litlen;
    if_code       dist;
    unsigned char lengths[IF_LITLEN + IF_DIST];
} if_work;

typedef struct if_run {
    cfi_inflate_io* io;
    cf_u32          hold; /* the next bits, the first of them lowest */
    unsigned        bits; /* how many */
} if_run;

size_t cfi_inflate_work(void) {
    return sizeof(if_work);
}

/* As many whole bytes as fit, so that 25 bits are there unless the input ends. */
static void if_fill(if_run* r) {
    cfi_inflate_io* io = r->io;

    while (r->bits <= 24u && io->at < io->n) {
        r->hold |= (cf_u32)io->in[io->at] << r->bits;
        r->bits += 8u;
        ++io->at;
    }
}

static void if_drop(if_run* r, unsigned n) {
    r->hold >>= n;
    r->bits -= n;
}

/* `n` bits, 16 at most, as a number: false when the input has fewer. */
static cf_bool if_take(if_run* r, unsigned n, unsigned* v) {
    if (r->bits < n) {
        if_fill(r);
        if (r->bits < n) {
            return CF_FALSE;
        }
    }
    *v = (unsigned)(r->hold & (((cf_u32)1 << n) - 1u));
    if_drop(r, n);
    return CF_TRUE;
}

/* Every fast entry whose low `len` bits are `code`, first bit lowest. */
static void if_enter(if_code* c, unsigned code, unsigned len, size_t symbol) {
    unsigned at = 0;
    unsigned i;

    for (i = 0; i < len; ++i) {
        at |= ((code >> i) & 1u) << (len - 1u - i);
    }
    for (; at < IF_FAST_SIZE; at += 1u << len) {
        c->fast[at] = (cf_u16)(symbol * 16u + len);
    }
}

/* The codes of `n` lengths. `whole`: a set that is not full is refused even
   when it is one code of one bit. */
static cf_bool if_build(if_code* c, const unsigned char* lengths, size_t n,
                        cf_bool whole) {
    cf_u16   offs[IF_BITS_MAX + 1u];
    cf_u16   next[IF_BITS_MAX + 1u];
    long     left = 1;
    unsigned code = 0;
    unsigned most = 1;
    unsigned len;
    size_t   i;

    memset(c, 0, sizeof *c);
    for (i = 0; i < n; ++i) {
        ++c->count[lengths[i]];
    }
    c->count[0] = 0;
    offs[0]     = 0;
    next[0]     = 0;
    for (len = 1; len <= IF_BITS_MAX; ++len) {
        left = left * 2 - (long)c->count[len];
        if (left < 0) {
            return CF_FALSE;
        }
        most      = (c->count[len] != 0) ? len : most;
        code      = (code + c->count[len - 1u]) << 1;
        next[len] = (cf_u16)code;
        offs[len] = (cf_u16)(offs[len - 1u] + c->count[len - 1u]);
    }
    c->most = (cf_u16)most;
    if (left > 0 && (whole || most > 1u)) {
        return CF_FALSE;
    }
    for (i = 0; i < n; ++i) {
        len = lengths[i];
        if (len != 0) {
            c->symbol[offs[len]++] = (cf_u16)i;
            if (len <= IF_FAST_BITS) {
                if_enter(c, next[len], len, i);
            }
            ++next[len];
        }
    }
    return CF_TRUE;
}

/* A code that the fast table does not hold: longer, none, or cut short. */
static cfi_inflated if_symbol_slow(if_run* r, const if_code* c, unsigned* symbol) {
    unsigned code  = 0;
    unsigned first = 0;
    unsigned index = 0;
    unsigned len;

    for (len = 1; len <= c->most; ++len) {
        const unsigned count = c->count[len];

        if (len > r->bits) {
            return CFI_INFLATE_SHORT;
        }
        code |= (unsigned)(r->hold >> (len - 1u)) & 1u;
        if (code < first + count) {
            *symbol = c->symbol[index + (code - first)];
            if_drop(r, len);
            return CFI_INFLATE_DONE;
        }
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return CFI_INFLATE_BAD;
}

static cfi_inflated if_symbol(if_run* r, const if_code* c, unsigned* symbol) {
    unsigned entry;

    if (r->bits < IF_BITS_MAX) {
        if_fill(r);
    }
    entry = c->fast[r->hold & (IF_FAST_SIZE - 1u)];
    if (entry != 0 && (entry & 15u) <= r->bits) {
        if_drop(r, entry & 15u);
        *symbol = entry >> 4;
        return CFI_INFLATE_DONE;
    }
    return if_symbol_slow(r, c, symbol);
}

/* Room for one byte at least. */
static cf_bool if_room(cfi_inflate_io* io) {
    return (io->used < io->room || io->more(io)) ? CF_TRUE : CF_FALSE;
}

/* `len` bytes from `dist` back, which may be bytes this call makes. */
static cf_bool if_copy(cfi_inflate_io* io, size_t dist, size_t len) {
    while (len != 0) {
        size_t         k;
        unsigned char* to;

        if (!if_room(io)) {
            return CF_FALSE;
        }
        k  = io->room - io->used;
        k  = (k > len) ? len : k;
        to = io->out + io->used;
        if (dist >= k) {
            memcpy(to, to - dist, k);
        } else {
            size_t i;
            for (i = 0; i < k; ++i) {
                to[i] = (to - dist)[i];
            }
        }
        io->used += k;
        len -= k;
    }
    return CF_TRUE;
}

/* A length or a distance: its base and what its extra bits add. */
static cf_bool if_extra(if_run* r, unsigned base, unsigned extra, size_t* v) {
    unsigned more = 0;

    if (extra != 0 && !if_take(r, extra, &more)) {
        return CF_FALSE;
    }
    *v = (size_t)base + more;
    return CF_TRUE;
}

/* The symbols of a block up to its end. `from`: where the stream began. */
static cfi_inflated if_codes(if_run* r, const if_work* w, size_t from) {
    static const cf_u16 len_base[29] = {3,  4,  5,  6,   7,   8,   9,   10,  11, 13,
                                        15, 17, 19, 23,  27,  31,  35,  43,  51, 59,
                                        67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const unsigned char len_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
                                                1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
                                                4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const cf_u16        dist_base[30] = {
        1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
        33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
        1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    cfi_inflate_io* io = r->io;

    for (;;) {
        unsigned     symbol = 0;
        size_t       len, dist;
        cfi_inflated got = if_symbol(r, &w->litlen, &symbol);

        if (got != CFI_INFLATE_DONE) {
            return got;
        }
        if (symbol < IF_END) {
            if (!if_room(io)) {
                return CFI_INFLATE_FULL;
            }
            io->out[io->used++] = (unsigned char)symbol;
            continue;
        }
        if (symbol == IF_END) {
            return CFI_INFLATE_DONE;
        }
        symbol -= IF_END + 1u;
        if (symbol >= 29u) {
            return CFI_INFLATE_BAD;
        }
        if (!if_extra(r, len_base[symbol], len_extra[symbol], &len)) {
            return CFI_INFLATE_SHORT;
        }
        got = if_symbol(r, &w->dist, &symbol);
        if (got != CFI_INFLATE_DONE) {
            return got;
        }
        if (symbol >= 30u) {
            return CFI_INFLATE_BAD;
        }
        if (!if_extra(r, dist_base[symbol], (symbol < 4u) ? 0u : (symbol / 2u - 1u),
                      &dist)) {
            return CFI_INFLATE_SHORT;
        }
        if (dist > io->used - from) {
            return CFI_INFLATE_BAD;
        }
        if (!if_copy(io, dist, len)) {
            return CFI_INFLATE_FULL;
        }
    }
}

/* The fixed codes (RFC 1951 3.2.6). */
static void if_fixed(if_work* w) {
    size_t i;

    for (i = 0; i < IF_LITLEN; ++i) {
        w->lengths[i] = (unsigned char)((i < 144u)   ? 8u
                                        : (i < 256u) ? 9u
                                        : (i < 280u) ? 7u
                                                     : 8u);
    }
    (void)if_build(&w->litlen, w->lengths, IF_LITLEN, CF_TRUE);
    memset(w->lengths, 5, IF_DIST);
    (void)if_build(&w->dist, w->lengths, IF_DIST, CF_TRUE);
}

/* The lengths of both sets, run-length coded with the codes in `litlen`. */
static cfi_inflated if_lengths(if_run* r, if_work* w, size_t total) {
    size_t i = 0;

    while (i < total) {
        unsigned     symbol = 0;
        unsigned     more   = 0;
        size_t       run;
        cfi_inflated got = if_symbol(r, &w->litlen, &symbol);

        if (got != CFI_INFLATE_DONE) {
            return got;
        }
        if (symbol < 16u) {
            w->lengths[i++] = (unsigned char)symbol;
            continue;
        }
        if (symbol == 16u && i == 0) {
            return CFI_INFLATE_BAD;
        }
        if (!if_take(r, (symbol == 16u) ? 2u : (symbol == 17u) ? 3u : 7u, &more)) {
            return CFI_INFLATE_SHORT;
        }
        run = (size_t)more + ((symbol == 18u) ? 11u : 3u);
        if (run > total - i) {
            return CFI_INFLATE_BAD;
        }
        memset(w->lengths + i, (symbol == 16u) ? w->lengths[i - 1u] : 0, run);
        i += run;
    }
    return CFI_INFLATE_DONE;
}

/* The codes a dynamic block brings (RFC 1951 3.2.7). */
static cfi_inflated if_dynamic(if_run* r, if_work* w) {
    static const unsigned char order[19] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                            11, 4,  12, 3, 13, 2, 14, 1, 15};
    unsigned                   nlen = 0, ndist = 0, ncode = 0, i;
    cfi_inflated               got;

    if (!if_take(r, 5, &nlen) || !if_take(r, 5, &ndist) || !if_take(r, 4, &ncode)) {
        return CFI_INFLATE_SHORT;
    }
    nlen += 257u;
    ndist += 1u;
    ncode += 4u;
    if (nlen > 286u || ndist > 30u) {
        return CFI_INFLATE_BAD;
    }
    memset(w->lengths, 0, sizeof order);
    for (i = 0; i < ncode; ++i) {
        unsigned len = 0;
        if (!if_take(r, 3, &len)) {
            return CFI_INFLATE_SHORT;
        }
        w->lengths[order[i]] = (unsigned char)len;
    }
    if (!if_build(&w->litlen, w->lengths, sizeof order, CF_TRUE)) {
        return CFI_INFLATE_BAD;
    }
    got = if_lengths(r, w, (size_t)nlen + ndist);
    if (got != CFI_INFLATE_DONE) {
        return got;
    }
    return (w->lengths[IF_END] != 0 &&
            if_build(&w->litlen, w->lengths, nlen, CF_FALSE) &&
            if_build(&w->dist, w->lengths + nlen, ndist, CF_FALSE))
               ? CFI_INFLATE_DONE
               : CFI_INFLATE_BAD;
}

/* The whole bytes read ahead, given back. */
static void if_align(if_run* r) {
    r->io->at -= r->bits / 8u;
    r->hold = 0;
    r->bits = 0;
}

/* A stored block: its length twice, then its bytes. */
static cfi_inflated if_stored(if_run* r) {
    cfi_inflate_io*      io = r->io;
    const unsigned char* h;
    size_t               len;

    if_align(r);
    if (io->n - io->at < 4u) {
        return CFI_INFLATE_SHORT;
    }
    h   = io->in + io->at;
    len = (size_t)h[0] | ((size_t)h[1] << 8);
    if (len != (((size_t)h[2] | ((size_t)h[3] << 8)) ^ 0xffffu)) {
        return CFI_INFLATE_BAD;
    }
    io->at += 4u;
    while (len != 0) {
        size_t k = io->n - io->at;

        if (k == 0) {
            return CFI_INFLATE_SHORT;
        }
        if (!if_room(io)) {
            return CFI_INFLATE_FULL;
        }
        k = (k > len) ? len : k;
        k = (k > io->room - io->used) ? io->room - io->used : k;
        memcpy(io->out + io->used, io->in + io->at, k);
        io->used += k;
        io->at += k;
        len -= k;
    }
    return CFI_INFLATE_DONE;
}

cfi_inflated cfi_inflate(cfi_inflate_io* io, void* work) {
    if_work*     w    = (if_work*)work;
    const size_t from = io->used;
    cfi_inflated got;
    unsigned     last = 0;
    unsigned     kind = 0;
    if_run       r;

    r.io      = io;
    r.hold    = 0;
    r.bits    = 0;
    io->block = 0;
    do {
        ++io->block;
        if (!if_take(&r, 1, &last) || !if_take(&r, 2, &kind)) {
            return CFI_INFLATE_SHORT;
        }
        if (kind == 0u) {
            got = if_stored(&r);
        } else if (kind == 1u) {
            if_fixed(w);
            got = if_codes(&r, w, from);
        } else if (kind == 2u) {
            got = if_dynamic(&r, w);
            if (got == CFI_INFLATE_DONE) {
                got = if_codes(&r, w, from);
            }
        } else {
            got = CFI_INFLATE_BAD;
        }
    } while (got == CFI_INFLATE_DONE && last == 0u);
    if_align(&r);
    return got;
}

#endif /* CF_WITH_COMPRESS && CF_WITH_INFLATE */
