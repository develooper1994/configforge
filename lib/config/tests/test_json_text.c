/*
 * test_json_text.c - the short ways of the JSON reader against what they stand for: an
 * escape in a run of them or alone, a string of every length about the reader's own
 * buffer, each byte as a hexadecimal digit, an integer of every length.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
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

/* A name and a value of 0 to 40 bytes, about the sixteen that the reader looks at
   together, near the end of the text and far from it: as they are, with what stands
   between them, with an escape at each place, and with a byte that is refused there. */
static void case_places_in_short(void) {
    static const char* const between[] = {"\":\"", "\" :\"", "\": \"", "\"\n:\n\""};
    static char              doc[400];
    static char              body[64];
    static char              want[64];
    size_t                   n;
    size_t                   at;
    unsigned                 way;
    int                      bad = 0;

    for (n = 0; n <= 40u; ++n) {
        memset(body, 'v', n);
        body[n] = '\0';
        for (way = 0; way < 8u; ++way) {
            const char* const tail =
                (way < 4u) ? "" : ",\"z\":\"0123456789012345678901234567890\"";

            sprintf(doc, "{\"k%s%s\"%s}", between[way % 4u], body, tail);
            bad += !reads(doc, body, n);
            /* the name longer, and "k" the second member */
            sprintf(doc, "{\"n%s%s\",\"k\":\"%s\"%s}", body, between[way % 4u], body,
                    tail);
            bad += !reads(doc, body, n);
            for (at = 0; at < n; at += (way == 0u) ? 1u : 5u) {
                memcpy(want, body, n + 1u);
                want[at] = '\n';
                sprintf(doc, "{\"k%s%.*s\\n%s\"%s}", between[way % 4u], (int)at, body,
                        &body[at + 1u], tail);
                bad += !reads(doc, want, n);
                /* the same place raw: a line feed is refused in a value and a name */
                sprintf(doc, "{\"k%s%s\"%s}", between[way % 4u], want, tail);
                bad += !reads(doc, NULL, 0u);
                sprintf(doc, "{\"n%s%s1\",\"k\":\"v\"%s}", want, between[way % 4u],
                        tail);
                bad += !reads(doc, NULL, 0u);
            }
        }
    }
    check(bad == 0, "short names and strings, and what stops them at each place");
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
            char      out[4] = {0, 0, 0, 0};
            unsigned  v      = 0x1111u;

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

/* What a sink is told of a document, as text. */
typedef struct told {
    char   text[8192];
    size_t n;
    int    left; /* the values before one is refused */
} told;

static cf_bool told_line(told* s, const char* what, const char* name, size_t n,
                         const cf_loc* at) {
    char line[256];

    (void)sprintf(line, "%s %.*s %u:%u\n", what, (int)n, (name != NULL) ? name : "",
                  (at != NULL) ? at->line : 0u, (at != NULL) ? at->col : 0u);
    if ((s->n + strlen(line)) < sizeof s->text) {
        (void)strcpy(&s->text[s->n], line);
        s->n += strlen(line);
    }
    return CF_TRUE;
}

static cf_bool told_table(void* ctx, const char* name, size_t n) {
    return told_line((told*)ctx, "table", name, n, NULL);
}

static cf_bool told_array(void* ctx, const char* name, size_t n) {
    return told_line((told*)ctx, "array", name, n, NULL);
}

static cf_bool told_end(void* ctx) {
    return told_line((told*)ctx, "end", "", 0u, NULL);
}

static cf_bool told_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                           cf_bool textual, const cf_loc* at) {
    told* const s = (told*)ctx;
    char        what[64];

    (void)sprintf(what, "type %d%s %.0f", (int)v->type, textual ? " textual" : "",
                  (v->type == CF_TYPE_INT) ? (double)v->u.i : 0.0);
    (void)told_line(s, what, name, n, at);
    return (--s->left != 0) ? CF_TRUE : CF_FALSE;
}

static cf_bool told_number(void* ctx, const char* name, size_t n, const cf_value* v,
                           const char* text, size_t len, const cf_loc* at) {
    (void)told_line((told*)ctx, "number", text, len, at);
    return told_scalar(ctx, name, n, v, CF_FALSE, at);
}

static void tell(told* s, const char* text, size_t n, unsigned numbers, int own,
                 int left) {
    cf_blob     blob;
    cf_doc_sink sink;
    cf_error    err = CF_ERROR_INIT;

    s->n       = 0;
    s->text[0] = '\0';
    s->left    = left;
    (void)memset(&sink, 0, sizeof sink);
    sink.size        = sizeof sink;
    sink.begin_table = told_table;
    sink.begin_array = told_array;
    sink.scalar      = told_scalar;
    sink.end         = told_end;
    sink.ctx         = s;
    sink.numbers     = numbers;
    sink.number      = own ? told_number : NULL;
    cf_blob_mem(&blob, text, n, "json");
    if (!cf_codec_decode(cf_codec_by_name("json"), &blob, &sink, &err)) {
        (void)told_line(s, "error", err.message, strlen(err.message), &err.where);
    }
}

#if CF_WITH_REAL
/* About the ends of an i64 and of a u64, where the digits that were read are the number
   still, or have wrapped: the least i64 is an integer, and what is past it the real
   that the C library reads, as all its digits are said. */
static void case_large_integers(void) {
    static const char* const digits[] = {
        "9223372036854775808",  "9223372036854775809",   "9999999999999999999",
        "10000000000000000000", "12345678901234567890",  "18446744073709551615",
        "18446744073709551616", "19999999999999999999",  "28446744073709551616",
        "99999999999999999999", "100000000000000000000", "184467440737095516150"};
    unsigned i;

    for (i = 0; i < (2u * (unsigned)(sizeof digits / sizeof digits[0])); ++i) {
        const int  neg = (int)(i % 2u);
        char       text[64];
        char       doc[96];
        cf_error   err = CF_ERROR_INIT;
        cf_config* c;

        (void)sprintf(text, "%s%s", (neg != 0) ? "-" : "", digits[i / 2u]);
        (void)sprintf(doc, "{\"k\": [%s, 1]}", text);
        c = load(doc, &err);
        check(c != NULL, text);
        if ((i / 2u) == 0u && neg != 0) {
            check(cf_type_of(c, "k.0") == CF_TYPE_INT, "the least i64 is an integer");
            check(cf_get_int(c, "k.0", 0) == CF_I64_MIN, "and that one");
        } else {
            check(cf_type_of(c, "k.0") == CF_TYPE_REAL, "a real past an i64");
            check(cf_get_real(c, "k.0", 0.0) == strtod(text, NULL), text);
        }
        cf_config_free(c);
    }
}
#endif

/* A sink that takes a text where it lies is given whole numbers that follow each other
   in an object by a loop of their own (D-307): what it is told is what any other sink
   is told. */
static void case_number_members(void) {
    static const char* const members[] = {
        "\"a\":1",         "\"b\": -23",  "\"c\":  4",   "\"d\":0",
        "\"e\":-0",        "\"\":5",      "\"f\":1.5",   "\"fifteen bytes..\":6",
        "\"g\":2e3",       "\"h\":2E3",   "\"i\":01",    "\"sixteen bytes...\":7",
        "\"j\":-",         "\"k\":+1",    "\"l\":8x",    "\"m\":9223372036854775807",
        "\"n\" :9",        "\"o\"1",      "\"p\\n\":1",  "\"q\":9223372036854775808",
        "\"r\":true",      "\"s\":\"v\"", "\"t\":[1,2]", "\"u\":-9223372036854775808",
        "\"w\":{\"y\":1}", "\"v\\:1",     "z:1",         ""};
    static const char* const between[] = {",",  ",\n",   ",\n  ", ", ",
                                          " ,", ",\r\n", ",,"};
    const unsigned           count     = (unsigned)(sizeof members / sizeof members[0]);
    const unsigned           gaps      = (unsigned)(sizeof between / sizeof between[0]);
    static told              loop;
    static told              plain;
    unsigned                 i;
    int                      bad = 0;

    for (i = 0; i < (count * count * gaps * 4u); ++i) {
        const char* const one  = members[i % count];
        const char* const two  = members[(i / count) % count];
        const char* const gap  = between[(i / (count * count)) % gaps];
        const unsigned    how  = i / (count * count * gaps);
        const int         left = (int)(i % 9u); /* 0: none is refused */
        char              text[512];
        char*             doc;
        size_t            n;

        (void)sprintf(text, "{\"aa\":1,\"ab\":2%s\"ac\":3%s%s%s%s%s\"ad\":4%s\"ae\":5}",
                      gap, gap, one, gap, two, gap, gap);
        n = strlen(text) - (((how & 2u) != 0u) ? (i % 24u) : 0u);
        /* its own block, so that a read past the end is seen */
        doc = (char*)malloc(n);
        if (doc == NULL) {
            check(0, "memory");
            return;
        }
        (void)memcpy(doc, text, n);
        tell(&loop, doc, n, CF_SINK_TEXT_LENT, (int)(how & 1u), left);
        tell(&plain, doc, n, 0u, (int)(how & 1u), left);
        bad += (strcmp(loop.text, plain.text) != 0) ? 1 : 0;
        free(doc);
    }
    check(bad == 0, "members with numbers are read as one by one");
}

int main(void) {
    case_lengths();
    case_places_in_short();
    case_hex();
    case_pairs();
    case_integers();
    case_places();
#if CF_WITH_REAL
    case_large_integers();
#endif
    case_number_members();
    return cf_test_done();
}

#else

int main(void) {
    return cf_test_done();
}

#endif
