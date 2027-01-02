/*
 * test_text.c - the shared text helpers on the cases each copy they replace
 * was used for: every overlong, surrogate and cut-off class of UTF-8, the
 * encoder's four lengths, both cases of a hex digit, the table hash.
 */

#include "configforge/cf_encoding.h"
#include "configforge/cf_text.h"

#include <string.h>

#include "cf_test.h"

/* A byte string, decoded whole: its length and code point, or 0. */
static size_t dec(const char* s, size_t n, cf_u32* cp) {
    return cf_text_utf8_decode(s, s + n, cp);
}

static void test_decode_valid(void) {
    cf_u32 cp = 0;

    check(dec("A", 1, &cp) == 1 && cp == 'A', "ASCII");
    check(dec("\x7f", 1, &cp) == 1 && cp == 0x7Fu, "DEL");
    check(dec("\xC2\x80", 2, &cp) == 2 && cp == 0x80u,
          "U+0080, the shortest two bytes");
    check(dec("\xDF\xBF", 2, &cp) == 2 && cp == 0x7FFu, "U+07FF");
    check(dec("\xE0\xA0\x80", 3, &cp) == 3 && cp == 0x800u, "U+0800");
    check(dec("\xED\x9F\xBF", 3, &cp) == 3 && cp == 0xD7FFu,
          "U+D7FF, below the surrogates");
    check(dec("\xEE\x80\x80", 3, &cp) == 3 && cp == 0xE000u, "U+E000, above them");
    check(dec("\xEF\xBF\xBF", 3, &cp) == 3 && cp == 0xFFFFu, "U+FFFF");
    check(dec("\xF0\x90\x80\x80", 4, &cp) == 4 && cp == 0x10000u, "U+10000");
    check(dec("\xF4\x8F\xBF\xBF", 4, &cp) == 4 && cp == 0x10FFFFu, "U+10FFFF");
    /* More bytes than the sequence: its own length, not the span's. */
    check(dec("\xC3\xA9xyz", 5, &cp) == 2 && cp == 0xE9u, "a sequence before text");
}

static void test_decode_refused(void) {
    static const char none[] = "";
    cf_u32            cp     = 12345;

    check(cf_text_utf8_decode(none, none, &cp) == 0, "empty: p == end");
    check(dec("\x80", 1, &cp) == 0, "a lone continuation");
    check(dec("\xBF", 1, &cp) == 0, "the last continuation");
    check(dec("\xC0\x80", 2, &cp) == 0, "C0 is an overlong lead");
    check(dec("\xC1\xBF", 2, &cp) == 0, "C1 is an overlong lead");
    check(dec("\xE0\x80\x80", 3, &cp) == 0, "overlong three bytes");
    check(dec("\xE0\x9F\xBF", 3, &cp) == 0, "overlong three bytes, at its edge");
    check(dec("\xED\xA0\x80", 3, &cp) == 0, "the first surrogate, U+D800");
    check(dec("\xED\xBF\xBF", 3, &cp) == 0, "the last surrogate, U+DFFF");
    check(dec("\xF0\x80\x80\x80", 4, &cp) == 0, "overlong four bytes");
    check(dec("\xF0\x8F\xBF\xBF", 4, &cp) == 0, "overlong four bytes, at its edge");
    check(dec("\xF4\x90\x80\x80", 4, &cp) == 0, "U+110000");
    check(dec("\xF5\x80\x80\x80", 4, &cp) == 0, "F5 leads nothing");
    check(dec("\xFF", 1, &cp) == 0, "FF");
    check(dec("\xC3", 1, &cp) == 0, "two bytes, cut at one");
    check(dec("\xE2\x82", 2, &cp) == 0, "three bytes, cut at two");
    check(dec("\xF0\x9F\x98", 3, &cp) == 0, "four bytes, cut at three");
    check(dec("\xC3\x28", 2, &cp) == 0, "a lead before a non-continuation");
    check(dec("\xE2\x28\xA1", 3, &cp) == 0, "a bad second byte");
    check(dec("\xE2\x82\x28", 3, &cp) == 0, "a bad third byte");
    check(dec("\xF0\x9F\x98\x28", 4, &cp) == 0, "a bad fourth byte");
    check(cp == 12345u, "a refusal leaves the code point alone");
}

static void test_valid(void) {
    check(cf_text_utf8_valid("", 0) == 0, "valid: empty");
    check(cf_text_utf8_valid("abc", 3) == 3, "valid: ASCII");
    check(cf_text_utf8_valid("a\xC3\xA9z", 4) == 4, "valid: mixed");
    check(cf_text_utf8_valid("ab\xC3", 3) == 2,
          "valid: a cut-off sequence is not in the prefix");
    check(cf_text_utf8_valid("ab\xED\xA0\x80zz", 6) == 2,
          "valid: stops before a surrogate");
    check(cf_text_utf8_valid("\xC0\xAF", 2) == 0, "valid: an overlong slash");
    check(cf_text_utf8_valid("\xF4\x8F\xBF\xBF", 4) == 4, "valid: U+10FFFF");
    check(cf_text_utf8_valid("\xF4\x90\x80\x80", 4) == 0, "valid: past U+10FFFF");
}

/* The check reads words and pairs of words, and the decoder a sequence: every
   first two bytes, whole and cut short, wherever they fall among them. */
static void test_valid_places(void) {
    char   b[40];
    size_t at, n, want;
    cf_u32 cp;
    int    lead, next;
    int    bad = 0;

    for (lead = 0x7F; lead <= 0xFF; ++lead) {
        for (next = 0x00; next <= 0xFF; next += (next == 0x3F) ? 0x30 : 1) {
            for (at = 0; at < 20u; ++at) {
                memset(b, 'a', sizeof b);
                b[at]      = (char)lead;
                b[at + 1u] = (char)next;
                b[at + 2u] = (char)((next & 1) ? 0xBF : 0x80);
                b[at + 3u] = (char)((next & 2) ? 0x80 : 'z');
                for (n = at + 1u; n <= at + 20u; n += (n < at + 4u) ? 1u : 8u) {
                    for (want = 0; want < n;) {
                        const size_t k = cf_text_utf8_decode(b + want, b + n, &cp);

                        if (k == 0) {
                            break;
                        }
                        want += k;
                    }
                    bad += (cf_text_utf8_valid(b, n) == want) ? 0 : 1;
                }
            }
        }
    }
    check(bad == 0, "valid: the decoder's answer at every place");
}

/* Every code point, the encoder's bytes read back by the decoder. */
static void test_encode(void) {
    char   b[4];
    cf_u32 cp, v = 0;
    int    bad = 0;

    check(cf_text_utf8_encode(0x41u, b) == 1 && b[0] == 'A', "encode: ASCII");
    check(cf_text_utf8_encode(0u, b) == 1 && b[0] == '\0', "encode: NUL");
    check(cf_text_utf8_encode(0x80u, b) == 2 && (unsigned char)b[0] == 0xC2u &&
              (unsigned char)b[1] == 0x80u,
          "encode: U+0080");
    check(cf_text_utf8_encode(0x7FFu, b) == 2, "encode: U+07FF is two bytes");
    check(cf_text_utf8_encode(0x800u, b) == 3, "encode: U+0800 is three bytes");
    check(cf_text_utf8_encode(0xFFFFu, b) == 3, "encode: U+FFFF is three bytes");
    check(cf_text_utf8_encode(0x10000u, b) == 4, "encode: U+10000 is four bytes");
    check(cf_text_utf8_encode(0x10FFFFu, b) == 4 && (unsigned char)b[0] == 0xF4u &&
              (unsigned char)b[1] == 0x8Fu && (unsigned char)b[2] == 0xBFu &&
              (unsigned char)b[3] == 0xBFu,
          "encode: U+10FFFF");
    for (cp = 0; cp <= 0x10FFFFu; cp += 7) {
        size_t k;
        if (cp >= 0xD800u && cp <= 0xDFFFu) {
            continue;
        }
        k = cf_text_utf8_encode(cp, b);
        if (k == 0 || cf_text_utf8_decode(b, b + k, &v) != k || v != cp ||
            cf_text_utf8_valid(b, k) != k) {
            ++bad;
        }
    }
    check(bad == 0, "encode: every code point reads back as itself");
}

static void test_hex(void) {
    int c;

    for (c = 0; c <= 9; ++c) {
        check(cf_text_hex_value('0' + c) == c, "hex: a decimal digit");
    }
    for (c = 0; c < 6; ++c) {
        check(cf_text_hex_value('a' + c) == 10 + c, "hex: lower case");
        check(cf_text_hex_value('A' + c) == 10 + c, "hex: upper case");
    }
    check(cf_text_hex_value('g') == -1, "hex: g");
    check(cf_text_hex_value('G') == -1, "hex: G");
    check(cf_text_hex_value('/') == -1, "hex: the character before 0");
    check(cf_text_hex_value(':') == -1, "hex: the character after 9");
    check(cf_text_hex_value('@') == -1, "hex: @ is not a digit");
    check(cf_text_hex_value('`') == -1, "hex: a backquote is not a digit");
    check(cf_text_hex_value(' ') == -1, "hex: a space");
    check(cf_text_hex_value(-1) == -1, "hex: end of input");
    check(cf_text_hex_value(0) == -1, "hex: NUL");
    check(cf_text_hex_value(0xFF) == -1, "hex: a high byte");
}

static void test_hash(void) {
    static const char fb[] = "foobar";
    size_t            seed = cf_text_seed("a");
    char              name[24];
    unsigned          worst = 0;
    size_t            n, i;

    check(seed != 0, "seed: never 0");

    check(cf_text_hash(seed, "foobar", 6) == cf_text_hash(seed, fb, 6),
          "hash: the same bytes elsewhere");
    check(cf_text_hash(seed, "foobar", 6) != cf_text_hash(seed ^ 1u, "foobar", 6),
          "hash: another seed");
    check(cf_text_hash(seed, "a", 1) != cf_text_hash(seed, "a\0", 2),
          "hash: a NUL counts");

    /* Whatever the length and wherever two names differ, the 256 names of
       one byte's values spread over 256 buckets: at random the fullest has
       about six. */
    for (n = 1; n <= sizeof name; ++n) {
        for (i = 0; i < n; ++i) {
            unsigned char bucket[256];
            unsigned      full = 0;
            int           c;

            memset(bucket, 0, sizeof bucket);
            memset(name, 'k', sizeof name);
            for (c = 0; c < 256; ++c) {
                size_t at;

                name[i] = (char)c;
                at      = cf_text_hash(seed, name, n) & 255u;
                ++bucket[at];
                full = (bucket[at] > full) ? bucket[at] : full;
            }
            worst = (full > worst) ? full : worst;
        }
    }
    check(worst <= 24u, "hash: one byte's difference reaches the low bits");
}

/* Names of a word whose two halves are one, that differ in two bytes of each: with
   whatever seed, the 1024 of them do not share a bucket. */
static void test_hash_halves(void) {
    static unsigned short bucket[1024];
    const size_t          half = sizeof(size_t) / 2u;
    char                  name[sizeof(size_t)];
    unsigned              worst = 0;
    unsigned              from;
    unsigned              i;

    for (from = 0; from < 4u; ++from) { /* by either end of a half, with two seeds */
        const size_t seed = cf_text_seed(name) + from;
        const size_t at   = ((from & 1u) != 0u) ? 0u : (half - 2u);

        memset(bucket, 0, sizeof bucket);
        memset(name, 'k', sizeof name);
        for (i = 0; i < 1024u; ++i) {
            size_t b;

            name[at] = name[half + at] = (char)(0x40u + (i & 31u));
            name[at + 1u] = name[half + at + 1u] = (char)(0x40u + (i >> 5));
            b = cf_text_hash(seed, name, sizeof name) & 1023u;
            ++bucket[b];
            worst = (bucket[b] > worst) ? bucket[b] : worst;
        }
    }
    check(worst <= 32u, "hash: equal halves do not cancel");
}

static void test_encoding_mark(void) {
    static const struct {
        const char* p;
        size_t      n;
        cf_bool     ok;
        unsigned    enc;
        size_t      skip;
    } cases[] = {{"", 0u, CF_TRUE, CF_ENCODING_UTF8, 0u},
                 {"\xFF", 1u, CF_TRUE, CF_ENCODING_UTF8, 0u},
                 {"\xEF\xBB\xBF", 3u, CF_TRUE, CF_ENCODING_UTF8, 0u},
                 {"\xFF\xFE", 2u, CF_TRUE, CF_ENCODING_UTF16LE, 2u},
                 {"\xFE\xFF", 2u, CF_TRUE, CF_ENCODING_UTF16BE, 2u},
                 {"\xFF\xFE\x00", 3u, CF_TRUE, CF_ENCODING_UTF16LE, 2u},
                 {"\x00\x00\xFE", 3u, CF_TRUE, CF_ENCODING_UTF8, 0u},
                 {"\xFF\xFE\x00\x00", 4u, CF_FALSE, CF_ENCODING_UTF8, 0u},
                 {"\x00\x00\xFE\xFF", 4u, CF_FALSE, CF_ENCODING_UTF8, 0u},
                 {"\xFF\xFE\x00\x01", 4u, CF_TRUE, CF_ENCODING_UTF16LE, 2u},
                 {"\xFE\xFF\x00\x00", 4u, CF_TRUE, CF_ENCODING_UTF16BE, 2u}};
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        unsigned enc  = CF_ENCODING_LAST;
        size_t   skip = (size_t)-1;
        cf_bool  ok   = cf_encoding_mark(cases[i].p, cases[i].n, &enc, &skip);
        check(ok == cases[i].ok && enc == cases[i].enc && skip == cases[i].skip,
              "byte-order prefix decision, encoding and skip");
    }
}

static unsigned g_seed = 7u;

static unsigned random15(void) {
    g_seed = g_seed * 1103515245u + 12345u;
    return (g_seed >> 16) & 0x7FFFu;
}

/* The blocks of the validator against the decoder, a character at a time: whole
   texts, broken ones and cut-off ones, at every offset from a block's edge. */
static void test_valid_blocks(void) {
    static const char* const part[] = {"a",
                                       "\xC2\x80",
                                       "\xDF\xBF",
                                       "\xE0\xA0\x80",
                                       "\xED\x9F\xBF",
                                       "\xEE\x80\x80",
                                       "\xEF\xBF\xBF",
                                       "\xF0\x90\x80\x80",
                                       "\xF4\x8F\xBF\xBF",
                                       "\xE2\x9C\x93",
                                       "\xF1\x80\x80\x80",
                                       "abcdefghijklmnopq",
                                       "\xC3\xA9",
                                       "\xF3\xBF\xBF\xBF"};
    int                      bad    = 0;
    int                      t;

    for (t = 0; t < 60000; ++t) {
        char         text[160];
        const size_t upto = random15() % 120u;
        size_t       n    = 0;
        size_t       i    = 0;
        unsigned     hits = random15() % 3u;

        while (n < upto) {
            const char*  s = part[random15() % (sizeof part / sizeof part[0])];
            const size_t k = strlen(s);
            memcpy(text + n, s, k);
            n += k;
        }
        for (; n != 0u && hits != 0u; --hits) {
            text[random15() % n] = (char)(unsigned char)(random15() & 0xFFu);
        }
        if (n != 0u && (random15() & 3u) == 0u) {
            --n;
        }
        while (i < n) {
            cf_u32       cp;
            const size_t k = cf_text_utf8_decode(text + i, text + n, &cp);
            if (k == 0u) {
                break;
            }
            i += k;
        }
        bad += (cf_text_utf8_valid(text, n) == i) ? 0 : 1;
    }
    check(bad == 0, "valid by blocks is valid by characters");

    /* Every byte after every lead, inside a block. */
    bad = 0;
    for (t = 0; t < 65536; ++t) {
        char   text[40];
        cf_u32 cp;
        size_t i = 5;
        size_t k = 1;

        memset(text, 'x', sizeof text);
        text[4] = '\xC3';
        text[5] = '\xA9';
        text[6] = (char)(unsigned char)((unsigned)t >> 8);
        text[7] = (char)(unsigned char)((unsigned)t & 0xFFu);
        text[8] = '\x80';
        text[9] = '\x80';
        i       = 0;
        while (i < sizeof text && k != 0u) {
            k = cf_text_utf8_decode(text + i, &text[sizeof text], &cp);
            i += k;
        }
        bad += (cf_text_utf8_valid(text, sizeof text) == i) ? 0 : 1;
    }
    check(bad == 0, "every pair of bytes");
}

/* The hardest places of the scans that go by 16 and by 64 bytes (D-309): every pair of
   bytes across the end of a vector and of a step, among characters that keep the scan
   from its way for ASCII. */
static void test_valid_steps(void) {
    static const size_t places[] = {13u, 14u, 15u, 16u, 61u, 62u, 63u, 64u, 125u, 126u};
    int                 bad      = 0;
    size_t              w;
    int                 t;

    for (w = 0; w < sizeof places / sizeof places[0]; ++w) {
        for (t = 0x8000; t < 65536; ++t) {
            char         text[136];
            cf_u32       cp;
            const size_t at = places[w];
            size_t       i  = 0;
            size_t       k  = 1;

            memset(text, 'x', sizeof text);
            text[0]      = '\xC3';
            text[1]      = '\xA9';
            text[at]     = (char)(unsigned char)((unsigned)t >> 8);
            text[at + 1] = (char)(unsigned char)((unsigned)t & 0xFFu);
            text[at + 2] = '\x80';
            text[at + 3] = ((t & 1) != 0) ? '\x80' : 'x';
            while ((i < sizeof text) && (k != 0u)) {
                k = cf_text_utf8_decode(text + i, &text[sizeof text], &cp);
                i += k;
            }
            bad += (cf_text_utf8_valid(text, sizeof text) == i) ? 0 : 1;
        }
    }
    check(bad == 0, "every pair of bytes where a vector or a step ends");
}

/* Every byte at every place of two vectors and a half, for the scans of a string. */
static void test_plain_places(void) {
    static const char quotes[] = {'"', '\''};
    int               bad      = 0;
    size_t            q;
    size_t            at;
    int               b;

    for (q = 0; q < sizeof quotes; ++q) {
        for (at = 0; at < 40u; ++at) {
            for (b = 0; b < 256; ++b) {
                char          text[41];
                const cf_bool stops =
                    (b < 0x20) || (b == 0x7F) || (b == '\\') || (b == (int)quotes[q]);
                const cf_bool high = (b >= 0x80);

                memset(text, 'x', sizeof text);
                text[at] = (char)(unsigned char)b;
                bad += (cf_text_plain(text, sizeof text, quotes[q]) ==
                        (stops ? at : sizeof text))
                           ? 0
                           : 1;
                bad += (cf_text_plain_ascii(text, sizeof text, quotes[q]) ==
                        ((stops || high) ? at : sizeof text))
                           ? 0
                           : 1;
            }
        }
    }
    check(bad == 0, "every byte at every place of a string's run");
}

int main(void) {
    test_valid_steps();
    test_plain_places();
    test_valid_blocks();
    test_decode_valid();
    test_decode_refused();
    test_valid();
    test_valid_places();
    test_encode();
    test_hex();
    test_hash();
    test_hash_halves();
    test_encoding_mark();
    return cf_test_done();
}
