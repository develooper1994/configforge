/*
 * test_text_vector.c - the scans by vectors and those by words give the same answer
 * (D-309). The library has the scans of its target; this file compiles their sources
 * once more, without vectors and under other names, and asks both of the same bytes.
 * Each text lies in a block of its own size, so that a sanitizer sees a byte read
 * past its end.
 */

#include "configforge/cf_text.h"

#include "cf_test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef CF_TEST_SIXTEEN /* test_text_vector_sixteen.c */
#define CF_NO_AVX2 1
#elif !defined(CF_NO_SIMD)
#define CF_NO_SIMD 1
#endif
#define cf_text_plain words_plain
#define cf_text_plain_ascii words_plain_ascii
#define cfi_text_markup words_markup
#define cfi_text_marks words_marks
#define cf_text_break words_break
#define cf_text_eol words_eol
#define cf_text_blanks words_blanks
#define cf_text_trim words_trim
#define cf_text_is_ecma_space words_is_ecma_space
#define cf_text_comment words_comment
#define cfi_text_blank_run words_blank_run
#define cf_text_skip words_skip
#define cf_text_utf8_decode words_utf8_decode
#define cf_text_utf8_valid words_utf8_valid
#define cf_text_utf8_encode words_utf8_encode
size_t      cf_text_plain(const char* p, size_t n, char quote);
size_t      cf_text_plain_ascii(const char* p, size_t n, char quote);
size_t      cfi_text_markup(const char* p, size_t n, char other);
size_t      cfi_text_marks(const char* p, size_t n, char sep, cf_u16* at, size_t cap,
                           size_t* seen);
size_t      cf_text_break(unsigned rule, const char* p, const char* end);
const char* cf_text_eol(unsigned rule, const char* p, const char* end);
const char* cf_text_blanks(unsigned set, const char* p, const char* end);
size_t      cf_text_trim(const char* p, size_t n, const char** out);
cf_bool     cf_text_is_ecma_space(cf_u32 cp);
int         cf_text_comment(const cf_text_syntax* sy, const char** pp, const char* end,
                            const char** bad);
const char* cfi_text_blank_run(cf_text_track* t, const char* p, const char* end);
int         cf_text_skip(const cf_text_syntax* sy, cf_text_track* t, const char** pp,
                         const char* end, const char** bad);
size_t      cf_text_utf8_decode(const char* p, const char* end, cf_u32* cp);
size_t      cf_text_utf8_valid(const char* p, size_t n);
size_t      cf_text_utf8_encode(cf_u32 cp, char out[4]);
#include "../src/marks.c"
#include "../src/plain.c"
#include "../src/space.c"
#include "../src/utf8.c"
#undef cf_text_plain
#undef cf_text_plain_ascii
#undef cfi_text_markup
#undef cfi_text_marks
#undef cfi_text_blank_run
#undef cf_text_utf8_valid

#if defined(VECTOR_WIDE) || (defined(VECTOR_BYTES) && !defined(CF_TEST_SIXTEEN))
#error "the scans of this file are to be those by words, or by sixteen bytes"
#endif

#define LONGEST 330u

static unsigned long g_seed = 1ul;

/* Under Valgrind one place in so many of a long text, and one pair of bytes: it looks
   for a read outside a text, which hangs on the length and on where a scan stops, and
   every length is there. Each run without it, the sanitizers' too, has all of them. */
static size_t g_thin = 1u;

static unsigned next(unsigned below) {
    g_seed = ((g_seed * 1103515245ul) + 12345ul) & 0x7FFFFFFFul;
    return (unsigned)(g_seed >> 8) % below;
}

/* Every mark of the n bytes at p, block by block of `cap` places, is where a look at
   each byte finds one; both ways. */
static int marks_agree(const char* p, size_t n, char sep, size_t cap) {
    cf_u16   at[130];
    size_t   from    = 0u;
    size_t   next_at = 0u;
    unsigned way;

    for (way = 0u; way < 2u; ++way) {
        from    = 0u;
        next_at = 0u;
        while (from < n) {
            size_t       seen = 0u;
            const size_t got =
                (way == 0u) ? cfi_text_marks(p + from, n - from, sep, at, cap, &seen)
                            : words_marks(p + from, n - from, sep, at, cap, &seen);
            size_t i;

            if ((seen == 0u) || (seen > (n - from)) || (got > cap)) {
                return 0;
            }
            for (i = 0u; i <= got; ++i) {
                const size_t to = (i < got) ? (from + at[i]) : (from + seen);

                while ((next_at < to) && (p[next_at] != sep) && (p[next_at] != '"') &&
                       ((unsigned char)p[next_at] > 0x0Du)) {
                    ++next_at;
                }
                if (next_at != to) {
                    return 0;
                }
                next_at += (i < got) ? 1u : 0u;
            }
            from += seen;
        }
    }
    return 1;
}

/* Whether the two ways agree on the n bytes at p. */
static int agree(const char* p, size_t n) {
    static const char quotes[] = {'"', '\'', ']', '`'};
    cf_text_track     a;
    cf_text_track     b;
    size_t            i;

    for (i = 0; i < sizeof quotes; ++i) {
        if ((cf_text_plain(p, n, quotes[i]) != words_plain(p, n, quotes[i])) ||
            (cf_text_plain_ascii(p, n, quotes[i]) !=
             words_plain_ascii(p, n, quotes[i])) ||
            (cfi_text_markup(p, n, quotes[i]) != words_markup(p, n, quotes[i]))) {
            return 0;
        }
    }
    if (!marks_agree(p, n, ',', 64u) || !marks_agree(p, n, '\t', 130u)) {
        return 0;
    }
    if (cf_text_utf8_valid(p, n) != words_utf8_valid(p, n)) {
        return 0;
    }
    cf_text_track_init(&a, p);
    cf_text_track_init(&b, p);
    return (cfi_text_blank_run(&a, p, p + n) == words_blank_run(&b, p, p + n)) &&
           (a.line == b.line) && (a.line_start == b.line_start);
}

/* The bytes on both sides of what a scan's rules ask for. */
static const unsigned char g_edges[] = {
    0x00, 0x08, 0x09, 0x0A, 0x0B, 0x0D, 0x1F, 0x20, 0x21, 0x22, 0x26, 0x27,
    0x3C, 0x5C, 0x5D, 0x60, 0x7E, 0x7F, 0x80, 0x8F, 0x90, 0x9F, 0xA0, 0xBF,
    0xC0, 0xC1, 0xC2, 0xDF, 0xE0, 0xED, 0xEF, 0xF0, 0xF4, 0xF5, 0xFF};

/* Texts of every length made of a run that goes on, with another byte at each place in
   turn: each edge in the short ones, some of them in the long, and all 256 bytes where
   the length is one more than a vector or two. */
static void each_byte(const char* run, size_t k, const char* what) {
    int    bad = 0;
    size_t n;
    size_t at;

    for (n = 1; n <= LONGEST; n += (n < 70u) ? 1u : 7u) {
        const unsigned all =
            ((n == 17u) || (n == 33u)) ? 256u : (unsigned)sizeof g_edges;
        const unsigned step = (n < 40u) ? 1u : 9u;
        char* const    t    = (char*)malloc(n);

        if (t == NULL) {
            check(0, "memory");
            return;
        }
        for (at = 0; at < n; ++at) {
            t[at] = run[at % k];
        }
        bad += !agree(t, n);
        at = (n < 40u) ? 0u : next((unsigned)g_thin);
        for (; at < n; at += (n < 40u) ? 1u : g_thin) {
            const char was = t[at];
            unsigned   b;

            for (b = next(step); b < all; b += step) {
                t[at] = (char)((all == 256u) ? (unsigned char)b : g_edges[b]);
                bad += !agree(t, n);
            }
            t[at] = was;
        }
        free(t);
    }
    check(bad == 0, what);
}

/* A long run with one byte in it that may be an edge, at places that step over those of
   a register of 64 bytes and are anywhere within one (wide.c). */
static void far(const char* run, size_t k, const char* what) {
    const size_t n   = 3001u;
    char* const  t   = (char*)malloc(n);
    int          bad = 0;
    size_t       at;

    if (t == NULL) {
        check(0, "memory");
        return;
    }
    for (at = 0; at < n; ++at) {
        t[at] = run[at % k];
    }
    bad += !agree(t, n);
    for (at = 900u; at < n; at += (1u + next(5u)) * g_thin) {
        const char was = t[at];

        t[at] = (char)g_edges[next((unsigned)sizeof g_edges)];
        bad += !agree(t, n);
        bad += !agree(&t[next(64u)], n - 64u);
        t[at] = was;
    }
    free(t);
    check(bad == 0, what);
}

/* Texts made of pieces that a scan has a rule for, one behind the other. */
static void pieces(void) {
    static const char* const all[] = {"a",
                                      "plain text",
                                      "\"",
                                      "\\",
                                      "\n",
                                      "\r\n",
                                      "\t",
                                      " ",
                                      "        ",
                                      "\x7F",
                                      "\x1F",
                                      "<",
                                      "&",
                                      "]",
                                      "\xC3\xA9",
                                      "\xC2",
                                      "\xE2\x82\xAC",
                                      "\xE0\x9F\x80",
                                      "\xED\xA0",
                                      "\xEF\xBF",
                                      "\x80",
                                      "\xF0\x9F",
                                      "\xF0\x9F\x98\x80",
                                      "\xF4\x90\x80\x80",
                                      "\xC0\x80",
                                      "\xFF",
                                      "0123456789abcdef"};
    int                      bad   = 0;
    unsigned                 round;

    for (round = 0; round < 6000u; ++round) {
        const size_t   want = 1u + next(LONGEST);
        const unsigned few  = 1u + next((unsigned)(sizeof all / sizeof all[0]));
        const unsigned from = next((unsigned)(sizeof all / sizeof all[0]));
        char* const    t    = (char*)malloc(want);
        size_t         n    = 0;

        if (t == NULL) {
            check(0, "memory");
            return;
        }
        while (n < want) {
            const char* const piece =
                all[(from + next(few)) % (sizeof all / sizeof all[0])];
            size_t k = strlen(piece);

            k = (k < (want - n)) ? k : (want - n);
            (void)memcpy(&t[n], piece, k);
            n += k;
        }
        bad += !agree(t, n);
        free(t);
    }
    check(bad == 0, "random pieces read the same by vectors and by words");
}

/* A character's first two bytes, every pair of them from 80 on, with none to two
   continuations behind, in a long text that has nothing else wrong: at places on both
   sides of where a vector ends. What a second byte may be is the rule that one byte
   changed in a good text does not reach: ED A0, F4 90. */
static void each_pair(void) {
    static const size_t places[] = {70u, 95u, 126u, 127u, 159u};
    char                t[256];
    int                 bad = 0;
    size_t              at;
    unsigned            pair;
    unsigned            more;

    for (at = 0; at < (sizeof places / sizeof places[0]); ++at) {
        for (pair = 0x8000u; pair <= 0xFFFFu; pair += (unsigned)g_thin) {
            for (more = 0; more < 3u; ++more) {
                size_t end = places[at];

                (void)memset(t, 'a', sizeof t);
                t[3]     = '\xC3'; /* not all ASCII before it */
                t[4]     = '\xA9';
                t[end++] = (char)(pair >> 8);
                t[end++] = (char)(pair & 0xFFu);
                (void)memset(&t[end], 0x80, more);
                t[200] = '\xC3'; /* nor behind it */
                t[201] = '\xA9';
                bad +=
                    (cf_text_utf8_valid(t, sizeof t) != words_utf8_valid(t, sizeof t));
            }
        }
    }
    check(bad == 0, "each two bytes that a character begins with, in a long text");
}

int main(void) {
    if (getenv("CF_UNDER_VALGRIND") != NULL) {
        g_thin = 7u;
    }
    each_byte("a", 1u, "a run of letters, each byte at each place");
    each_byte(" ", 1u, "a run of blanks, each byte at each place");
    each_byte("\n  ", 3u, "lines of blanks, each byte at each place");
    each_byte("\xC3\xA9", 2u, "characters of two bytes, each byte at each place");
    each_byte("\xE2\x82\xAC", 3u, "characters of three, each byte at each place");
    each_byte("\xF0\x9F\x98\x80", 4u, "characters of four, each byte at each place");
    far("a", 1u, "a long run of letters");
    far("\xC3\xA9", 2u, "a long run of characters of two bytes");
    far("\xE2\x82\xAC", 3u, "a long run of characters of three");
    far("\xF0\x9F\x98\x80", 4u, "a long run of characters of four");
    far("\xC5\x9F"
        "a\xE2\x82\xAC b\xF0\x9F\x98\x80",
        12u, "a long run of all of them");
    each_pair();
    pieces();
    return cf_test_done();
}
