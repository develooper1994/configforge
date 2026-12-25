/*
 * test_number_options.c - numbers a double or 64 bits do not hold (K-10b,
 * K-10c-m, D-241).
 *
 * cf_number_options says what becomes of them: a real too small for a
 * double (zero, or refused), TOML's and YAML's infinities and NaN (refused
 * where a real is declared, or reals), a number past the range (refused, or
 * its literal as text). Each is read with the option and without it, held
 * against a definition, and written back.
 */

#include <configforge/configforge.h>

#include <string.h>

#include "cf_test.h"

#if CF_WITH_REAL && CF_WITH_JSON && CF_WITH_TOML && CF_WITH_YAML

#include <float.h>

typedef enum no_def { NO_NONE, NO_INT, NO_REAL, NO_TEXT, NO_SECRET } no_def;

/* One document, with the options and, for the key `a`, a definition. */
static cf_config* no_read(const char* format, const char* text, int under, int odd,
                          int over, no_def d, cf_error* err) {
    cf_number_options o;
    cf_builder*       b = cf_build(NULL);

    cf_number_options_init(&o);
    o.underflow = under;
    o.nonfinite = odd;
    o.overflow  = over;
    check(cf_builder_numbers(b, &o), "the options are accepted");
    cf_builder_document(b, "n.doc", CF_RANK_USER_FILE, text, strlen(text), format, 0);
    switch (d) {
    case NO_INT:
        cf_builder_int(b, "a", 1, CF_I64_MIN, CF_I64_MAX, 0);
        break;
    case NO_REAL:
        cf_builder_real(b, "a", 1.0, -DBL_MAX, DBL_MAX, 0);
        break;
    case NO_SECRET:
        cf_builder_int(b, "a", 1, CF_I64_MIN, CF_I64_MAX, CF_SENSITIVE);
        break;
    case NO_TEXT:
        cf_builder_text(b, "a", "", 0);
        break;
    case NO_NONE:
        break;
    }
    cf_error_clear(err);
    return cf_builder_create(b, err);
}

static void no_refused(const char* format, const char* text, int under, int odd,
                       int over, no_def d, const char* says) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = no_read(format, text, under, odd, over, d, &err);

    check(c == NULL, text);
    check(c != NULL || strstr(err.message, says) != NULL, says);
    if (c == NULL && strstr(err.message, says) == NULL) {
        printf("    %s: '%s'\n", format, err.message);
    }
    check(c != NULL || err.reason == CF_REASON_NUMBER_RANGE,
          "the reason is the number's range");
    cf_config_free(c);
    cf_error_clear(&err);
}

static cf_config* no_accepted(const char* format, const char* text, int under, int odd,
                              int over, no_def d) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = no_read(format, text, under, odd, over, d, &err);

    check(c != NULL, text);
    if (c == NULL) {
        printf("    %s: '%s'\n", format, err.message);
    }
    cf_error_clear(&err);
    return c;
}

static void no_underflow(void) {
    static const char* const doc[][2] = {
        {"json", "{\"a\": 1e-400}"},    {"toml", "a = 1e-400\n"},
        {"yaml", "a: 1e-400\n"},        {"yaml", "a: !!float 1e-400\n"},
        {"json", "{\"a\": -2.4e-324}"}, {"ini", "a = 1e-400\n"}};
    size_t i;

    for (i = 0; i < sizeof doc / sizeof doc[0]; ++i) {
        double     r = 1.0;
        cf_config* c;

        if (strcmp(doc[i][0], "ini") == 0 && cf_codec_by_name("ini") == NULL) {
            continue;
        }
        c = no_accepted(doc[i][0], doc[i][1], CF_UNDERFLOW_ZERO, 0, 0, NO_NONE);
        check(cf_try_real(c, "a", &r) == CF_OK && !(r > 0.0) && !(r < 0.0),
              "by default it is zero");
        cf_config_free(c);
        no_refused(doc[i][0], doc[i][1], CF_UNDERFLOW_REFUSE, 0, 0, NO_NONE,
                   "a real too small for a double");
        no_refused(doc[i][0], doc[i][1], CF_UNDERFLOW_REFUSE, 0, 0, NO_REAL,
                   "a real too small for a double");
    }
    cf_config_free(no_accepted("json", "{\"a\": 0.0e-999, \"b\": 5e-324}",
                               CF_UNDERFLOW_REFUSE, 0, 0, NO_NONE));
    /* and one a reference makes */
    no_refused("json", "{\"p\": \"1e-\", \"a\": \"${p}400\"}", CF_UNDERFLOW_REFUSE, 0,
               0, NO_NONE, "a real too small for a double");
}

/* `c` written as `format` is `want`; NULL: refused with CF_E_CONVERT. */
static void no_emits(const cf_config* c, const char* format, const char* want) {
    char     buf[512];
    cf_error err = CF_ERROR_INIT;
    size_t   n;

    if (!cf_has_feature("emit") || cf_codec_by_name(format) == NULL) {
        return;
    }
    n = cf_emit(c, format, CF_EMIT_ALL, 0, buf, sizeof buf, &err);
    if (want == NULL) {
        check(n == 0 && err.code == CF_E_CONVERT, format);
        check(buf[0] == '\0', "and nothing is written");
    } else {
        check(n != 0 && strcmp(buf, want) == 0, format);
    }
    if ((want == NULL) ? (n != 0) : (strcmp(buf, want) != 0)) {
        printf("    %s: '%s' (%s)\n", format, buf, err.message);
    }
    cf_error_clear(&err);
}

static void no_nonfinite(void) {
    static const char toml[] = "a = inf\nb = -inf\nc = nan\nd = +inf\ne = -nan\n";
    static const char yaml[] =
        "a: .inf\nb: -.Inf\nc: .NaN\nd: !!float +.INF\ne: !!float .nan\n";
    int i;

    for (i = 0; i < 2; ++i) {
        const char* format = (i == 0) ? "toml" : "yaml";
        const char* text   = (i == 0) ? toml : yaml;
        double      a = 0.0, b = 0.0, n = 0.0, d = 0.0;
        cf_config*  c = no_accepted(format, text, 0, CF_NONFINITE_REFUSE, 0, NO_NONE);
        cf_config*  again;
        cf_error    err = CF_ERROR_INIT;
        char        buf[256];

        check(cf_type_of(c, "a") == CF_TYPE_TEXT, "by default it is its text");
        cf_config_free(c);
        check(no_read(format, text, 0, CF_NONFINITE_REFUSE, 0, NO_REAL, &err) == NULL,
              "which a real refuses");
        cf_error_clear(&err);

        c = no_accepted(format, text, 0, CF_NONFINITE_ACCEPT, 0, NO_NONE);
        check(cf_try_real(c, "a", &a) == CF_OK && a > DBL_MAX, "inf");
        check(cf_try_real(c, "b", &b) == CF_OK && b < -DBL_MAX, "-inf");
        check(cf_try_real(c, "c", &n) == CF_OK && n != n, "nan");
        check(cf_try_real(c, "d", &d) == CF_OK && d > DBL_MAX, "+inf");
        no_emits(c, "toml", "a = inf\nb = -inf\nc = nan\nd = inf\ne = nan\n");
        no_emits(c, "yaml", "a: .inf\nb: -.inf\nc: .nan\nd: .inf\ne: .nan\n");
        no_emits(c, "json", NULL);
        no_emits(c, "ini", NULL);
        if (cf_has_feature("emit")) {
            check(cf_emit(c, format, CF_EMIT_ALL, 0, buf, sizeof buf, &err) != 0,
                  format);
            again = no_accepted(format, buf, 0, CF_NONFINITE_ACCEPT, 0, NO_NONE);
            check(cf_try_real(again, "b", &b) == CF_OK && b < -DBL_MAX,
                  "it reads back");
            cf_config_free(again);
        }
        cf_config_free(c);
        cf_error_clear(&err);

        /* a bound still holds, and none holds NaN */
        check(no_read(format, text, 0, CF_NONFINITE_ACCEPT, 0, NO_REAL, &err) == NULL &&
                  strstr(err.message, "inf is outside") != NULL,
              "an infinity is outside a finite bound");
        cf_error_clear(&err);
        check(no_read(format, (i == 0) ? "a = nan\n" : "a: .nan\n", 0,
                      CF_NONFINITE_ACCEPT, 0, NO_REAL, &err) == NULL &&
                  strstr(err.message, "nan is outside") != NULL,
              "NaN is outside every bound");
        cf_error_clear(&err);
    }
}

static const char* const no_big[][2] = {
    {"json", "{\"a\": 123456789012345678901234567890, \"b\": 1e999, "
             "\"c\": -9223372036854775809, \"d\": 42}"},
    {"toml", "a = 123456789012345678901234567890\nb = 1e999\n"
             "c = -9223372036854775809\nd = 42\n"},
    {"yaml", "a: 123456789012345678901234567890\nb: 1e999\n"
             "c: -9223372036854775809\nd: 42\n"},
    {"yaml", "a: !!int 123456789012345678901234567890\nb: !!float 1e999\n"
             "c: !!int -9223372036854775809\nd: !!int 42\n"}};

static void no_text_is(const cf_config* c, const char* key, const char* want) {
    size_t      n   = 0;
    const char* got = cf_get_number_text(c, key, &n);

    check(cf_type_of(c, key) == CF_TYPE_TEXT &&
              strcmp(cf_get_text(c, key, ""), want) == 0,
          want);
    check(got != NULL && strcmp(got, want) == 0 && n == strlen(want),
          "cf_get_number_text gives the literal");
}

static void no_overflow(void) {
    static const cf_pair more[] = {{"d", "43"}};
    size_t               i;

    for (i = 0; i < sizeof no_big / sizeof no_big[0]; ++i) {
        const char* f = no_big[i][0];
        const char* t = no_big[i][1];
        cf_config*  c = no_accepted(f, t, 0, 0, CF_OVERFLOW_TEXT, NO_NONE);
        cf_config*  d;
        cf_error    err = CF_ERROR_INIT;

        no_text_is(c, "a", "123456789012345678901234567890");
        no_text_is(c, "b", "1e999");
        no_text_is(c, "c", "-9223372036854775809");
        check(cf_get_int(c, "d", 0) == 42, "a number that fits is that number");
        check(cf_get_number_text(c, "d", NULL) == NULL, "and keeps no text unasked");
        no_emits(c, "json",
                 "{\n  \"a\": 123456789012345678901234567890,\n  \"b\": 1e999,\n"
                 "  \"c\": -9223372036854775809,\n  \"d\": 42\n}\n");
        no_emits(c, "toml", no_big[1][1]);
        no_emits(c, "yaml", no_big[2][1]);
        no_emits(c, "ini",
                 "a = 123456789012345678901234567890\nb = 1e999\n"
                 "c = -9223372036854775809\nd = 42\n");
        no_emits(c, "cbor", NULL);
        no_emits(c, "msgpack", NULL);
        no_emits(c, "bson", NULL);
        no_emits(c, "ubjson", NULL);
        no_emits(c, "smile", NULL);

        /* a derived configuration has the literal still */
        d = cf_derive(c, "test", more, 1, &err);
        check(d != NULL, "derived");
        if (d != NULL) {
            no_text_is(d, "a", "123456789012345678901234567890");
        }
        cf_config_free(d);
        cf_config_free(c);
        cf_error_clear(&err);

        no_refused(f, t, 0, 0, CF_OVERFLOW_TEXT, NO_INT, "is a number no int holds");
        no_refused(f, t, 0, 0, CF_OVERFLOW_TEXT, NO_REAL, "is a number no real holds");
        no_refused(f, t, 0, 0, CF_OVERFLOW_TEXT, NO_SECRET,
                   "a: a number its type cannot hold");
        c = no_accepted(f, t, 0, 0, CF_OVERFLOW_TEXT, NO_TEXT);
        no_text_is(c, "a", "123456789012345678901234567890");
        cf_config_free(c);
    }
    /* the defaults, as they were */
    no_refused("json", "{\"b\": 1e999}", 0, 0, 0, NO_NONE, "out of a real's range");
    no_refused("toml", no_big[1][1], 0, 0, 0, NO_NONE, "does not fit in 64 bits");
    {
        cf_config* c = no_accepted("json", "{\"a\": 123456789012345678901234567890}", 0,
                                   0, 0, NO_NONE);
        check(cf_type_of(c, "a") == CF_TYPE_REAL, "JSON's long integer is a real");
        cf_config_free(c);
    }
}

/* Refused though a number past the range is kept: it is no number. */
static void no_malformed(const char* format, const char* text, const char* says) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = no_read(format, text, 0, 0, CF_OVERFLOW_TEXT, NO_NONE, &err);

    check(c == NULL && strstr(err.message, says) != NULL, text);
    if (c == NULL && strstr(err.message, says) == NULL) {
        printf("    %s: '%s'\n", format, err.message);
    }
    cf_config_free(c);
    cf_error_clear(&err);
}

/* Spellings one format has and another has not. */
static void no_spellings(void) {
    cf_config* c =
        no_accepted("toml", "a = +1_000_000_000_000_000_000_000\nb = 1_0.5E+4_00\n", 0,
                    0, CF_OVERFLOW_TEXT, NO_NONE);

    no_text_is(c, "a", "+1_000_000_000_000_000_000_000");
    no_emits(c, "json", "{\n  \"a\": 1000000000000000000000,\n  \"b\": 10.5e+400\n}\n");
    cf_config_free(c);

    c = no_accepted("toml", "a = 0xFFFFFFFFFFFFFFFFFF\n", 0, 0, CF_OVERFLOW_TEXT,
                    NO_NONE);
    no_text_is(c, "a", "0xFFFFFFFFFFFFFFFFFF");
    no_emits(c, "json", NULL);
    no_emits(c, "toml", "a = 0xFFFFFFFFFFFFFFFFFF\n");
    cf_config_free(c);

    if (cf_codec_by_name("json5") != NULL) {
        c = no_accepted("json5", "{a: +.5e999, b: 5.e999}", 0, 0, CF_OVERFLOW_TEXT,
                        NO_NONE);
        no_emits(c, "toml", "a = 0.5e999\nb = 5.0e999\n");
        cf_config_free(c);
    }
    c = no_accepted("toml", "a = 0o7777_7777_7777_7777_7777_7777\n", 0, 0,
                    CF_OVERFLOW_TEXT, NO_NONE);
    no_emits(c, "toml", "a = 0o777777777777777777777777\n");
    cf_config_free(c);

    /* a number longer than the TOML reader's buffer: still its literal, and a
       real within the range is that real */
    c = no_accepted("toml",
                    "a = 1234567890123456789012345678901234567890123456789\n"
                    "b = 10000000000000000000000000000000000000000000000.0e999\n"
                    "c = 1.50000000000000000000000000000000000000000000000000\n"
                    "d = -1.0e+0000000000000000000000000000000000000000000001\n",
                    0, 0, CF_OVERFLOW_TEXT, NO_NONE);
    no_text_is(c, "a", "1234567890123456789012345678901234567890123456789");
    no_text_is(c, "b", "10000000000000000000000000000000000000000000000.0e999");
    check(cf_get_real(c, "c", 0.0) == 1.5, "a long real is the real it is");
    check(cf_get_real(c, "d", 0.0) == -10.0, "and with a long exponent");
    cf_config_free(c);
    no_malformed("toml", "a = 12345678901234567890123456789012345678901234567890x\n",
                 "malformed number");
    c = no_accepted("toml",
                    "a = 1.5_00000000000000000000000000000000000000000000\n"
                    "b = 1_0000000000000000000000000000000000000000000.0e999\n",
                    0, 0, CF_OVERFLOW_TEXT, NO_NONE);
    check(cf_get_real(c, "a", 0.0) == 1.5, "a long real with a separator is read");
    no_text_is(c, "b", "1_0000000000000000000000000000000000000000000.0e999");
    cf_config_free(c);

    /* YAML's tags: a real is held to the double's range, an integer to digits */
    c = no_accepted("yaml", "a: !!float 9223372036854775808\nb: !!float 1e999\n", 0, 0,
                    CF_OVERFLOW_TEXT, NO_NONE);
    check(cf_type_of(c, "a") == CF_TYPE_REAL, "a real past an integer's range");
    no_text_is(c, "b", "1e999");
    cf_config_free(c);
    c = no_accepted("yaml", "a: !!int 9223372036854775808\n", 0, 0, CF_OVERFLOW_TEXT,
                    NO_NONE);
    no_text_is(c, "a", "9223372036854775808");
    cf_config_free(c);
    no_malformed("yaml", "a: !!int 1e999\n", "is not a !!int");

    /* a quoted number is text, and written as text */
    c = no_accepted("yaml", "a: '123456789012345678901234567890'\n", 0, 0,
                    CF_OVERFLOW_TEXT, NO_NONE);
    check(cf_get_number_text(c, "a", NULL) == NULL, "quoted text is no number");
    no_emits(c, "json", "{\n  \"a\": \"123456789012345678901234567890\"\n}\n");
    cf_config_free(c);
}

static void no_unknown(void) {
    int i;

    for (i = 0; i < 3; ++i) {
        cf_number_options o;
        cf_error          err = CF_ERROR_INIT;
        cf_builder*       b   = cf_build(NULL);

        cf_number_options_init(&o);
        *((i == 0) ? &o.underflow : ((i == 1) ? &o.nonfinite : &o.overflow)) = 7;
        check(!cf_builder_numbers(b, &o), "a value with no meaning is refused");
        check(cf_builder_create(b, &err) == NULL && err.code == CF_E_POLICY,
              "and create reports it");
        cf_error_clear(&err);
    }
}

int main(void) {
    no_underflow();
    no_nonfinite();
    no_overflow();
    no_spellings();
    no_unknown();
    return cf_test_done();
}

#else

int main(void) {
    printf("skipped: a build without reals or without JSON, TOML and YAML\n");
    return cf_test_done();
}

#endif
