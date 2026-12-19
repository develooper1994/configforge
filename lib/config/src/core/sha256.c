/*
 * sha256.c - SHA-256 (FIPS 180-4). C89, no allocation.
 *
 * What a fingerprint that decides is made with (D-184): its framed bytes
 * go through cfi_sha256_update. 64-byte blocks, cf_u32
 * arithmetic masked to 32 bits so a wider unsigned type changes nothing.
 */

#include "configforge/cf_keyspace.h"
#include "configforge/cf_port.h"

#include <string.h>

#define SHA_M ((cf_u32)0xFFFFFFFFUL)

/* `x` turned right by `n`, 1 to 31: the low `n` bits are masked before
   they move up, so no bit is shifted out (clang's unsigned-shift-base). */
static cf_u32 sha_rotr(cf_u32 x, unsigned n) {
    cf_u32 low = x & ((((cf_u32)1u) << n) - 1u);

    return ((x >> n) | (low << (32u - n))) & SHA_M;
}

static void sha_block(cf_u32 h[8], const unsigned char* p) {
    static const cf_u32 sha_k[64] = {
        0x428a2f98UL, 0x71374491UL, 0xb5c0fbcfUL, 0xe9b5dba5UL, 0x3956c25bUL,
        0x59f111f1UL, 0x923f82a4UL, 0xab1c5ed5UL, 0xd807aa98UL, 0x12835b01UL,
        0x243185beUL, 0x550c7dc3UL, 0x72be5d74UL, 0x80deb1feUL, 0x9bdc06a7UL,
        0xc19bf174UL, 0xe49b69c1UL, 0xefbe4786UL, 0x0fc19dc6UL, 0x240ca1ccUL,
        0x2de92c6fUL, 0x4a7484aaUL, 0x5cb0a9dcUL, 0x76f988daUL, 0x983e5152UL,
        0xa831c66dUL, 0xb00327c8UL, 0xbf597fc7UL, 0xc6e00bf3UL, 0xd5a79147UL,
        0x06ca6351UL, 0x14292967UL, 0x27b70a85UL, 0x2e1b2138UL, 0x4d2c6dfcUL,
        0x53380d13UL, 0x650a7354UL, 0x766a0abbUL, 0x81c2c92eUL, 0x92722c85UL,
        0xa2bfe8a1UL, 0xa81a664bUL, 0xc24b8b70UL, 0xc76c51a3UL, 0xd192e819UL,
        0xd6990624UL, 0xf40e3585UL, 0x106aa070UL, 0x19a4c116UL, 0x1e376c08UL,
        0x2748774cUL, 0x34b0bcb5UL, 0x391c0cb3UL, 0x4ed8aa4aUL, 0x5b9cca4fUL,
        0x682e6ff3UL, 0x748f82eeUL, 0x78a5636fUL, 0x84c87814UL, 0x8cc70208UL,
        0x90befffaUL, 0xa4506cebUL, 0xbef9a3f7UL, 0xc67178f2UL};
    cf_u32 w[64];
    cf_u32 a;
    cf_u32 b;
    cf_u32 c;
    cf_u32 d;
    cf_u32 e;
    cf_u32 f;
    cf_u32 g;
    cf_u32 hh;
    size_t i;

    for (i = 0u; i < 16u; ++i) {
        w[i] = ((cf_u32)p[4u * i] << 24) | ((cf_u32)p[(4u * i) + 1u] << 16) |
               ((cf_u32)p[(4u * i) + 2u] << 8) | (cf_u32)p[(4u * i) + 3u];
    }
    for (i = 16u; i < 64u; ++i) {
        cf_u32 s0 =
            sha_rotr(w[i - 15u], 7u) ^ sha_rotr(w[i - 15u], 18u) ^ (w[i - 15u] >> 3);
        cf_u32 s1 =
            sha_rotr(w[i - 2u], 17u) ^ sha_rotr(w[i - 2u], 19u) ^ (w[i - 2u] >> 10);
        w[i] = (w[i - 16u] + s0 + w[i - 7u] + s1) & SHA_M;
    }
    a  = h[0];
    b  = h[1];
    c  = h[2];
    d  = h[3];
    e  = h[4];
    f  = h[5];
    g  = h[6];
    hh = h[7];
    for (i = 0u; i < 64u; ++i) {
        cf_u32 s1 = sha_rotr(e, 6u) ^ sha_rotr(e, 11u) ^ sha_rotr(e, 25u);
        cf_u32 ch = (e & f) ^ (~e & g);
        cf_u32 t1 = (hh + s1 + ch + sha_k[i] + w[i]) & SHA_M;
        cf_u32 s0 = sha_rotr(a, 2u) ^ sha_rotr(a, 13u) ^ sha_rotr(a, 22u);
        cf_u32 mj = (a & b) ^ (a & c) ^ (b & c);
        cf_u32 t2 = (s0 + mj) & SHA_M;
        hh        = g;
        g         = f;
        f         = e;
        e         = (d + t1) & SHA_M;
        d         = c;
        c         = b;
        b         = a;
        a         = (t1 + t2) & SHA_M;
    }
    h[0] = (h[0] + a) & SHA_M;
    h[1] = (h[1] + b) & SHA_M;
    h[2] = (h[2] + c) & SHA_M;
    h[3] = (h[3] + d) & SHA_M;
    h[4] = (h[4] + e) & SHA_M;
    h[5] = (h[5] + f) & SHA_M;
    h[6] = (h[6] + g) & SHA_M;
    h[7] = (h[7] + hh) & SHA_M;
}

void cfi_sha256_init(cfi_sha256* s) {
    s->h[0] = 0x6a09e667UL;
    s->h[1] = 0xbb67ae85UL;
    s->h[2] = 0x3c6ef372UL;
    s->h[3] = 0xa54ff53aUL;
    s->h[4] = 0x510e527fUL;
    s->h[5] = 0x9b05688cUL;
    s->h[6] = 0x1f83d9abUL;
    s->h[7] = 0x5be0cd19UL;
    s->len  = 0u;
    s->fill = 0u;
}

void cfi_sha256_update(cfi_sha256* s, const void* data, size_t n) {
    const unsigned char* p = (const unsigned char*)data;

    /* an empty text value has no bytes to point at */
    if (p != NULL) {
        size_t left = n;
        size_t at   = 0u;

        s->len += (cf_u64)n;
        while (left > 0u) {
            size_t room = 64u - s->fill;
            size_t take = (left < room) ? left : room;

            (void)memcpy(&s->buf[s->fill], &p[at], take);
            s->fill += take;
            at += take;
            left -= take;
            if (s->fill == 64u) {
                sha_block(s->h, s->buf);
                s->fill = 0u;
            }
        }
    }
}

void cfi_sha256_final(cfi_sha256* s, unsigned char out[32]) {
    cf_u64        bits = s->len * (cf_u64)8;
    unsigned char pad  = 0x80u;
    unsigned char zero = 0u;
    unsigned char lenb[8];
    size_t        i;

    for (i = 0u; i < 8u; ++i) {
        lenb[i] = (unsigned char)((bits >> (56u - (8u * i))) & 0xFFu);
    }
    cfi_sha256_update(s, &pad, 1u);
    while (s->fill != 56u) {
        cfi_sha256_update(s, &zero, 1u);
    }
    cfi_sha256_update(s, lenb, 8u);
    for (i = 0u; i < 8u; ++i) {
        out[4u * i]        = (unsigned char)((s->h[i] >> 24) & 0xFFu);
        out[(4u * i) + 1u] = (unsigned char)((s->h[i] >> 16) & 0xFFu);
        out[(4u * i) + 2u] = (unsigned char)((s->h[i] >> 8) & 0xFFu);
        out[(4u * i) + 3u] = (unsigned char)(s->h[i] & 0xFFu);
    }
}

void cf_sha256(const void* p, size_t n, unsigned char out[32]) {
    cfi_sha256 s;

    cfi_sha256_init(&s);
    cfi_sha256_update(&s, p, n);
    cfi_sha256_final(&s, out);
}
