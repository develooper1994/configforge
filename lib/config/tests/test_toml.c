/*
 * test_toml.c - the TOML subset (D-23): what it reads, what it refuses,
 * and that what it writes reads back as the same configuration.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_TOML

/* A configuration from one TOML file, with no definitions: TOML is
   typed, so the types come from the file. */
static cf_config* load(const char* text, cf_error* err) {
    cf_builder* b = cf_build(NULL);
    if (!spill("cf_toml.toml", text)) {
        return NULL;
    }
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_toml.toml", NULL, 0);
    return cf_builder_create(b, err);
}

static const char g_doc[] = "# a comment, and blank lines\n"
                            "\n"
                            "title = \"ConfigForge\"\n"
                            "\n"
                            "[server]\n"
                            "host = '0.0.0.0'          # a literal string\n"
                            "port = 8_080\n"
                            "tls = { enabled = true, cert = \"c\\u00e9rt.pem\" }\n"
                            "\n"
                            "[server.limits]\n"
                            "masks = [0x1F, 0o17, 0b101]\n"
                            "ports = [\n"
                            "    80,\n"
                            "    443,  # trailing comma below\n"
                            "]\n"
                            "db.pool.size = 4\n"
                            "\n"
                            "[[upstream]]\n"
                            "host = \"a\"\n"
                            "\n"
                            "[[upstream]]\n"
                            "host = \"b\"\n"
                            "weight = 2\n"
                            "\n"
                            "[upstream.tls]\n"
                            "enabled = false\n";

static void test_reads(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c   = load(g_doc, &err);
    static char ex[4096];

    check(c != NULL, "the subset parses");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(strcmp(cf_get_text(c, "title", ""), "ConfigForge") == 0,
          "a top-level string");
    check(strcmp(cf_get_text(c, "server.host", ""), "0.0.0.0") == 0,
          "a literal string");
    check(cf_get_int(c, "server.port", 0) == 8080, "an integer with an underscore");
    check(cf_get_bool(c, "server.tls.enabled", CF_FALSE), "an inline table's boolean");
    check(strcmp(cf_get_text(c, "server.tls.cert", ""), "c\xc3\xa9rt.pem") == 0,
          "a \\u escape, as UTF-8");
    check(cf_array_count(c, "server.limits.masks") == 3, "an array of three");
    check(cf_get_int(c, "server.limits.masks.0", 0) == 31, "hexadecimal");
    check(cf_get_int(c, "server.limits.masks.1", 0) == 15, "octal");
    check(cf_get_int(c, "server.limits.masks.2", 0) == 5, "binary");
    check(cf_array_count(c, "server.limits.ports") == 2,
          "an array over several lines, with a trailing comma");
    check(cf_get_int(c, "server.limits.db.pool.size", 0) == 4, "a dotted key");
    check(cf_array_count(c, "upstream") == 2, "an array of tables");
    check(strcmp(cf_get_text(c, "upstream.1.host", ""), "b") == 0,
          "whose second element has its own keys");
    check(cf_get_int(c, "upstream.1.weight", 0) == 2, "all of them");
    check(cf_has(c, "upstream.1.tls.enabled") &&
              !cf_get_bool(c, "upstream.1.tls.enabled", 1),
          "and a sub-table nested in the element, as TOML means it");
    check(!cf_has(c, "upstream.0.tls.enabled"), "and not in the element before");

    /* The point of the library: TOML values explain themselves with a
       line and column like any other. */
    cf_explain(c, "server.port", ex, sizeof ex);
    has(ex, "cf_toml.toml:7:", "explain() names the line the value is on");
    cf_config_free(c);
}

#if CF_WITH_REAL
static void test_floats(void) {
    cf_error              err = CF_ERROR_INIT;
    cf_config*            c = load("ratio = 0.75\nbig = 1e3\nsmall = -2.5E-3\n", &err);
    const volatile double small = -0.0025;

    check(c != NULL, "floats parse");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_get_real(c, "ratio", 0.0) == 0.75, "a fraction");
    check(cf_get_real(c, "big", 0.0) == 1000.0, "an exponent");
    check(cf_get_real(c, "small", 0.0) == small, "a negative exponent");
    cf_config_free(c);
}
#else
/* A build without floating point refuses a float by name rather than
   reading it as something else - and still compiles a TOML reader. */
static void test_floats(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load("ratio = 0.75\n", &err);

    check(c == NULL, "a float is refused without CF_WITH_REAL");
    has(err.message, "no floating point", "and the reason is given");
    cf_config_free(c);
}
#endif

/* Each refusal names the construct and what to write instead, with the
   place, so the reader is not left guessing. */
static void refused(const char* text, const char* needle, const char* what) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load(text, &err);
    check(c == NULL, what);
    has(err.message, needle, what);
    has(err.message, "cf_toml.toml:", "and the place");
    cf_config_free(c);
}

#define Z10 "0000000000"
#define Z40 Z10 Z10 Z10 Z10
#define N10 "1234567890"
#define N40 N10 N10 N10 N10

/* A number has any length (D-274): what follows the digits is still looked at. */
static void test_long_numbers(void) {
    refused("x = " N40 N10 "\n", "does not fit in 64 bits", "a long integer");
    refused("x = -" N40 "_0\n", "does not fit in 64 bits",
            "with a sign and a separator");
    refused("x = " N40 "x\n", "malformed number", "a letter after a long integer");
    refused("x = " N40 "_\n", "malformed number", "a separator at its end");
    refused("x = " N40 "__1\n", "malformed number", "two separators in it");
    refused("x = 0" N40 "\n", "leading zero", "a leading zero before it");
    refused("x = " N40 ".", "after the point", "a point at the file's end");
    refused("x = " N40 ".\n", "after the point", "a point with nothing after it");
    refused("x = " N40 "e\n", "no digit in the exponent", "an exponent with none");
    refused("x = " N40 "e+_1\n", "no digit in the exponent", "or a separator first");
#if !CF_WITH_REAL
    refused("x = 1." Z40 "\n", "no floating point support", "a long real");
#endif
}

#if CF_WITH_REAL
static void long_real(const char* text, double want) {
    cf_error    err = CF_ERROR_INIT;
    static char doc[1600];
    cf_config*  c;

    (void)cf_fmt(doc, sizeof doc, "x = %s", text);
    c = load(doc, &err);
    check(c != NULL, text);
    if (c != NULL) {
        check(cf_type_of(c, "x") == CF_TYPE_REAL && cf_get_real(c, "x", 77.0) == want,
              text);
    } else {
        printf("    %s\n", err.message);
    }
    cf_config_free(c);
    cf_error_clear(&err);
}

static void test_long_reals(void) {
    static char many[1500];
    size_t      i;

    long_real("1." Z40 "\n", 1.0);
    long_real("1.0_" Z40 "\n", 1.0);
    long_real("1e" Z40 "\n", 1.0);
    long_real("1e0_" Z40 "2\n", 100.0);
    long_real("1." Z40 "e-5\n", 1e-5);
    long_real("-1." Z40 "e-0_5\n", -1e-5);
    long_real("+1" Z40 ".1\n", 1e40);
    long_real("1_" Z40 ".1\n", 1e40);
    long_real("1" Z40 "e1\n", 1e41);
    long_real("1_" Z40 "E+1", 1e41); /* the file ends with it */
    /* either side of the buffer's end */
    long_real("1.2500000000000000000000000000000000000\n", 1.25);
    long_real("1.25000000000000000000000000000000000000\n", 1.25);
    long_real("1.250000000000000000000000000000000000000\n", 1.25);
    long_real("1.2_5000000000000000000000000000000000000\n", 1.25);
    long_real("1.2_50000000000000000000000000000000000000\n", 1.25);
    /* halfway between two doubles goes to the even one, and past it up */
    long_real("9007199254740993." Z40 "\n", 9007199254740992.0);
    long_real("9007199254740993." Z40 "1\n", 9007199254740994.0);
    long_real("9_007_199_254_740_993." Z40 "\n", 9007199254740992.0);
    long_real("9_007_199_254_740_993." Z40 "1\n", 9007199254740994.0);

    many[0] = '3';
    many[1] = '.';
    for (i = 2; i < 1002u; ++i) {
        many[i] = (char)((i == 2u) ? '5' : '0');
    }
    memcpy(&many[i], "\n", 2u);
    long_real(many, 3.5);
    memcpy(&many[i], "_0\n", 4u);
    long_real(many, 3.5);

    many[0] = '1';
    memset(&many[1], '0', 400u);
    memcpy(&many[401], ".0e-400\n", 9u);
    long_real(many, 1.0);
    {
        static char doc[1600];
        memcpy(&many[401], ".0\n", 4u);
        (void)cf_fmt(doc, sizeof doc, "x = %s", many);
        refused(doc, "out of a real's range", "a real of 400 digits is past its range");
        memcpy(&many[401], ".0_0\n", 6u);
        (void)cf_fmt(doc, sizeof doc, "x = %s", many);
        refused(doc, "out of a real's range", "and with a separator");
    }
}

typedef struct lent {
    cf_bool gives;
    double  real;
    char    room[256];
} lent;

static cf_bool lent_begin(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_TRUE;
}

static cf_bool lent_end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}

static cf_bool lent_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                           cf_bool textual, const cf_loc* at) {
    (void)name;
    (void)n;
    (void)textual;
    (void)at;
    ((lent*)ctx)->real = (v->type == CF_TYPE_REAL) ? v->u.r : -1.0;
    return CF_TRUE;
}

static cf_bool lent_read(const char* text, lent* l, cf_error* err) {
    cf_doc_sink sink;
    cf_blob     in;

    memset(&sink, 0, sizeof sink);
    sink.size        = sizeof sink;
    sink.begin_table = lent_begin;
    sink.begin_array = lent_begin;
    sink.scalar      = lent_scalar;
    sink.end         = lent_end;
    sink.ctx         = l;
    memset(&in, 0, sizeof in);
    in.p    = text;
    in.n    = strlen(text);
    in.name = "lent.toml";
    return cf_codec_decode(cf_codec_by_name("toml"), &in, &sink, err);
}

/* Only a separator in a long real asks a sink for room. */
static void test_long_real_without_storage(void) {
    cf_error err = CF_ERROR_INIT;
    lent     l;

    memset(&l, 0, sizeof l);
    check(lent_read("x = 2.5" Z40 "\n", &l, &err) && l.real == 2.5,
          "a long real needs no storage");
    check(lent_read("x = 2.5_0\n", &l, &err) && l.real == 2.5,
          "nor a short one with '_'");
    check(!lent_read("x = 2.5_" Z40 "\n", &l, &err), "a long one with '_' does");
    check(err.reason == CF_REASON_STORAGE, "and the reason is the storage");
    has(err.message, "needs work storage", "and it is named");
    cf_error_clear(&err);
}
#endif

static void test_radix_width(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load("b = 0b1111111111111111111111111111111111111111\n"
                          "o = 0o777777777777777777777\n"
                          "h = 0x7fff_ffff_ffff_ffff\n",
                          &err);
    char       text[384];
    size_t     n;

    check(c != NULL, "radix literals fitting i64 are not limited by text storage");
    if (c != NULL) {
        check(cf_get_int(c, "b", -1) == (cf_i64)(((cf_u64)1u << 40u) - 1u),
              "forty binary digits keep the exact integer");
        check(cf_get_int(c, "o", -1) == CF_I64_MAX, "maximum signed i64 in octal");
        check(cf_get_int(c, "h", -1) == CF_I64_MAX, "maximum signed i64 in hex");
    }
    cf_config_free(c);
    cf_error_clear(&err);

    memcpy(text, "x = 0b", 6u);
    for (n = 6u; n < 262u; n += 2u) {
        text[n]      = '0';
        text[n + 1u] = '_';
    }
    memset(text + n, '1', 63u);
    n += 63u;
    text[n++] = '\n';
    text[n]   = '\0';
    c         = load(text, &err);
    check(c != NULL && cf_get_int(c, "x", -1) == CF_I64_MAX,
          "256 leading zero bytes with separators do not consume integer width");
    cf_config_free(c);
    cf_error_clear(&err);

    memcpy(text, "x = 0b", 6u);
    memset(text + 6u, '1', 64u);
    text[70] = '\n';
    text[71] = '\0';
    refused(text, "must fit in 63 bits", "binary above signed i64 is rejected");
    text[70] = '1';
    text[71] = '\n';
    text[72] = '\0';
    refused(text, "does not fit in 64 bits", "binary above unsigned i64 is rejected");
    text[71] = 'q';
    text[72] = '\n';
    text[73] = '\0';
    refused(text, "malformed number",
            "malformed suffix takes precedence over overflow");

    /* Nineteen digits, past the short way of reading an integer. */
    c = load("m = -9223372036854775808\nn = 9223372036854775807 \n", &err);
    check(c != NULL && cf_get_int(c, "m", 0) == (-CF_I64_MAX - 1) &&
              cf_get_int(c, "n", 0) == CF_I64_MAX,
          "the two ends of i64 in decimal");
    cf_config_free(c);
    cf_error_clear(&err);
    refused("x = 9844674407370955161\n", "does not fit in 64 bits",
            "nineteen digits above signed i64 are rejected");
}

/* A quoted key past CF_KEY_MAX - 1 bytes is refused as a key, the way a
   bare one is (tomldiff.known, "the key is too long"); it used to carry
   the string scanner's message. Codex's local tomldiff run, #244. */
static void test_quoted_key_too_long(void) {
    char   text[CF_KEY_MAX + 64];
    size_t i, n = 0;

    for (i = 0; i < 2u; ++i) {
        size_t k;

        n         = 0;
        text[n++] = (i == 0u) ? '"' : '\'';
        for (k = 0; k < (size_t)CF_KEY_MAX + 8u; ++k) {
            text[n++] = 'a';
        }
        text[n++] = (i == 0u) ? '"' : '\'';
        memcpy(text + n, " = 1\n", 6);
        refused(text, "the key is too long",
                (i == 0u) ? "a basic quoted key past the key budget"
                          : "a literal quoted key past the key budget");
    }
}

static void test_refuses(void) {
    refused("x = '''", "not closed", "a literal multi-line opening at end of input");
    refused("x = \"\"\"", "not closed", "a basic multi-line opening at end of input");
    refused("x = \"\"\"a\\\n", "not closed", "a continuation at end of input");
    refused("when = 1979-02-29\n", "out of range", "a February 29th of no leap year");
    refused("when = 1979-13-01\n", "out of range", "a thirteenth month");
    refused("when = 07:3\n", "HH:MM or HH:MM:SS", "a time cut short");
    refused("when = 1979-05-27T25:00:00\n", "time is malformed", "a 25th hour");
    refused("when = 1979-05-27T07:32:00+24:00\n", "out of range",
            "an offset of 24 hours");
    refused("\"\"\"k\"\"\" = 1\n", "a key may not be a multi-line string",
            "a multi-line key");
    refused("x = \"\"\"a\"\"\"\"\"\"\n", "more than two quotes", "six quotes to close");
    refused("x = \"\"\"a\\ b\"\"\"\n", "unknown escape",
            "a backslash and space not ending a line");
    refused("x = \"open\n", "not closed", "an unclosed string");
    refused("x = 1 2\n", "end of the line", "trailing text after a value");
    refused("x = \"\\q\"\n", "unknown escape", "an unknown escape");
    /* TOML 1.1, Keys: a bare key is ASCII; tomlc17 reads more (K-4b). */
    refused("caf\xc3\xa9 = 1\n", "bare key holds only ASCII",
            "a bare key with a letter past ASCII");
    refused("a.\xc3\xa9 = 1\n", "bare key holds only ASCII",
            "a dotted key whose part starts past ASCII");
    refused("[[u\xd8\x94p]]\n", "bare key holds only ASCII",
            "a table header with a letter past ASCII (the fuzzer's find)");
    refused("x = 0x\n", "malformed integer", "a prefix with no digits");
    /* The number grammar of TOML 1.0, which toml-test found loose. */
    refused("x = 01\n", "leading zero", "a leading zero");
    refused("x = 1.\n", "after the point", "a point with no digit after it");
    refused("x = 1e\n", "exponent", "an exponent with no digit");
    refused("x = 1__0\n", "malformed", "two underscores");
    refused("x = 1_\n", "malformed", "a trailing underscore");
    refused("x = +0x1\n", "no sign", "a sign on a hexadecimal integer");
    refused("x = 1x\n", "malformed", "a letter after the digits");
    /* A long number is refused for its value or its syntax, not for its length. */
    refused("x = 100000000000000000000000000000000000000000000000\n",
            "does not fit in 64 bits", "a decimal integer of 48 digits");
    refused("x = 0x111111111111111111111111111111111111111111111111\n",
            "does not fit in 64 bits", "hexadecimal integer exceeds the value range");
    refused("x = 1e+\n", "no digit in the exponent", "missing exponent digit");
    refused("x = 1.\n", "no digit after the point", "missing fractional digit");
    /* What TOML 1.0 says a document is made of. */
    refused("x = 1 # a\x01"
            "b\n",
            "control character", "a control in a comment");
    refused("x = 1 # \x7f\n", "control character", "DEL in a comment");
    refused("x = \"a\x7f\"\n", "control character", "DEL in a string");
    refused("x = 1 # \xc3\n", "not valid UTF-8", "a cut sequence in a comment");
    refused("x = \"\xed\xa0\x80\"\n", "not valid UTF-8", "a surrogate in a string");
    refused("x = \"\xc0\xaf\"\n", "not valid UTF-8", "an overlong form");
    refused("x = 1\ry = 2\n", "end of the line", "a carriage return alone");
}

/* TOML's values that have no type of their own here: dates and times,
   and inf and nan, are their text, for a definition to type; multi-line
   strings are strings, and the lines after them keep their numbers. */
static void test_values(void) {
    cf_error    err = CF_ERROR_INIT;
    static char ex[1024];
    cf_config*  c = load("odt = 1979-05-27T07:32:00.999-07:00\n"
                         "ldt = 1979-05-27 07:32:00\n"
                         "ld = 2000-02-29\n"
                         "lt = 00:32:00.5\n"
                         "big = -inf\n"
                         "odd = nan\n"
                         "poem = \"\"\"\nRoses\r\nare \"red\"\"\"\"\n"
                         "trim = \"\"\"a \\\n     b\"\"\"\n"
                         "raw = '''\nC:\\x\\'''\n"
                         "after = 1\n",
                         &err);

    check(c != NULL, "dates, times, inf, nan and multi-line strings read");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(strcmp(cf_get_text(c, "odt", ""), "1979-05-27T07:32:00.999-07:00") == 0,
          "an offset date-time, as written");
    check(strcmp(cf_get_text(c, "ldt", ""), "1979-05-27 07:32:00") == 0,
          "a local date-time with a space");
    check(strcmp(cf_get_text(c, "ld", ""), "2000-02-29") == 0, "a leap day");
    check(strcmp(cf_get_text(c, "lt", ""), "00:32:00.5") == 0, "a local time");
    check(strcmp(cf_get_text(c, "big", ""), "-inf") == 0, "-inf, as its text");
    check(strcmp(cf_get_text(c, "odd", ""), "nan") == 0, "nan, as its text");
    check(strcmp(cf_get_text(c, "poem", ""), "Roses\nare \"red\"") == 0,
          "the first line break dropped, CRLF as LF, quotes before the end kept");
    check(strcmp(cf_get_text(c, "trim", ""), "a b") == 0,
          "a backslash ending a line takes the space after it");
    check(strcmp(cf_get_text(c, "raw", ""), "C:\\x\\") == 0,
          "a literal multi-line string");
    cf_explain(c, "after", ex, sizeof ex);
    has(ex, "cf_toml.toml:14:", "and the line after them is counted right");
    cf_config_free(c);
}

/* What TOML 1.1 adds: a time without seconds, \e and \xHH, and an inline
   table over lines, with comments and a comma after its last key. */
static void test_toml_1_1(void) {
    cf_error    err = CF_ERROR_INIT;
    static char ex[1024];
    cf_config*  c = load("lt = 13:37\n"
                         "ldt = 1979-05-27T07:32Z\n"
                         "esc = \"\\e[0m \\xE9\"\n"
                         "t = {   # a comment\n"
                         "  a = 1,\n"
                         "  b = 2, # another\n"
                         "}\n"
                         "after = 1\n",
                         &err);

    check(c != NULL, "TOML 1.1 reads");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check_text(cf_get_text(c, "lt", ""), "13:37", "a time without seconds, as written");
    check_text(cf_get_text(c, "ldt", ""), "1979-05-27T07:32Z", "and a date-time");
    check_text(cf_get_text(c, "esc", ""), "\x1b[0m \xc3\xa9", "\\e and \\xHH");
    check(cf_get_int(c, "t.b", 0) == 2, "an inline table over lines");
    cf_explain(c, "after", ex, sizeof ex);
    has(ex, "cf_toml.toml:8:", "with its lines counted");
    cf_config_free(c);
}

#if CF_WITH_REAL
/* inf read as its text meets a definition that says real: the library
   keeps reals finite, so the definition refuses it, by the key's name. */
static void test_inf_against_real(void) {
    cf_builder* b;
    cf_config*  c;
    cf_def      d;
    cf_error    err = CF_ERROR_INIT;

    if (!spill("cf_toml.toml", "ratio = inf\n")) {
        return;
    }
    b = cf_build(NULL);
    cf_def_init(&d, CF_TYPE_REAL, "ratio");
    check(cf_builder_define(b, &d), "ratio is defined as real");
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_toml.toml", NULL, 0);
    c = cf_builder_create(b, &err);
    check(c == NULL || cf_get_real(c, "ratio", 0.5) == 0.5,
          "inf does not become a real");
    if (c == NULL) {
        has(err.message, "ratio", "and the refusal names the key");
    }
    cf_config_free(c);
}
#endif

/* CRLF line endings, and UTF-8 that is well formed, read as they are. */
static void test_line_endings(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load(
        "# caf\xc3\xa9\r\n[s]\r\nname = \"\xe2\x82\xac\" # \xf0\x9f\x98\x80\r\n", &err);

    check(c != NULL, "CRLF and UTF-8 read");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(strcmp(cf_get_text(c, "s.name", ""), "\xe2\x82\xac") == 0,
          "and the value is the bytes written");
    cf_config_free(c);
}

/* TOML defines a key, and a table, once (toml.io/en/v1.0.0): each way of
   defining one twice that toml-test found accepted, and the ways that
   look alike and are allowed. */
static void test_defined_once(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c;

    refused("port = 1\nport = 2\n", "'port' is already defined", "a key set twice");
    refused("a = 1\n\"a\" = 2\n", "already defined", "the same key, quoted");
    refused("[a]\nb = 1\n[a]\nc = 2\n", "defined twice", "a table with two headers");
    refused("[a]\nb = 1\n[a.b]\n", "is a value", "a header over a value");
    refused("a = false\na.b = true\n", "is a value", "a dotted key through a value");
    refused("a = {b = 1}\na.c = 2\n", "inline table", "a key added to an inline table");
    refused("a = {}\n[a.b]\n", "inline table", "a header added to an inline table");
    refused("a = {b = 1, b = 2}\n", "already defined",
            "a key twice in an inline table");
    refused("a = [{b = 1, b = 2}]\n", "already defined",
            "a key twice in a table in an array");
    refused("[fruit]\napple.color = 1\n[fruit.apple]\n", "dotted keys",
            "a header over what dotted keys defined");
    refused("[a.b.c]\nz = 9\n[a]\nb.c.t = 1\n", "a [header] defines",
            "a dotted key adding to what a header defined");
    refused("fruit = []\n[[fruit]]\n", "not as an array of tables",
            "[[ ]] on a value array");
    refused("[[t]]\n[t]\n", "array of tables", "a header over an array of tables");
    refused("[t]\n[[t]]\n", "not as an array of tables", "[[ ]] over a table");
    refused("a = [{b = 1}]\n[a.c]\n", "is a value", "a header into a value array");
    refused("t = {a = 1,,}\n", "key", "two commas in an inline table");

    /* Allowed: a table named on the way to a header and defined after it;
       sub-tables of what dotted keys defined; dotted keys sharing a table;
       and a header under the last element of an array of tables. */
    c = load("[a.b]\nx = 1\n[a]\ny = 2\n"
             "[f]\napple.color = 1\napple.size = 2\n[f.apple.texture]\nsmooth = true\n"
             "[[u]]\n[u.tls]\non = true\n[[u]]\n[u.tls]\non = false\n"
             "[[al]]\n[[al.s]]\nn = 1\n[[al]]\n[[al.s]]\nn = 2\n",
             &err);
    check(c != NULL, "what TOML allows still builds");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_get_int(c, "a.b.x", 0) == 1 && cf_get_int(c, "a.y", 0) == 2,
          "a table defined after its sub-table");
    check(cf_get_bool(c, "f.apple.texture.smooth", CF_FALSE),
          "a sub-table of a table dotted keys defined");
    check(cf_get_bool(c, "u.0.tls.on", CF_FALSE) && !cf_get_bool(c, "u.1.tls.on", 1),
          "the same header under each element of an array of tables");
    check(cf_get_int(c, "al.1.s.0.n", 0) == 2,
          "an array of tables in each element of another is its own");
    cf_config_free(c);
}

/* An array of tables reopened after another table (K-4e): TOML lets
   [[a]] come again, and [a.b] add to a's last element, after other
   tables; the reader reads the document in an order that keeps the
   array together, and each value keeps its own line. */
static void test_reopened(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c;
    char       ex[512];

    c = load("[[a]]\nx = 1\n[b]\ny = 2\n[[a]]\nx = 2\n"
             "[[n]]\nv = 1\n[n.sub]\nw = 1\n[c]\n[n.more]\nm = 1\n[[n]]\nv = 2\n"
             "[[o]]\n[[o.i]]\nq = 1\n[d]\n[[o.i]]\nq = 2\n[[o]]\n[e]\n[[o.i]]\nq = 3\n"
             "[t]\n[[t.arr]]\nk = 1\n[u]\n[[t.arr]]\nk = 2\n[t.z]\nz = 1\n",
             &err);
    check(c != NULL, "an array of tables reopened after another table builds");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_array_count(c, "a") == 2 && cf_get_int(c, "a.0.x", 0) == 1 &&
              cf_get_int(c, "a.1.x", 0) == 2 && cf_get_int(c, "b.y", 0) == 2,
          "[[a]] [b] [[a]]: two elements, and b");
    check(cf_array_count(c, "n") == 2 && cf_get_int(c, "n.0.sub.w", 0) == 1 &&
              cf_get_int(c, "n.0.more.m", 0) == 1 && cf_get_int(c, "n.1.v", 0) == 2 &&
              !cf_has(c, "n.more.m"),
          "[n.more] after [c] adds to n's last element");
    check(cf_array_count(c, "o") == 2 && cf_array_count(c, "o.0.i") == 2 &&
              cf_get_int(c, "o.0.i.1.q", 0) == 2 && cf_array_count(c, "o.1.i") == 1 &&
              cf_get_int(c, "o.1.i.0.q", 0) == 3,
          "a nested array reopened in its own element, and a new one in the next");
    check(cf_array_count(c, "t.arr") == 2 && cf_get_int(c, "t.arr.1.k", 0) == 2 &&
              cf_get_int(c, "t.z.z", 0) == 1,
          "an array of tables inside a table");
    cf_explain(c, "a.1.x", ex, sizeof ex);
    has(ex, "cf_toml.toml:6:", "a moved section keeps its line");
    cf_explain(c, "b.y", ex, sizeof ex);
    has(ex, "cf_toml.toml:4:", "and so does what it moved past");
    cf_config_free(c);

    /* Absolute headers must not count the open path a second time when
       the replay puts a child header immediately after its array. */
    {
        static char name[CF_KEY_MAX / 2 + 3];
        static char doc[2 * sizeof name + 40];
        static char key[sizeof name + 6];

        memset(name, 'a', sizeof name - 1u);
        name[sizeof name - 1u] = '\0';
        (void)sprintf(doc, "[[%s]]\nx = 1\n[b]\ny = 2\n[%s.s]\nz = 3\n", name, name);
        (void)sprintf(key, "%s.0.s.z", name);
        c = load(doc, &err);
        check(c != NULL && cf_get_int(c, key, 0) == 3 && cf_get_int(c, "b.y", 0) == 2,
              "a long absolute header is resolved under its array element");
        cf_config_free(c);
    }

    /* A leaf reopened under the last element does not turn subsequent
       sibling elements into deeper nesting during the planning pass. */
    {
        static const char start[] = "[[a]]\n[b]\n[a.extra]\ny = 2\n";
        static const char entry[] = "[[a]]\nx = 1\n";
        static char       doc[sizeof start + 40u * (sizeof entry - 1u)];
        size_t            i;

        memcpy(doc, start, sizeof start - 1u);
        for (i = 0; i < 40u; ++i) {
            memcpy(doc + sizeof start - 1u + i * (sizeof entry - 1u), entry,
                   sizeof entry - 1u);
        }
        doc[sizeof doc - 1u] = '\0';
        c                    = load(doc, &err);
        check(c != NULL && cf_array_count(c, "a") == 41u &&
                  cf_get_int(c, "a.0.extra.y", 0) == 2 &&
                  cf_get_int(c, "a.40.x", 0) == 1,
              "reopened siblings do not accumulate nesting depth");
        cf_config_free(c);
    }

    /* What TOML still forbids: [[a]] over a table, a value or an inline
       array, a header over the array, a table of its element defined
       twice, and a key twice in a reopened element. */
    refused("[a]\n[b]\n[[a]]\n", "not as an array of tables",
            "[[a]] after [b] over a table a");
    refused("a = 1\n[b]\n[[a]]\n", "not as an array of tables",
            "[[a]] after [b] over a value");
    refused("a = [{x = 1}]\n[b]\n[[a]]\n", "not as an array of tables",
            "[[a]] after [b] over an inline array");
    refused("[[a]]\n[b]\n[a]\n", "array of tables", "[a] after [b] over [[a]]");
    refused("[[a]]\n[a.s]\n[b]\n[a.s]\n", "defined twice",
            "a table of an element defined twice across another table");
    refused("[[a]]\nx = 1\n[b]\n[[a]]\nx = 2\nx = 3\n",
            "cf_toml.toml:6:", "a key twice in a reopened element, at its own line");
}

/* Many interleaved sections cross several planner allocation boundaries.
   The two ID domains (a section and an array node) must not be confused. */
static void test_reopened_growth(void) {
    static const char even[] = "[[a]]\nx=10\n[a.meta]\nm=20\n[[b]]\ny=30\n";
    static const char odd[]  = "[[a]]\nx=11\n[a.meta]\nm=21\n[[b]]\ny=31\n";
    static char       doc[130u * (sizeof even - 1u) + 1u];
    cf_error          err = CF_ERROR_INIT;
    cf_config*        c;
    unsigned          i;
    char              ex[512];

    for (i = 0; i < 130u; ++i) {
        memcpy(doc + i * (sizeof even - 1u), (i % 2u == 0u) ? even : odd,
               sizeof even - 1u);
    }
    doc[sizeof doc - 1u] = '\0';
    c                    = load(doc, &err);
    check(c != NULL, "interleaved TOML sections survive planner growth");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_array_count(c, "a") == 130 && cf_array_count(c, "b") == 130,
          "the two grown lists keep their full counts");
    check(cf_get_int(c, "a.0.x", 0) == 10 && cf_get_int(c, "a.128.x", 0) == 10 &&
              cf_get_int(c, "a.129.meta.m", 0) == 21 &&
              cf_get_int(c, "b.129.y", 0) == 31,
          "replaying the grown lists preserves node and section order");
    cf_explain(c, "a.129.meta.m", ex, sizeof ex);
    has(ex, "cf_toml.toml:778:", "a section still has its original line after growth");
    cf_config_free(c);
}

static void test_reopened_source_order(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c;
    cf_config* derived;
    c = load("[[p.a]]\n[p]\n\"a.0.s.x\" = 1\n[p.a.s]\nx = 2\n", &err);
    check(c != NULL && cf_get_int(c, "p.a.0.s.x", 0) == 2,
          "a later nested scalar wins over a dotted quoted member");
    if (c != NULL) {
        derived = cf_derive(c, "unchanged", NULL, 0, &err);
        check(derived != NULL && cf_get_int(derived, "p.a.0.s.x", 0) == 2,
              "derived snapshots retain source order");
        cf_config_free(derived);
    }
    cf_config_free(c);
    c = load("[[p.a]]\n[p.a.s]\nx = 2\n[p]\n\"a.0.s.x\" = 1\n", &err);
    check(c != NULL && cf_get_int(c, "p.a.0.s.x", 0) == 1,
          "a later dotted quoted member wins over a nested scalar");
    cf_config_free(c);
    c = load("[[p.a]]\nx = 1\n[p]\n\"a.count\" = 1\n[[p.a]]\nx = 2\n", &err);
    check(c != NULL && cf_array_count(c, "p.a") == 2,
          "an array element added later determines the array length");
    cf_config_free(c);
    c = load("[[p.a]]\nx = 1\n[[p.a]]\nx = 2\n[p]\n\"a.count\" = 1\n", &err);
    check(c != NULL && cf_array_count(c, "p.a") == 1,
          "an authored count after the array takes precedence");
    cf_config_free(c);
    c = load("[[p.a]]\nx = 1\n[[p.a]]\nx = 2\n[p]\n\"a.count\" = 1\n[p.a.s]\ny = 2\n",
             &err);
    check(c != NULL && cf_array_count(c, "p.a") == 1,
          "replaying a later nested table must not override a written count");
    cf_config_free(c);
}

/* Many keys, one table: the definitions are a hash, not a list searched
   from the start, so the record grows and rehashes without losing one. */
static void test_many_keys(void) {
    static char doc[64 * 1024];
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c;
    size_t      n = 0;
    int         i;

    for (i = 0; i < 2000; ++i) {
        n += (size_t)sprintf(doc + n, "k%d = %d\n", i, i);
    }
    n += (size_t)sprintf(doc + n, "k1999 = 0\n");
    (void)n;
    refused(doc, "'k1999' is already defined", "a key twice among two thousand");
    doc[strlen(doc) - strlen("k1999 = 0\n")] = '\0';
    c                                        = load(doc, &err);
    check(c != NULL && cf_get_int(c, "k1234", 0) == 1234,
          "two thousand distinct keys build");
    cf_config_free(c);
}

/* The document of `n` keys in the table, in an order: rising, falling, or neither.
   `kind` puts them in a [header] or an inline table; key `twice` is written once more
   at the end, and with `child` a header under the table comes last. */
static void keys_doc(char* t, unsigned n, int order, int in_line, unsigned twice,
                     int child) {
    unsigned i;

    t += sprintf(t, "%s", (in_line != 0) ? "t = { z = 0" : "[t]\nz.y = 0\n");
    for (i = 0; i < n; ++i) {
        const unsigned k = (order == 0)   ? i
                           : (order == 1) ? ((n - 1u) - i)
                                          : ((i * 7u) % n);
        t += sprintf(t, (in_line != 0) ? ", k%u = 1" : "k%u = 1\n", k);
    }
    if (twice < n) {
        t += sprintf(t, (in_line != 0) ? ", k%u = 2" : "k%u = 2\n", twice);
    }
    t += sprintf(t, "%s", (in_line != 0) ? " }\n" : "z.x = 1\n");
    if (child != 0) {
        (void)sprintf(t, "[t.k0]\na = 1\n");
    }
}

/* A table's keys are kept in a list while they are few or in order, and hashed after
   that: a key written twice is refused from either, wherever the first one is. */
static void test_keys_in_order(void) {
    static const unsigned sizes[] = {1, 2, 8, 9, 10, 11, 65, 131};
    static char           t[4096];
    unsigned              s;
    int                   way;
    int                   bad = 0;

    for (s = 0; s < (unsigned)(sizeof sizes / sizeof sizes[0]); ++s) {
        for (way = 0; way < 6; ++way) {
            const unsigned n = sizes[s];
            unsigned       twice;
            cf_config*     c;
            cf_error       err = CF_ERROR_INIT;

            keys_doc(t, n, way % 3, way / 3, n, 0);
            c = load(t, &err);
            bad += (c == NULL);
            cf_config_free(c);
            keys_doc(t, n, way % 3, way / 3, n, 1);
            c = load(t, &err);
            bad += (c != NULL); /* t.k0 is a value */
            cf_config_free(c);
            for (twice = 0; twice < n; twice += (n < 12u) ? 1u : 13u) {
                keys_doc(t, n, way % 3, way / 3, twice, 0);
                c = load(t, &err);
                bad +=
                    ((c != NULL) || (strstr(err.message, "already defined") == NULL));
                cf_config_free(c);
            }
        }
    }
    check(bad == 0, "a key written twice is found in a list and in the buckets");
}

/* What a sink is told of a document, as text. */
typedef struct told {
    char   text[8192];
    size_t n;
    double work[2048];
    size_t used;
    char   room[512];
} told;

static cf_bool told_add(told* s, const char* what, const char* name, size_t nname,
                        const char* text, size_t ntext, const cf_loc* at) {
    char   line[512];
    size_t n;

    if ((nname + ntext) > (sizeof line - 64u)) {
        return CF_FALSE;
    }
    n = (size_t)sprintf(line, "%s %.*s = %.*s @%u:%u\n", what, (int)nname,
                        (name != NULL) ? name : "", (int)ntext, text,
                        (at != NULL) ? (unsigned)at->line : 0u,
                        (at != NULL) ? (unsigned)at->col : 0u);
    if (n >= (sizeof s->text - s->n)) {
        return CF_FALSE;
    }
    memcpy(&s->text[s->n], line, n + 1u);
    s->n += n;
    return CF_TRUE;
}

static cf_bool told_table(void* ctx, const char* name, size_t n) {
    return told_add((told*)ctx, "table", name, n, "", 0u, NULL);
}

static cf_bool told_array(void* ctx, const char* name, size_t n) {
    return told_add((told*)ctx, "array", name, n, "", 0u, NULL);
}

static cf_bool told_end(void* ctx) {
    return told_add((told*)ctx, "end", "", 0u, "", 0u, NULL);
}

static cf_bool told_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                           cf_bool textual, const cf_loc* at) {
    char num[64];

    if (v->type == CF_TYPE_TEXT) {
        return told_add((told*)ctx, textual ? "textual" : "text", name, n, v->u.t.p,
                        v->u.t.n, at);
    }
    if (v->type == CF_TYPE_INT) {
        (void)sprintf(num, "%.0f", (double)v->u.i);
    } else if (v->type == CF_TYPE_BOOL) {
        (void)sprintf(num, "%s", v->u.b ? "yes" : "no");
    } else {
        (void)sprintf(num, "type %d", (int)v->type);
    }
    return told_add((told*)ctx, "scalar", name, n, num, strlen(num), at);
}

static cf_bool told_number(void* ctx, const char* name, size_t n, const cf_value* v,
                           const char* text, size_t len, const cf_loc* at) {
    return told_add((told*)ctx, (v->type == CF_TYPE_INT) ? "int" : "number", name, n,
                    text, len, at);
}

static char* told_room(void* ctx, size_t n) {
    told* s = (told*)ctx;
    return (n <= sizeof s->room) ? s->room : NULL;
}

static void* told_work(void* ctx, size_t n) {
    told*        s    = (told*)ctx;
    const size_t need = (n + sizeof s->work[0] - 1u) / sizeof s->work[0];
    void*        p    = &s->work[s->used];

    if (need > ((sizeof s->work / sizeof s->work[0]) - s->used)) {
        return NULL;
    }
    s->used += need;
    return p;
}

/* `text` read for a sink of these `numbers`, with or without a `number` of its own; the
   error, when there is one, is the last line. */
static void tell(told* s, const char* text, size_t n, unsigned numbers, int own) {
    cf_blob     blob;
    cf_doc_sink sink;
    cf_error    err = CF_ERROR_INIT;

    s->n       = 0;
    s->used    = 0;
    s->text[0] = '\0';
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = told_table;
    sink.begin_array  = told_array;
    sink.scalar       = told_scalar;
    sink.end          = told_end;
    sink.ctx          = s;
    sink.reserve_text = told_room;
    sink.reserve_work = told_work;
    sink.numbers      = numbers;
    sink.number       = own ? told_number : NULL;
    cf_blob_mem(&blob, text, n, "toml");
    if (!cf_codec_decode(cf_codec_by_name("toml"), &blob, &sink, &err)) {
        (void)told_add(s, "error", "", 0u, err.message, strlen(err.message),
                       &err.where);
    }
}

/* A sink that takes a text where it lies is given the simple lines by a loop of their
   own (D-307): what it is told is what any other sink is told. */
static void test_simple_lines(void) {
    static const char* const lines[] = {"a = 1\n",
                                        "b = \"two\"\n",
                                        "c = 'three'\n",
                                        "d = true\n",
                                        "e = false\n",
                                        "f = -4.5e3\n",
                                        "g=6\n",
                                        "h = 7 # seven\n",
                                        "i = \"\"\n",
                                        "j = \"\\t\"\n",
                                        "k.l = 8\n",
                                        "\"m\" = 9\n",
                                        "n = [1, 2]\n",
                                        "o = { p = 1 }\n",
                                        "  q = 10\n",
                                        "r  =  11\n",
                                        "s = 1979-05-27\n",
                                        "t = 0x1F\n",
                                        "u = 1_000\n",
                                        "v = 12\r\n",
                                        "\n",
                                        "# w\n",
                                        "[x]\n",
                                        "[[y]]\n",
                                        "a = 13\n",
                                        "z = 014\n",
                                        "aa = truer\n",
                                        "ab = \"open\n",
                                        "ac = 9223372036854775808\n",
                                        "ad 1\n",
                                        "ae = 1 2\n",
                                        "af = \"\xc3\xa9\"\n",
                                        "ag = 15",
                                        "ah = \"end\"",
                                        "ai = true",
                                        "aj =",
                                        "ak"};
    const unsigned           count   = (unsigned)(sizeof lines / sizeof lines[0]);
    static told              loop;
    static told              plain;
    static char              text[512];
    unsigned                 i;
    int                      bad = 0;

    for (i = 0; i < (count * count * 4u); ++i) {
        const char* const one  = lines[i % count];
        const char* const two  = lines[(i / count) % count];
        const int         own  = (int)((i / (count * count)) % 2u);
        const int         many = (int)(i / (count * count * 2u));
        char*             doc;
        size_t            n;

        /* `many`: between them more lines than the loop waits for. */
        (void)sprintf(text, "%s%s%sla = 1\nlb = 2\n", one,
                      many ? "ba = 1\nbb = 2\nbc = 3\nbd = 4\nbe = 5\nbf = 6\n"
                             "bg = 7\nbh = 8\nbi = 9\n"
                           : "",
                      two);
        /* All of it, without the last two lines, or without the line feed before them
           either: a value may be the document's end. */
        n = strlen(text) - ((i % 3u == 0u) ? 0u : (13u + (i % 3u)));
        /* its own block, so that a read past the end is seen */
        doc = (char*)malloc(n);
        if (doc == NULL) {
            check(0, "memory");
            return;
        }
        memcpy(doc, text, n);
        tell(&loop, doc, n, CF_SINK_TEXT_LENT, own);
        tell(&plain, doc, n, 0u, own);
        if (strcmp(loop.text, plain.text) != 0) {
            ++bad;
        }
        free(doc);
    }
    check(bad == 0, "simple lines are told as all others are");
    tell(&loop, "a = 1\nb = \"x\"\na = 2\n", 20u, CF_SINK_TEXT_LENT, 1);
    check(strstr(loop.text, "int a = 1 @1:5\ntext b = x @2:5\nerror") != NULL,
          "and a key written twice is found among them");
}

#include "cf_seeded_codec_test.h"

static const char g_seeded_doc[] = "title = 1\n"
                                   "[a]\nx = 1\ny = 2\n[a.b]\nz = 3\n"
                                   "[[up]]\nh = 1\n[[up]]\nh = 2\n[up.t]\ne = 1\n"
                                   "[c]\nk = 0\nj = 1\n";

static void test_seeded(void) {
    char*      big;
    size_t     n = 0;
    int        i;
    cf_error   err = CF_ERROR_INIT;
    cf_config* c;

    seeded_same("toml", g_seeded_doc, "TOML read twice is the same");

    /* Twenty thousand distinct keys in one table, built in the heap: the
       record grows and rehashes under a seed and loses none. */
    big = (char*)malloc(20000 * 16 + 16);
    if (big == NULL) {
        check(CF_FALSE, "room for the large document");
        return;
    }
    for (i = 0; i < 20000; ++i) {
        n += (size_t)sprintf(big + n, "k%d = %d\n", i, i);
    }
    c = load(big, &err);
    check(c != NULL && cf_get_int(c, "k19999", 0) == 19999 &&
              cf_get_int(c, "k12345", 0) == 12345,
          "twenty thousand distinct keys build");
    cf_config_free(c);
    free(big);
}

#if CF_WITH_EMIT
/* What TOML writes, TOML reads, and it is the same configuration. */
static void test_round_trip(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_config*  a   = load(g_doc, &err);
    cf_config*  b;
    static char out[8192];
    size_t      n;

    if (a == NULL) {
        check(0, "round trip: the original builds");
        return;
    }
    n = cf_emit(a, "toml", CF_EMIT_ALL, 0, out, sizeof out, &err);
    check(n > 0 && n < sizeof out, "the configuration is written as TOML");
    cf_config_free(a);
    if (n == 0) {
        printf("  %s\n", err.message);
        return;
    }
    a = load(g_doc, &err);
    b = load(out, &err);
    check(b != NULL, "and what was written parses");
    if (b == NULL) {
        printf("  %s\n--- written:\n%s\n", err.message, out);
        cf_config_free(a);
        return;
    }
    check(a != NULL && cf_digest(a) == cf_digest(b), "as the same configuration");
    if (a != NULL && cf_digest(a) != cf_digest(b)) {
        /* Say what differs, not only that something does. */
        static char ia[8192], ib[8192];
        cf_inspect(a, ia, sizeof ia);
        cf_inspect(b, ib, sizeof ib);
        printf("--- written:\n%s\n--- original:\n%s\n--- read back:\n%s\n", out, ia,
               ib);
    }
    cf_config_free(a);
    cf_config_free(b);
}

#if CF_WITH_JSON
/* A configuration from a JSON text of one key, the table `outer` around it
   when that is not zero: {"o...": {"i...": 1}}. The key's path is outer +
   1 + inner bytes. */
static cf_config* long_path(size_t outer, size_t inner, cf_bool sizing, cf_error* err) {
    static char       text[1024];
    cf_builder*       b;
    cf_sizing_options o;
    size_t            i, n = 0;

    text[n++] = '{';
    if (outer != 0u) {
        text[n++] = '"';
        for (i = 0; i < outer; ++i) {
            text[n++] = 'o';
        }
        memcpy(text + n, "\":{", 3);
        n += 3;
    }
    text[n++] = '"';
    for (i = 0; i < inner; ++i) {
        text[n++] = 'i';
    }
    memcpy(text + n, "\":1", 3);
    n += 3;
    if (outer != 0u) {
        text[n++] = '}';
    }
    memcpy(text + n, "}", 2);
    if (!spill("cf_toml_long.json", text)) {
        return NULL;
    }
    b = cf_build(NULL);
    if (sizing) {
        cf_sizing_options_init(&o);
        o.mode = CF_SIZING_DYNAMIC;
        check(cf_builder_sizing(b, &o), "dynamic sizing");
    }
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_toml_long.json", NULL, 0);
    return cf_builder_create(b, err);
}

/* The TOML reader takes a path of CF_KEY_MAX - 2 bytes, one less than a
   key may have, so a path past it is refused rather than written (#336). */
static void test_long_paths(void) {
    static const struct {
        size_t      outer, inner;
        cf_bool     written;
        const char* what;
    } cases[] = {
        {0u, (size_t)CF_KEY_MAX - 2u, CF_TRUE, "a key of the reader's length"},
        {0u, (size_t)CF_KEY_MAX - 1u, CF_FALSE, "a key past it"},
        {(size_t)CF_KEY_MAX - 4u, 1u, CF_TRUE, "a table's key of the length"},
        {(size_t)CF_KEY_MAX - 3u, 1u, CF_FALSE, "a long table's key past it"},
        {1u, (size_t)CF_KEY_MAX - 3u, CF_FALSE, "a long key in a table past it"}};
    static char out[2048];
    size_t      i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        cf_error   err = CF_ERROR_INIT;
        cf_config* a   = long_path(cases[i].outer, cases[i].inner, CF_FALSE, &err);
        cf_config* b;
        size_t     n;

        check(a != NULL, cases[i].what);
        if (a == NULL) {
            cf_error_clear(&err);
            continue;
        }
        n = cf_emit(a, "toml", CF_EMIT_ALL, 0, out, sizeof out, &err);
        check((n != 0u) == (cases[i].written != CF_FALSE), cases[i].what);
        if (n != 0u && n < sizeof out) {
            b = load(out, &err);
            check(b != NULL && cf_digest(a) == cf_digest(b), cases[i].what);
            cf_config_free(b);
        }
        cf_config_free(a);
        cf_error_clear(&err);
    }
#if !CF_FIXED_LIMITS
    {
        /* A raised key limit reads longer keys, so they are still written. */
        cf_error   err = CF_ERROR_INIT;
        cf_config* a   = long_path(1u, (size_t)CF_KEY_MAX + 40u, CF_TRUE, &err);

        check(a != NULL, "a long key under dynamic sizing");
        if (a != NULL) {
            check(cf_emit(a, "toml", CF_EMIT_ALL, 0, out, sizeof out, &err) != 0u,
                  "and it is written");
            cf_config_free(a);
        }
        cf_error_clear(&err);
    }
#endif
    remove("cf_toml_long.json");
}
#endif
#endif

/* A pair can begin on either side of a prefilter block, including
   a boundary with a lone opening bracket earlier in a comment. */
static void test_table_scan_boundaries(void) {
    static const size_t starts[] = {2u, 63u, 64u, 65u, 127u, 128u, 129u, 1024u};
    static const char   suffix[] = "[[q]]\nx=1\n[z]\na=3\n[[q]]\nx=2\n";
    char                doc[1100];
    size_t              i;

    for (i = 0u; i < sizeof starts / sizeof starts[0]; ++i) {
        cf_error   err = CF_ERROR_INIT;
        cf_config* conf;
        size_t     at = starts[i];

        (void)memset(doc, 'x', at);
        doc[0] = '#';
        if (at > 2u) {
            doc[1] = '[';
        }
        doc[at - 1u] = '\n';
        (void)memcpy(&doc[at], suffix, sizeof suffix);
        conf = load(doc, &err);
        check(conf != NULL, "TOML table pair works across scan boundaries");
        if (conf != NULL) {
            check(cf_get_int(conf, "q.0.x", 0) == 1, "first element survives");
            check(cf_get_int(conf, "q.1.x", 0) == 2, "reopened element survives");
            cf_config_free(conf);
        }
        cf_error_clear(&err);
    }
}

/* A header tries the nodes that the last one went through, and an array of tables is
   looked for at the beginning of a line alone. */
static void test_header_paths(void) {
    static const struct {
        const char* text;
        const char* key; /* NULL: refused */
        const char* want;
    } c[] = {
        /* The document has a mark, or its header is indented: still read in order. */
        {"\xEF\xBB\xBF[[a]]\nx = \"1\"\n[b]\n[[a]]\nx = \"2\"\n", "a.1.x", "2"},
        {"\t [[a]]\nx = \"1\"\n[b]\r\n \t[[a]]\nx = \"2\"\n", "a.1.x", "2"},
        /* The same names under another parent, and under another element. */
        {"[a.b.c]\nx = \"1\"\n[d.b.c]\nx = \"2\"\n[a.b.e]\nx = \"3\"\n", "d.b.c.x",
         "2"},
        {"[[a]]\n[a.b.c]\nx = \"1\"\n[[a]]\n[a.b.c]\nx = \"2\"\n", "a.1.b.c.x", "2"},
        {"[[a]]\n[a.b]\nx = \"1\"\n[c]\n[[a]]\n[a.b]\nx = \"2\"\n", "a.0.b.x", "1"},
        {"[a.bc]\nx = \"1\"\n[a.b]\nx = \"2\"\n[a.\"b\"c]\n", NULL, NULL},
        {"[a.b]\nx = \"1\"\n[a.'b']\n", NULL, NULL},
        /* tomlc17's tab9: a table that a header only passed through is defined by the
           dotted keys, once: a header for it is then one too many. */
        {"[a.b.c]\n[a]\nb.d = \"1\"\nb.e = \"2\"\n", "a.b.e", "2"},
        {"[a.b.c]\nx = \"1\"\n[a]\nb.d = \"2\"\n[a.b.e]\ny = \"3\"\n", "a.b.c.x", "1"},
        {"[a.b.c]\n[a]\nb.d = \"1\"\n[a.b]\n", NULL, NULL},
        {"[a.b.c]\n[a]\nb.c = \"1\"\n", NULL, NULL},
        {"[a.b.c]\n[a]\nb = \"1\"\n", NULL, NULL},
        {"[a.b]\nx = [[1]]\n[a.b.x]\n", NULL, NULL}};
    size_t i;

    for (i = 0; i < sizeof c / sizeof c[0]; ++i) {
        cf_error    err = CF_ERROR_INIT;
        cf_builder* b   = cf_build(NULL);
        cf_config*  cfg;

        cf_builder_unknown(b, CF_UNKNOWN_IGNORE);
        (void)cf_builder_document(b, "doc", CF_RANK_USER_FILE, c[i].text,
                                  strlen(c[i].text), "toml", 0u);
        cfg = cf_builder_create(b, &err);
        if (c[i].key == NULL) {
            check(cfg == NULL, c[i].text);
        } else {
            check_text((cfg != NULL) ? cf_get_text(cfg, c[i].key, "(none)")
                                     : err.message,
                       c[i].want, c[i].text);
        }
        cf_config_free(cfg);
    }
}

#endif /* CF_WITH_TOML */

int main(void) {
#if CF_WITH_TOML
    test_reads();
    test_floats();
    test_refuses();
    test_quoted_key_too_long();
    test_long_numbers();
#if CF_WITH_REAL
    test_long_reals();
    test_long_real_without_storage();
#endif
    test_radix_width();
    test_values();
    test_toml_1_1();
#if CF_WITH_REAL
    test_inf_against_real();
#endif
    test_line_endings();
    test_defined_once();
    test_reopened();
    test_reopened_growth();
    test_reopened_source_order();
    test_table_scan_boundaries();
    test_many_keys();
    test_keys_in_order();
    test_simple_lines();
    test_header_paths();
    test_seeded();
#if CF_WITH_EMIT
    test_round_trip();
#if CF_WITH_JSON
    test_long_paths();
#endif
#endif
    remove("cf_toml.toml");
#else
    printf("skipped: this build has no TOML (CF_WITH_TOML=OFF)\n");
#endif
    return cf_test_done();
}
