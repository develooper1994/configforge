/*
 * test_json_text.c - the short ways of the JSON reader against what they stand for: an
 * escape in a run of them or alone, a string of every length about the reader's own
 * buffer, each byte as a hexadecimal digit, an integer of every length.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_JSON

/* A configuration from the one document. */
static cf_config* load(const char* text, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    if (!spill("cf_json_text.json", text)) {
        cf_builder_abort(b);
        return NULL;
    }
    cf_builder_file(b, "doc", CF_RANK_USER_FILE, "cf_json_text.json", NULL, 0u);
    return cf_builder_create(b, err);
}

/* The value of "k" in a document, or NULL where it is refused. */
static int reads(const char* doc, const char* want, size_t n) {
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c   = load(doc, &err);
    const char* got = (c != NULL) ? cf_get_text(c, "k", NULL) : NULL;
    const int ok = (want == NULL)
                       ? (c == NULL)
                       : (got != NULL && strlen(got) == n && memcmp(got, want, n) == 0);

    cf_config_free(c);
    return ok;
}

/* A string of escapes that decodes to n bytes, for each n about the 256 of the
   buffer, and with plain text before, between or after them. */
static void case_lengths(void) {
    static const struct {
        const char* in;
        const char* out;
    } unit[]           = {{"\\n", "\n"},
                          {"\\\"", "\""},
                          {"\\\\", "\\"},
                          {"\\/", "/"},
                          {"\\u0041", "A"},
                          {"\\u00e9", "\xC3\xA9"},
                          {"\\u20AC", "\xE2\x82\xAC"},
                          {"\\ud83d\\uDE00", "\xF0\x9F\x98\x80"},
                          {"\\b\\f\\r\\t", "\b\f\r\t"},
                          {"plain", "plain"}};
    const size_t units = sizeof unit / sizeof unit[0];
    static char  doc[4096];
    static char  out[600];
    size_t       first;
    int          bad = 0;

    for (first = 0; first < units; ++first) {
        size_t upto;
        for (upto = 1; upto < 520u; upto += (upto > 240u && upto < 262u) ? 1u : 13u) {
            size_t d = 6u;
            size_t n = 0u;
            size_t u = first;

            strcpy(doc, "{\"k\":\"");
            while (n < upto) {
                strcpy(doc + d, unit[u].in);
                d += strlen(unit[u].in);
                strcpy(out + n, unit[u].out);
                n += strlen(unit[u].out);
                u = (upto % 3u == 0u) ? u : (u + 1u) % units;
            }
            strcpy(doc + d, "\"}");
            bad += reads(doc, out, n) ? 0 : 1;
        }
    }
    check(bad == 0, "escapes in strings of every length");
}

static void case_hex(void) {
    int bad = 0;
    int at;
    int c;

    for (at = 0; at < 4; ++at) {
        for (c = 1; c < 256; ++c) {
            const int digit = (c >= '0' && c <= '9')   ? c - '0'
                              : (c >= 'a' && c <= 'f') ? c - 'a' + 10
                              : (c >= 'A' && c <= 'F') ? c - 'A' + 10
                                                       : -1;
            char      doc[40];
            char      out[4];
            unsigned  v = 0x1111u;

            strcpy(doc, "{\"k\":\"\\u1111 and more\"}");
            doc[8 + at] = (char)(unsigned char)c;
            if (digit >= 0) {
                v &= ~(0xFu << (12 - 4 * at));
                v |= (unsigned)digit << (12 - 4 * at);
            }
            if (digit < 0 || (v >= 0xD800u && v <= 0xDFFFu)) {
                bad += reads(doc, NULL, 0u) ? 0 : 1;
            } else {
                char   want[24];
                size_t n;

                if (v < 0x800u) {
                    out[0] = (char)(unsigned char)(0xC0u | (v >> 6));
                    out[1] = (char)(unsigned char)(0x80u | (v & 0x3Fu));
                    n      = 2u;
                } else {
                    out[0] = (char)(unsigned char)(0xE0u | (v >> 12));
                    out[1] = (char)(unsigned char)(0x80u | ((v >> 6) & 0x3Fu));
                    out[2] = (char)(unsigned char)(0x80u | (v & 0x3Fu));
                    n      = 3u;
                }
                memcpy(want, out, n);
                strcpy(want + n, " and more");
                bad += reads(doc, want, n + 9u) ? 0 : 1;
            }
        }
    }
    check(bad == 0, "every byte in the place of a hexadecimal digit");
}

static void case_pairs(void) {
    static const char* const refused[] = {
        "{\"k\":\"\\ud83d and more\"}",        "{\"k\":\"\\ud83d\\n and more\"}",
        "{\"k\":\"\\ud83d\\u0041 and more\"}", "{\"k\":\"\\ude00 and more here\"}",
        "{\"k\":\"\\ud83d\\ud83d and more\"}", "{\"k\":\"\\x41 and more here\"}",
        "{\"k\":\"\\n\\n\\n\\n\\n\\n\\n\\n",   "{\"k\":\"\\n\\n\\n\\n\\n\\n\\n\\"};
    size_t i;

    for (i = 0; i < sizeof refused / sizeof refused[0]; ++i) {
        check(reads(refused[i], NULL, 0u), refused[i]);
    }
}

static void case_integers(void) {
    char digits[24];
    int  n;
    int  neg;

    for (neg = 0; neg < 2; ++neg) {
        for (n = 1; n <= 19; ++n) {
            cf_error   err = CF_ERROR_INIT;
            cf_config* c;
            cf_i64     want = 0;
            char       doc[48];
            int        i;

            for (i = 0; i < n; ++i) {
                digits[i] = (char)('1' + i % 8);
                want      = want * 10 + (1 + i % 8);
            }
            digits[n] = '\0';
            sprintf(doc, "{\"k\":%s%s}", neg ? "-" : "", digits);
            c = load(doc, &err);
            check(c != NULL && cf_get_int(c, "k", 0) == (neg ? -want : want), doc);
            cf_config_free(c);
        }
    }
}

static void case_places(void) {
    static const char doc[] = "{\n\n   \t\n          \n\n  \"k\" : \n\n\n 1,\n\n    ?}";
    cf_error          err   = CF_ERROR_INIT;
    cf_config*        c     = load(doc, &err);

    check(c == NULL && err.where.line == 11u && err.where.col == 5u,
          "the line and the column after long white space");
    cf_config_free(c);
}

int main(void) {
    case_lengths();
    case_hex();
    case_pairs();
    case_integers();
    case_places();
    return cf_test_done();
}

#else

int main(void) {
    return 0;
}

#endif
