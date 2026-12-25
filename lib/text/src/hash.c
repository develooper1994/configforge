/*
 * hash.c - the seeded hash of a reader's name table, once (D-102). C89.
 */

#include "configforge/cf_text.h"
#include "configforge/cf_port.h"

#include <stddef.h>
#include <string.h>

/* The seed every hash of a name in a decode starts from, so that a
   document's author cannot choose names that all land in one bucket: the
   hash was FNV-1a from its fixed offset basis, which anyone can compute
   against. The library has no clock and no random source, so the seed is
   made of two addresses, the table's and a local's, which differ from run to
   run where the system randomises addresses and which a document cannot
   know. Where it does not (no address randomisation), the seed is the
   same every run: no worse than the unseeded hash was, and no better.
   Nothing observable may depend on it: no table is walked in bucket
   order. The high bits of an address are the random ones and a bucket
   index is the low bits of a hash, so they are folded down first. The
   two addresses are often both on the stack, sharing their random high
   bits, so the second is multiplied before the XOR lest they cancel. */
size_t cf_text_seed(const void* where) {
    char   here;
    size_t x = (size_t)where ^ ((size_t)&here * 2654435761u);

    x ^= x >> 12;
    x ^= x >> 24;
    x *= 16777619u;
    x = (size_t)(cf_u32)(x ^ (x >> 16 >> 16));
    return (x == 0u) ? (size_t)2166136261u : x;
}

/* One step: what is read goes through both halves of the product, so that
   every bit of it reaches the low ones, which are a bucket's number. */
static size_t hash_step(size_t h, size_t word) {
    const unsigned half = ((unsigned)sizeof h) * 4u;
    size_t         x    = h ^ word;

    x = (x ^ (x >> half)) * (size_t)2654435761u;
    return x ^ (x >> half);
}

/* The word at s, in this machine's byte order. */
static size_t hash_word(const char* s) {
    size_t word;

    (void)memcpy((void*)&word, (const void*)s, sizeof word);
    return word;
}

/* Half a word's bytes; the others are zero. */
static size_t hash_half(const char* s) {
    size_t word = 0u;

    (void)memcpy((void*)&word, (const void*)s, (sizeof(word) / 2u));
    return word;
}

/* A word at a time; the last word of a longer name overlaps the one before
   it. A name shorter than a word is read as its two overlapping halves, or by
   its bytes. The upper bits are folded down once more: of the step alone the low
   ones do not have all of theirs, and names that differ there would share a bucket
   whatever the seed is. */
size_t cf_text_hash(size_t seed, const char* s, size_t n) {
    const unsigned down = (unsigned)sizeof(size_t) * 6u;
    size_t         h    = seed ^ n;
    size_t         word;
    size_t         i;

    if (n >= sizeof word) {
        for (i = 0u; (i + sizeof word) < n; i += sizeof word) {
            h = hash_step(h, hash_word(&s[i]));
        }
        word = hash_word(&s[n - sizeof word]);
    } else if (n >= (sizeof(word) / 2u)) {
        h    = hash_step(h, hash_half(s));
        word = hash_half(&s[n - (sizeof(word) / 2u)]);
    } else {
        word = 0u;
        for (i = 0u; i < n; ++i) {
            word = (word << 8) | (size_t)(unsigned char)s[i];
        }
    }
    h = hash_step(h, word);
    return h ^ (h >> down);
}
