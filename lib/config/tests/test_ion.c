/*
 * test_ion.c - Amazon Ion 1.0's binary encoding (D-142): each type and length,
 * symbol tables, annotations, padding, decimals, the places, the refusals by name, and
 * what is written. The bytes are typed here as hex, those of amazon.ion (its Python
 * library) first.
 */

#include <configforge/cf_dom.h>
#include <configforge/cf_numeric.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_ION

/* What the hex says, after the version marker. */
static char   g_doc[2048];
static size_t g_len;

static void doc(const char* hex) {
    static const char digits[] = "0123456789abcdef";
    int               high     = -1;

    memcpy(g_doc, "\xe0\1\0\xea", 4u);
    g_len = 4u;
    for (; *hex != '\0'; ++hex) {
        const char* at = strchr(digits, *hex);

        if (at == NULL) {
            continue;
        }
        if (high < 0) {
            high = (int)(at - digits);
        } else {
            g_doc[g_len++] = (char)(unsigned char)(high * 16 + (int)(at - digits));
            high           = -1;
        }
    }
}

static cf_config* read_doc(cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, g_doc, g_len, "ion", 0);
    return cf_builder_create(b, err);
}

static cf_config* reads(const char* hex) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c;

    doc(hex);
    c = read_doc(&err);
    check(c != NULL, err.message);
    cf_error_clear(&err);
    return c;
}

static void refused(const char* hex, const char* words, const char* what) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c;

    doc(hex);
    c = read_doc(&err);
    check(c == NULL, what);
    has(err.message, words, what);
    cf_config_free(c);
    cf_error_clear(&err);
}

/* A value named "name" (symbol 4) in the struct at the top. */
static void one(char* hex, const char* value) {
    size_t n = 0;
    size_t i;

    for (i = 0; value[i] != '\0'; ++i) {
        n += (value[i] != ' ') ? 1u : 0u;
    }
    sprintf(hex, "de %02x 84 %s", (unsigned)(0x80u + n / 2u + 1u), value);
}

static void one_refused(const char* value, const char* words, const char* what) {
    static char hex[512];

    one(hex, value);
    refused(hex, words, what);
}

static const char g_amazon[] =
    "eee08183dedc87bed98673657276657284706f727485686f737473816283746c73836e"
    "656783626967856c6561737485726174696f856578616374816683696e66846e6f6e6582"
    "746e817381788165817a816c8176816b8a776974685f7370616365deeb8adc8b221f908c"
    "b48161710d8e118f330111709026010000000000913880000000000000009252c10f9348"
    "bf8999999999999a9448400400000000000095487ff0000000000000960f975f98ec8199"
    "89616e6e6f74617465649a809b209cb9b421012102d39e711d9f2101";

#if CF_WITH_REAL
static void test_amazon(void) {
    cf_config* c = reads(g_amazon);
    if (c == NULL) {
        return;
    }
    check(cf_get_int(c, "server.port", 0) == 8080, "an integer in a struct");
    check_text(cf_get_text(c, "server.hosts.0", ""), "a", "a string");
    check_text(cf_get_text(c, "server.hosts.1", ""), "b", "a symbol as its text");
    check(cf_get_bool(c, "server.tls", CF_FALSE), "true");
    check(cf_get_int(c, "neg", 0) == -70000, "a negative integer");
    check(cf_get_int(c, "big", 0) == (cf_i64)1 << 40, "2^40");
    check(cf_get_int(c, "least", 0) == CF_I64_MIN, "the least");
    check(cf_type_of(c, "none") == CF_TYPE_NULL && cf_type_of(c, "tn") == CF_TYPE_NULL,
          "null, and a decimal's null");
    check_text(cf_get_text(c, "s", ""), "annotated", "an annotated string");
    check_text(cf_get_text(c, "e", "x"), "", "an empty one");
    check(cf_get_int(c, "z", 1) == 0, "zero");
    check(cf_get_int(c, "l.0.1", 0) == 2, "a list in a list");
    check_text(cf_get_text(c, "l.1.k", ""), "v", "a struct in a list");
    check(cf_get_int(c, "with_space", 0) == 1, "a name with a space");
    {
        const volatile double tenths = -0.0125;

        check(cf_get_real(c, "ratio", 0.0) == 1.5, "a decimal");
        check(cf_get_real(c, "f", 0.0) == 2.5, "a float");
        /* The library made a float of this one. */
        check(cf_get_real(c, "exact", 0.0) == tenths, "another");
        check_text(cf_get_text(c, "inf", ""), "inf", "infinity is the text inf");
    }
    cf_config_free(c);
}
#else
static void test_amazon(void) {
    refused(g_amazon, "no floating point support",
            "a decimal without CF_WITH_REAL is refused by name");
}
#endif

#if CF_WITH_REAL
static void decimal(const char* value, double want, const char* what) {
    static char hex[128];
    cf_config*  c;

    one(hex, value);
    c = reads(hex);
    check(c != NULL && cf_get_real(c, "name", 7.0) == want, what);
    cf_config_free(c);
}

static void test_decimals(void) {
    const volatile double big = 1e300, small = -12.25, most = 9223372036854775807.0;

    decimal("50", 0.0, "0d0");
    decimal("51 c1", 0.0, "0d-1, its coefficient left out");
    decimal("52 80 05", 5.0, "5d0");
    decimal("53 c2 84 c9", small, "-12.25");
    decimal("53 02 ac 01", big, "1d300, an exponent of two bytes");
    decimal("59 80 7f ff ff ff ff ff ff ff", most, "63 bits of digits");
    one_refused("5a 80 01 00 00 00 00 00 00 00 00",
                "a decimal of more than 63 bits, which a configuration does not hold",
                "72 bits");
    one_refused("53 03 a0 01", "a decimal out of a real's range", "1d416");
    one_refused("5b 01 01 01 01 01 01 01 01 01 81 01",
                "a decimal out of a real's range", "an exponent of ten bytes");
    one_refused("52 01 01", "a value longer than what holds it",
                "an exponent that does not end");
}
#else
static void test_decimals(void) {
    one_refused("51 c1", "no floating point support", "a decimal without CF_WITH_REAL");
    one_refused("40", "no floating point support", "and a float");
}
#endif

static void test_symbols(void) {
    cf_config* c;

    c = reads("d2 84 11");
    check(c != NULL && cf_get_int(c, "name", 0) == 0 &&
              cf_get_bool(c, "name", CF_FALSE),
          "a symbol of Ion's own, with no table");
    cf_config_free(c);
    /* A table of a, b; then one that adds c; then one that begins anew with d. */
    c = reads("e7 81 83 d4 87 b2 81 61"
              "de 86 8a 21 01 84 21 02");
    check(c != NULL && cf_get_int(c, "a", 0) == 1, "a table of one");
    cf_config_free(c);
    c = reads("e7 81 83 d4 87 b2 81 61"
              "ea 81 83 d7 86 71 03 87 b2 81 62"
              "d6 8a 21 01 8b 21 02");
    check(c != NULL && cf_get_int(c, "a", 0) == 1 && cf_get_int(c, "b", 0) == 2,
          "a table that joins the one before it");
    cf_config_free(c);
    c = reads("e7 81 83 d4 87 b2 81 61"
              "e7 81 83 d4 87 b2 81 62"
              "d3 8a 21 02");
    check(c != NULL && cf_get_int(c, "b", 0) == 2 && cf_get_int(c, "a", 9) == 9,
          "and one that takes its place");
    cf_config_free(c);
    c = reads("e7 81 83 d4 87 b2 81 61"
              "e0 01 00 ea"
              "e7 81 83 d4 87 b2 81 62"
              "d3 8a 21 02");
    check(c != NULL && cf_get_int(c, "b", 0) == 2, "a marker empties it");
    cf_config_free(c);
    /* symbols: ["a", 5, null.string, "b"], and a field of no meaning */
    c = reads("ee 8f 81 83 dc 84 21 07 87 b7 81 61 21 05 8f 81 62"
              "d3 8d 21 02");
    check(c != NULL && cf_get_int(c, "b", 0) == 2,
          "what is no string has a number too");
    cf_config_free(c);
    refused("ee 8f 81 83 dc 84 21 07 87 b8 81 61 21 05 8f 81 62"
            "d3 8d 21 02",
            "a value longer than what holds it", "a list one byte too long");
    c = reads("e8 81 83 d5 87 b3 81 61 8f"
              "d3 8a 21 02");
    check(c != NULL && cf_get_int(c, "a", 0) == 2,
          "a symbol without a text is no harm");
    cf_config_free(c);
    refused("e8 81 83 d5 87 b3 81 61 8f"
            "d3 8b 21 02",
            "a symbol without a text", "but where it is a name");
    refused("d3 80 21 02", "a symbol without a text", "symbol 0");
    refused("d3 8a 21 02", "a symbol that no table defines, number 10", "none defined");
    refused("e7 81 83 d4 87 b2 81 61 d3 8b 21 02", "no table defines, number 11",
            "one past them");
    refused("d3 84 71 0a", "no table defines, number 10", "a symbol as a value");
    refused("eb 81 83 d8 86 b6 d5 84 83 61 62 63", "a shared symbol table",
            "a shared table");
    refused("ea 81 83 d7 86 71 03 86 71 03 0f", "a symbol table with two imports",
            "two imports");
    refused("e7 81 83 d4 87 b1 82 61", "a value longer than what holds it",
            "a text longer than the list");
    refused("e9 81 83 d6 87 b1 80 87 b1 80", "with two lists of symbols", "two lists");
}

static void test_heads(void) {
    cf_config* c;

    c = reads("d0");
    check(c != NULL, "an empty struct");
    cf_config_free(c);
    c = reads("d1 85 84 11 85 21 02");
    check(c != NULL && cf_get_int(c, "version", 0) == 2, "a sorted struct");
    cf_config_free(c);
    c = reads("de 0085 84 11 85 21 02");
    check(c != NULL && cf_get_int(c, "version", 0) == 2, "a length of two bytes");
    cf_config_free(c);
    /* Padding: at the top, in a struct under any name, in a list, and after. */
    c = reads("02 ff ff  00  dc 80 01 ff 84 b5 00 21 01 01 ff 84 0f  0e 81 ff");
    check(c != NULL && cf_type_of(c, "name") == CF_TYPE_NULL, "padding is read past");
    cf_config_free(c);
    c = reads("d9 84 11 84 25 00 00 00 00 07");
    check(c != NULL && cf_get_int(c, "name", 0) == 7,
          "of two of a name the later wins, and an integer's leading zeros");
    cf_config_free(c);
    refused("d1 80", "a sorted struct with nothing in it", "a sorted empty struct");
    one_refused("12", "a length that values of the type do not have", "a boolean of 2");
    one_refused("41 00", "a length that values", "a float of one byte");
    one_refused("30", "a negative zero", "a negative zero");
    one_refused("31 00", "a negative zero", "and in a byte");
    one_refused("28 80 00 00 00 00 00 00 00",
                "an integer past 64 bits signed, which a configuration does not hold",
                "2^63");
    one_refused("38 80 00 00 00 00 00 00 01", "an integer past 64 bits", "-2^63-1");
    one_refused("29 01 00 00 00 00 00 00 00 00", "an integer past 64 bits", "2^64");
    one_refused("f0", "the reserved type 15", "type 15");
    one_refused("e0", "a version marker inside a value", "a marker in a struct");
    one_refused("e1 81", "a length that values", "a wrapper of one byte");
    one_refused("e3 80 81 11", "annotations without a value, or without any",
                "a wrapper with none");
    one_refused("e3 82 84 84", "annotations without a value", "and without a value");
    one_refused("e4 81 84 21 01 00", "a value longer than",
                "a struct that ends in one");
    one_refused("e5 81 84 21 01 00", "annotations longer than their value",
                "a wrapper too long");
    one_refused("e4 81 84 11 11", "annotations longer than their value",
                "one of a boolean");
    one_refused("e3 81 84 21", "a value longer than what holds it",
                "a value longer than its wrapper");
    one_refused("e6 81 84 e3 81 84 11", "annotations on annotations", "two wrappers");
    one_refused("e3 81 84 00", "or on padding", "a wrapper of padding");
    one_refused("e3 81 8a 11", "a symbol that no table defines",
                "an annotation of none");
    one_refused("82 ff fe", "a string that is not UTF-8", "ff fe");
}

static void one_date(const char* value, const char* want) {
    static char hex[512];
    cf_config*  c;

    one(hex, value);
    c = reads(hex);
    if (c != NULL) {
        check_text(cf_get_text(c, "name", ""), want, want);
    }
    cf_config_free(c);
}

/* Parts in UTC, and a text in the timestamp's own offset (D-326). */
static void test_dates(void) {
    one_date("65 c0 0f d0 81 81", "2000-01-01");
    one_date("67 80 0f d0 81 81 80 80", "2000-01-01T00:00:00Z");
    one_date("68 c0 0f d0 81 81 80 80 81", "2000-01-01T00:00:01-00:00");
    one_date("69 01 b4 0f d0 81 81 80 80 81", "2000-01-01T03:00:01+03:00");
    one_date("69 41 b4 0f d0 81 81 80 80 81", "1999-12-31T21:00:01-03:00");
    one_date("6a 80 0f d0 81 81 80 80 81 c3 7b", "2000-01-01T00:00:01.123Z");
    one_date("69 80 0f d0 81 81 80 80 81 80", "2000-01-01T00:00:01Z");
    one_date("6b 80 0f d0 81 81 80 80 81 ca 03 e8", "2000-01-01T00:00:01.0000001Z");
}

static void test_refusals(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c;

    one_refused("63 80 0f d0", "a year or a month alone", "a year");
    one_refused("64 80 0f d0 81", "a year or a month alone", "and a month");
    one_refused("65 80 0f d0 82 9e", "no date and time", "the 30th of February");
    one_refused("66 80 0f d0 81 81 81", "no date and time", "an hour without minutes");
    one_refused("68 80 0f d0 81 81 81 81 bc", "no date and time", "a second 60");
    one_refused("6a 80 0f d0 81 81 81 81 81 c1 0a", "not under a second", "10 tenths");
    one_refused("6a 80 0f d0 81 81 81 81 81 c1 81", "with a sign", "minus a tenth");
    one_refused("6a 80 0f d0 81 81 81 81 81 ca 01", "finer than a nanosecond",
                "a tenth of one");
    one_refused("69 80 0f d0 81 81 81 81 81 01", "longer than", "an exponent cut");
    one_refused("61 80", "a length that values", "one of a byte");
    one_refused("91 61", "a byte string, which a configuration has no type for",
                "clob");
    one_refused("a1 61", "a byte string", "blob");
    one_refused("c1 11", "an S-expression, which a configuration has no type for",
                "an S-expression");
    refused("", "the document is empty", "a marker alone");
    refused("02 ff ff", "the document is empty", "and padding");
    refused("21 01", "a mapping at the top, and this is another value", "an integer");
    refused("df", "at the top, and this is another value", "a struct's null");
    refused("b0", "at the top, and this is another value", "a list");
    refused("d0 d0", "byte 5: data after the document", "two structs");
    refused("d0 e0 02 00 ea", "byte 5: an Ion version of 2.0", "a later version");
    refused("d3 84 82 61", "byte 6: a value longer than what holds it", "a string cut");
    refused("de 88 84 85 61", "byte 7: a length of 5 bytes, 1 bytes are left",
            "and by the document's end");
    refused("de 88 84", "the document ends inside a value", "a name alone");
    refused("de 88", "the document ends inside a value", "a struct alone");
    refused("de 7f", "the document ends inside a value", "a length that does not end");
    refused("de 7f 7f 7f 7f 7f 7f 7f 7f 7f 7f ff", "a length or a symbol past 63 bits",
            "a length past 64 bits");
    memcpy(g_doc, "\xe0\1\0\xeb", 4u);
    c = read_doc(&err);
    check(c == NULL, "another marker");
    has(err.message, "begins with its version marker, e0 01 00 ea", "said so");
    g_len = 0;
    c     = read_doc(&err);
    check(c == NULL, "nothing");
    has(err.message, "the document is empty", "an empty document");
    cf_error_clear(&err);
}

/* Its keys are the system's "name", which the longest path has to hold. */
#if CF_KEY_MAX > (CF_MAX_DEPTH * 5)
static void test_depth(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c;
    int        i, levels;

    for (levels = CF_MAX_DEPTH; levels <= CF_MAX_DEPTH + 1; ++levels) {
        doc("");
        g_len = 4u + 4u * (size_t)(levels - 1) + 1u;
        for (i = levels - 1; i >= 0; --i) { /* outermost last, for its length */
            const size_t at   = 4u + 4u * (size_t)(levels - 1 - i);
            const size_t body = (i > 0) ? 4u * (size_t)i - 2u : 0u;

            if (i == 0) {
                g_doc[at] = '\xd0';
            } else {
                g_doc[at]     = '\xde';
                g_doc[at + 1] = (char)(unsigned char)((body >> 7) & 0x7Fu);
                g_doc[at + 2] = (char)(unsigned char)(0x80u | (body & 0x7Fu));
                g_doc[at + 3] = '\x84';
            }
        }
        c = read_doc(&err);
        if (levels > CF_MAX_DEPTH) {
            check(c == NULL, "one level more is refused");
            has(err.message, "nests deeper than", "and why");
        } else {
            check(c != NULL, err.message);
        }
        cf_config_free(c);
    }
    cf_error_clear(&err);
}
#endif

static void test_place(void) {
    static char ex[256];
    cf_config*  c = reads("d3 84 21 01");

    if (c != NULL) {
        cf_explain(c, "name", ex, sizeof ex);
        has(ex, "doc, byte 6", "a value is placed by its first byte");
    }
    cf_config_free(c);
}

#if CF_WITH_EMIT && CF_WITH_JSON
static size_t written(const char* json, const char* to, char* out, size_t cap) {
    cf_error err = CF_ERROR_INIT;
    cf_blob  in;
    cf_sink  sink;
    cf_dom*  d;
    cf_bool  ok;

    cf_blob_mem(&in, json, strlen(json), "doc");
    d = cf_dom_read(cf_codec_by_name("json"), &in, NULL, &err);
    check(d != NULL, json);
    cf_sink_init(&sink, out, cap);
    ok = cf_dom_write(d, cf_codec_by_name(to), &sink, &err);
    cf_dom_free(d);
    cf_error_clear(&err);
    return ok ? sink.len : 0u;
}

/* It is made in the buffer itself: with any room it says the same length, writes
   nothing past it, and has the document where that fits. */
static void any_room(const char* json, const char* to, const char* want, size_t n) {
    static char out[2048];
    size_t      cap;

    check(written(json, to, NULL, 0u) == n, "a measure alone gives the length");
    for (cap = 0u; cap < n + 12u; ++cap) {
        size_t i;
        int    past = 0;

        (void)memset(out, 0x5A, sizeof out);
        check(written(json, to, out, cap) == n, "the same length with any room");
        for (i = cap; i < sizeof out; ++i) {
            past |= (out[i] != 0x5A) ? 1 : 0;
        }
        check(past == 0, "nothing past the room");
        check((memcmp(out, want, n) == 0) == (cap > n),
              "and the document when it fits");
    }
}

#define ION_HEAD "\xe0\x01\x00\xea"

/* A document's head and the names before it, each number in its fewest bytes. */
static void test_writes(void) {
    static const char empty[] = ION_HEAD "\xd0";
    static const char small[] =
        ION_HEAD "\xe9\x81\x83\xd6\x87\xb4\x81"
                 "a\x81"
                 "b\xda\x8a\xb5\x11\x0f\x21\x01\x80\x8b\x31\x02";
    static const char shared[] =
        ION_HEAD "\xe9\x81\x83\xd6\x87\xb4\x81"
                 "l\x81"
                 "a\xda\x8a\xb8\xd3\x8b\x21\x01\xd3\x8b\x21\x02";
    static const char ints[] =
        ION_HEAD "\xe7\x81\x83\xd4\x87\xb2\x81"
                 "a\xde\x94\x8a\xbe\x91\x20\x22\x01\x00\x28\x7f\xff\xff\xff\xff\xff\xff"
                 "\xff\x32\x01\x00\x10";

    any_room("{}", "ion", empty, sizeof empty - 1u);
    any_room("{\"a\":[true,null,1,\"\"],\"b\":-2}", "ion", small, sizeof small - 1u);
    any_room("{\"l\":[{\"a\":1},{\"a\":2}]}", "ion", shared, sizeof shared - 1u);
    any_room("{\"a\":[0,256,9223372036854775807,-256,false]}", "ion", ints,
             sizeof ints - 1u);
#if CF_WITH_REAL
    {
        static const char reals[] = ION_HEAD
            "\xe7\x81\x83\xd4\x87\xb2\x81"
            "a\xde\x91\x8a\xbe\x8e\x44\x3f\xc0\0\0\x48\x3f\xb9\x99\x99\x99\x99\x99"
            "\x9a";

        any_room("{\"a\":[1.5,0.1]}", "ion", reals, sizeof reals - 1u);
    }
#endif
}

/* More names than the encoder keeps, twice: every one is read back with its value. */
static void test_many_names(void) {
    enum { NAMES = 300 };
    static char json[32768];
    static char out[32768];
    static char back[32768];
    size_t      n = 0u;
    unsigned    i;
    unsigned    k;
    cf_error    err = CF_ERROR_INIT;
    cf_blob     in;
    cf_sink     sink;
    cf_dom*     d;

    json[n++] = '{';
    for (k = 0u; k < 2u; ++k) {
        n += (size_t)sprintf(&json[n], "%s\"r%u\":{", (k != 0u) ? "," : "", k);
        for (i = 0u; i < (unsigned)NAMES; ++i) {
            n += (size_t)sprintf(&json[n], "%s\"%.*s%u\":%u", (i != 0u) ? "," : "",
                                 (int)(i % 20u), "nnnnnnnnnnnnnnnnnnnn", i,
                                 i * (k + 1u));
        }
        json[n++] = '}';
    }
    json[n++] = '}';
    json[n]   = '\0';
    n         = written(json, "ion", out, sizeof out);
    check((n != 0u) && (n < sizeof out), "many names are written");
    cf_blob_mem(&in, out, n, "doc");
    d = cf_dom_read(cf_codec_by_name("ion"), &in, NULL, &err);
    check(d != NULL, err.message);
    cf_sink_init(&sink, back, sizeof back);
    check(cf_dom_write(d, cf_codec_by_name("json"), &sink, &err),
          "and written as JSON");
    cf_sink_terminate(&sink);
    cf_dom_free(d);
    cf_error_clear(&err);
    k = 0u;
    for (i = 0u; back[i] != '\0'; ++i) { /* without the blanks */
        if ((back[i] != ' ') && (back[i] != '\n')) {
            back[k++] = back[i];
        }
    }
    back[k] = '\0';
    check(strcmp(back, json) == 0, "the same names and values");
}
#endif

int main(void) {
    test_amazon();
    test_decimals();
    test_symbols();
    test_heads();
    test_dates();
    test_refusals();
#if CF_KEY_MAX > (CF_MAX_DEPTH * 5)
    test_depth();
#endif
    test_place();
#if CF_WITH_EMIT && CF_WITH_JSON
    test_writes();
    test_many_names();
#endif
    return cf_test_done();
}

#else /* !CF_WITH_ION */

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, "\xe0\1\0\xea", 4, "ion", 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a build without Ion refuses it");
    has(err.message, "CF_WITH_ION", "by the option's name");
    cf_config_free(c);
    cf_error_clear(&err);
    return cf_test_done();
}

#endif
