/*
 * test_kdl.c - KDL, version 2, as keys and values (D-146): what a node is, its entries
 * and its block, the kinds of string, numbers and keywords, what is commented out, the
 * places, and what a configuration has no place for.
 */

#include <configforge/cf_dom.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_KDL

static cf_config* read_as(const char* p, size_t n, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, p, n, "kdl", 0);
    return cf_builder_create(b, err);
}

static cf_config* reads(const char* text) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read_as(text, strlen(text), &err);

    check(c != NULL, err.message);
    cf_error_clear(&err);
    return c;
}

static void refused(const char* text, const char* words) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read_as(text, strlen(text), &err);

    check(c == NULL, words);
    has(err.message, words, words);
    cf_config_free(c);
    cf_error_clear(&err);
}

/* The text of the key `a`. */
static void one_text(const char* doc, const char* want) {
    cf_config* c = reads(doc);

    check_text(cf_get_text(c, "a", "?"), want, doc);
    cf_config_free(c);
}

static void one_int(const char* doc, const char* key, int want) {
    cf_config* c = reads(doc);

    check(cf_get_int(c, key, -99) == want, doc);
    cf_config_free(c);
}

static void test_document(void) {
    static const char doc[] = "\xEF\xBB\xBF/- kdl-version 2\r\n"
                              "// a service\r\n"
                              "name \"demo app\"\r\n"
                              "server host=localhost port=8080 {\n"
                              "    tls {\n"
                              "        on #true; cert \"/etc/c.pem\"\n"
                              "    }\n"
                              "}\n"
                              "ports 80 443 \\\n"
                              "      8080\n"
                              "verbose\n"
                              "nothing #null\n"
                              "\"log level\"\n";
    static char       text[2048];
    cf_config*        c;

    refused(doc, "'log level' is not a valid key");
    {
        static char good[sizeof doc];

        (void)memcpy(good, doc, sizeof doc);
        good[sizeof doc - sizeof "\"log level\"\n"] = '\0'; /* its last line off */
        c                                           = reads(good);
    }
    check_text(cf_get_text(c, "name", ""), "demo app", "one argument is the value");
    check_text(cf_get_text(c, "server.host", ""), "localhost", "a property");
    check(cf_get_int(c, "server.port", 0) == 8080, "another");
    check(cf_get_bool(c, "server.tls.on", CF_FALSE), "a node of a node of a node");
    check_text(cf_get_text(c, "server.tls.cert", ""), "/etc/c.pem", "after a ;");
    check(cf_get_int(c, "ports.count", 0) == 3, "arguments are an array");
    check(cf_get_int(c, "ports.2", 0) == 8080, "over a line's end");
    check(cf_explain(c, "server.port", text, sizeof text) != 0u, "explained");
    has(text, "doc:4:28", "the place of a value");
    check(cf_explain(c, "verbose", text, sizeof text) != 0u, "a node of a name only");
    cf_config_free(c);
}

static void test_top(void) {
    cf_config_free(reads(""));
    cf_config_free(reads(" \n// c\n/* a */"));
    cf_config_free(reads("/- a 1"));
    one_int("a 1", "a", 1);
    one_int("a 1; b 2;", "b", 2);
    refused("a 1;;b 2", "doc:1:5: no name of a node where one belongs, ';'");
    one_int("a {}\nb 2", "b", 2);
    one_int("a 1 {}", "a", 1);
    refused("a 1 }", "doc:1:5: a } that closes nothing");
    refused("}", "a } that closes nothing");
    refused("a { b", "doc:1:1: a node whose block does not end");
    refused("a {} b", "doc:1:6: something after a node's block, 'b'");
    refused("a {} {}", "something after a node's block, '{'");
    refused("a\"b\"", "doc:1:2: no blank before the next");
    refused("a 1\"b\"", "doc:1:4: no blank before the next");
    refused("a \"b\"1", "doc:1:6: no blank before the next");
    refused("a b=1c=2", "neither a number nor, without quotes, a text, '1c'");
    refused("1a 2", "doc:1:1: a word that begins like a number");
    refused("[a]", "no name of a node where one belongs, '['");
    refused("a ]", "neither an argument, a property nor a block, ']'");
    refused("a b=", "no value where one belongs");
    refused("a b=\n1", "no value where one belongs");
    refused("a b=c=1", "doc:1:6: no blank before the next");
    refused("a =1", "neither an argument, a property nor a block, '='");
}

static void test_both(void) {
    static const char words[] = "a node with arguments and properties or children";

    refused("a 1 b=2", "doc:1:5: a node with arguments and properties");
    refused("a b=2 1", "doc:1:7: a node with arguments and properties");
    refused("a 1 { b 2 }", "doc:1:7: a node with arguments and properties");
    refused("a 1 2 { b 2 }", words);
    refused("a 1 2 b=1", words);
    refused("a #null b=1", words);
    refused("a b=1 { b 2 }", "doc:1:9: a property and a child of one name, 'b'");
    refused("a (u8)1", "doc:1:3: a type annotation, which a configuration has no");
    refused("(x)a 1", "doc:1:1: a type annotation");
    refused("a b=(\"x y\")1", "has no place for");
    one_int("a b=1 b=2", "a.b", 2);
}

/* A node of a name that was there. */
static void test_again(void) {
    cf_config*  c = reads("a 1\na 2\n"
                          "b { x 1 }\nb { y 2 }\n"
                          "d 1\nd 2\nd { e 3 }\n"
                          "f 1 2 3\nf 4\n"
                          "g 5\ng 6 7\n"
                          "h { k 1; k { l 2 }; k 3 }\n");
    static char text[1024];

    check(cf_get_int(c, "a", 0) == 2, "the later stands");
    check(cf_explain(c, "a", text, sizeof text) != 0u, "explained");
    has(text, "doc:1:3", "the earlier is a candidate");
    check(!cf_has(c, "b.x"), "a later block is not merged");
    check(cf_get_int(c, "b.y", 0) == 2, "but takes the place");
    check(cf_get_int(c, "d.e", 0) == 3, "a block after two values");
    check(!cf_has(c, "d"), "neither of which is left");
    check(cf_get_int(c, "f", 0) == 4, "a value after an array");
    check(cf_get_int(c, "g.count", 0) == 2, "an array after a value");
    check(cf_get_int(c, "h.k", 0) == 3, "a value after a block after a value");
    cf_config_free(c);
}

static void test_words(void) {
    one_text("a b", "b");
    one_text("a -", "-");
    one_text("a --flag", "--flag");
    one_text("a .", ".");
    one_text("a +.x", "+.x");
    one_text("a caf\xC3\xA9<>,?!", "caf\xC3\xA9<>,?!");
    one_text("a true-ish", "true-ish");
    one_int("a- 3", "a-", 3);
    refused("a .5", "a word that begins like a number, and has no quotes, '.5'");
    refused("a -.5", "a word that begins like a number");
    refused("a true", "doc:1:3: a keyword without its #, which is KDL version 1");
    refused("a -inf", "version 1 and is not read, '-inf'");
    refused("null 1", "a keyword without its #");
    refused("a nan=1", "a keyword without its #");
    refused("a b\\c", "a backslash that is not the last of its line");
}

static void test_strings(void) {
    one_text("a \"\"", "");
    one_text("a \"\\\"\\\\\\n\\t\\s\\u{e9}\\u{1F600}\"",
             "\"\\\n\t \xC3\xA9\xF0\x9F\x98\x80");
    one_text("a \"x \\ \n\n   y\"", "x y");
    one_text("a #\"x\\n\"y\"#", "x\\n\"y");
    one_text("a ##\"x\"#y\"##", "x\"#y");
    one_text("a #\"\"#", "");
    one_text("a \"x\" // c", "x");
    refused("a \"x", "doc:1:3: a string that does not end");
    refused("a \"x\ny\"", "a string that does not end on its line");
    refused("a #\"x\"", "a string that does not end");
    refused("a \"\\q\"", "doc:1:4: a backslash before what it does not escape");
    refused("a \"\\/\"", "a backslash before what it does not escape");
    refused("a \"\\u00e9\"", "a backslash before what it does not escape");
    refused("a \"\\u{}\"", "a backslash before what it does not escape");
    refused("a \"\\u{0000001}\"", "a backslash before what it does not escape");
    refused("a \"\\u{d800}\"", "a backslash before what it does not escape");
    refused("a \"\\u{110000}\"", "a backslash before what it does not escape");
}

static void test_lines(void) {
    one_text("a \"\"\"\n\"\"\"", "");
    one_text("a \"\"\"\n  \"\"\"", "");
    one_text("a \"\"\"\n  x\n    y\n\n  z\n  \"\"\"", "x\n  y\n\nz");
    one_text("a \"\"\"\r\n  x\r  y\n  \"\"\"", "x\ny");
    one_text("a \"\"\"\n  \"x\" \"\"\n  \"\"\"", "\"x\" \"\"");
    one_text("a \"\"\"\n  x \\\n     y\n  \"\"\"", "x y");
    one_text("a \"\"\"\n  \\\"\"\"\n  \"\"\"", "\"\"\"");
    one_text("a \"\"\"\n  \\s x\\n\\ty\n  \"\"\"", "  x\n\ty");
    one_text("a \"\"\"\n  x\n    \n  \"\"\"", "x\n");
    one_text("a #\"\"\"\n  x\\n\n  \"\"\"y\n  \"\"\"#", "x\\n\n\"\"\"y");
    refused("a \"\"\"x\"\"\"", "that does not begin on the line after them");
    refused("a \"\"\"\n  x\"\"\"", "that ends on a line with something else");
    refused("a \"\"\"\n x\n  \"\"\"", "does not begin with the blanks of the last");
    refused("a \"\"\"\n\tx\n  \"\"\"", "does not begin with the blanks of the last");
    refused("a \"\"\"\n  x\n  \"\"", "doc:1:3: a string that does not end");
    refused("a \"\"\"\n  \\q\n  \"\"\"", "a backslash before what it does not escape");
}

static void test_numbers(void) {
    one_int("a -7", "a", -7);
    one_int("a +7", "a", 7);
    one_int("a 1_000_", "a", 1000);
    one_int("a 007", "a", 7);
    one_int("a 0x1F", "a", 31);
    one_int("a -0o1_7", "a", -15);
    one_int("a +0b101", "a", 5);
#if CF_WITH_REAL
    {
        cf_config* c = reads("a 1.5e3; b +1_0.2_5E1; c 1e2; d 1e-400");

        check(cf_get_real(c, "a", 0.0) == 1500.0, "an exponent");
        check(cf_get_real(c, "b", 0.0) == 102.5, "with its sign, and _");
        check(cf_get_real(c, "c", 0.0) == 100.0, "no point");
        cf_config_free(c);
    }
    refused("a 1e999", "a real out of a double's range");
    refused("a 1e-999", "a real out of a double's range");
#endif
    {
        cf_config* c = reads("a -0x8000000000000000; b 0x7fff_ffff_ffff_ffff");

        check(cf_get_int(c, "a", 0) == CF_I64_MIN, "the least");
        check(cf_get_int(c, "b", 0) == CF_I64_MAX, "the most");
        cf_config_free(c);
    }
    refused("a 0x8000000000000000", "doc:1:3: an integer past 64 bits signed");
    refused("a -0x8000000000000001", "an integer past 64 bits signed");
    refused("a 0xfffffffffffffffff", "an integer past 64 bits signed");
    refused("a 99999999999999999999", "an integer past 64 bits signed");
    refused("a 0x", "neither a number nor");
    refused("a 0x_1", "neither a number nor");
    refused("a 0b12", "neither a number nor");
    refused("a 1.", "neither a number nor");
    refused("a 1._5", "neither a number nor");
    refused("a 1.5.6", "neither a number nor");
    refused("a 1e", "neither a number nor");
    refused("a 0X1", "neither a number nor");
    refused("a 0n", "neither a number nor, without quotes, a text, '0n'");
}

static void test_keywords(void) {
    cf_config* c = reads("a #true; b #false; c #inf; d #-inf #nan");

    check(cf_get_bool(c, "a", CF_FALSE), "#true");
    check(!cf_get_bool(c, "b", CF_TRUE), "#false");
    check_text(cf_get_text(c, "c", ""), "inf", "#inf is its text");
    check_text(cf_get_text(c, "d.0", ""), "-inf", "#-inf is its text");
    check_text(cf_get_text(c, "d.1", ""), "nan", "#nan is its text");
    cf_config_free(c);
    refused("a #yes", "doc:1:3: a keyword that KDL does not have");
    refused("a #", "a keyword that KDL does not have");
    refused("a #true#false", "no blank before the next");
    refused("#true 1", "no name of a node where one belongs, '#'");
}

/* What a slashdash takes out. */
static void test_out(void) {
    cf_config* c;

    refused("a 1 /-2 /- 3 b=4", "a node with arguments and properties");
    c = reads("a 1 /-2 /- b=4\n"
              "/-a 5 b=1 { b (x)6; b 99999999999999999999 }\n"
              "o /-x=1 y=2 /-{ z 3 } { w 4; /-v 5 } /-{ u 6 }\n"
              "p /-\n  // c\n  1 2\n"
              "q 1 /-/* c */{ r }\n"
              "s { /-t { u { v { w } } }; }\n");
    check(cf_get_int(c, "a", 0) == 1, "an argument and a property");
    check(cf_get_int(c, "o.y", 0) == 2, "the other property");
    check(cf_get_int(c, "o.w", 0) == 4, "the block between");
    check(!cf_has(c, "o.x") && !cf_has(c, "o.z") && !cf_has(c, "o.v") &&
              !cf_has(c, "o.u"),
          "nothing of the others");
    check(cf_get_int(c, "p", 0) == 2, "over lines and a comment");
    check(cf_get_int(c, "q", 0) == 1, "a block after a comment");
    cf_config_free(c);
    refused("/-", "doc:1:3: no name of a node where one belongs");
    refused("a /-", "neither an argument, a property nor a block");
    refused("a /-/-1 2", "neither an argument, a property nor a block");
    refused("a /-{} 1", "doc:1:8: an entry after a block that is commented out, '1'");
    refused("a {} /-1", "something after a node's block, '1'");
    refused("a b=/-1 2", "no value where one belongs");
    refused("/-a \"\\q\"", "a backslash before what it does not escape");
    refused("/-a { b 1.. }", "neither a number nor");
    refused("/-a { b", "a node whose block does not end");
}

static void test_blanks(void) {
    one_int("a/* x /* y */ */1", "a", 1);
    one_int("a\xC2\xA0\x31\xE2\x80\xA8"
            "b 2",
            "b", 2);
    one_int("a 1\x0B"
            "b 2\x0C"
            "c 3\xC2\x85"
            "d 4",
            "d", 4);
    one_int("a \\ /* c */ // d\n 1", "a", 1);
    one_int("a 1 \\", "a", 1);
    one_int("a b = 1", "a.b", 1);
    one_int("a b \\\n = \\\n 1", "a.b", 1);
    refused("a /* x", "doc:1:3: a comment that does not end");
    refused("a \\ 1", "doc:1:3: a backslash that is not the last of its line");
    refused("a \"\x07\"", "doc:1:4: a character that may only stand in a document as");
    refused("a // \x7F", "a character that may only stand");
    refused("a b\xE2\x80\x8E", "a character that may only stand");
    refused("a\n\xEF\xBB\xBF"
            "b",
            "doc:2:1: a character that may only stand");
}

static void test_version(void) {
    refused("/- kdl-version 1\na 1", "doc:1:1: KDL version 1 is not read");
    refused("/-kdl-version 1", "KDL version 1 is not read");
    one_int("/- kdl-version 2\na 1", "a", 1);
    one_int("/- kdl-version 10\na 1", "a", 1);
    one_int("a 1\n/- kdl-version 1\n", "a", 1);
}

static void test_large(void) {
    static char doc[400000];
    size_t      n = 0u;
    cf_config*  c;

    /* A name's kind changes over and over: no time that grows with the square. */
    while (n < 300000u) {
        (void)memcpy(&doc[n], "a 1;a b=2\n", 10u);
        n += 10u;
    }
    doc[n] = '\0';
    c      = reads(doc);
    check(cf_get_int(c, "a.b", 0) == 2, "the last");
    cf_config_free(c);
}

static void test_depth(void) {
    static char doc[1024];
    size_t      i;

    doc[0] = '\0';
    for (i = 0u; i < 200u; ++i) {
        (void)strcat(doc, "a{");
    }
    refused(doc, "nests deeper than");
    (void)strcpy(doc, "/-");
    for (i = 0u; i < 200u; ++i) {
        (void)strcat(doc, "a{");
    }
    refused(doc, "nests deeper than");
    (void)strcpy(doc, "a ");
    for (i = 0u; i < 200u; ++i) {
        (void)strcat(doc, "/-{a ");
    }
    refused(doc, "nests deeper than");
}

static void test_codec(void) {
    const cf_codec* codec = cf_codec_by_name("kdl");
#if CF_WITH_EMIT
    const unsigned writes = CF_CODEC_WRITE;
#else
    const unsigned writes = 0u;
#endif

    check(codec != NULL, "the codec by its name");
    check((codec != NULL) && ((codec->caps & CF_CODEC_WRITE) == writes),
          "which writes where writers are built");
    check(cf_codec_by_path("niri/config.kdl") == codec, "and by its extension");
}

#if CF_WITH_EMIT && CF_WITH_DOM && CF_WITH_JSON

/* `text`, a document of the format `from`, written as `to`: NULL where it is refused.
 */
static const char* turned(const char* text, const char* from, const char* to, char* out,
                          size_t cap) {
    cf_error err = CF_ERROR_INIT;
    cf_blob  in;
    cf_sink  sink;
    cf_dom*  d;
    cf_bool  ok;

    cf_blob_mem(&in, text, strlen(text), "doc");
    d = cf_dom_read(cf_codec_by_name(from), &in, NULL, &err);
    check(d != NULL, text);
    if (d == NULL) {
        printf("  %s\n", err.message);
        cf_error_clear(&err);
        return NULL;
    }
    cf_sink_init(&sink, out, cap);
    ok = cf_dom_write(d, cf_codec_by_name(to), &sink, &err);
    cf_dom_free(d);
    cf_error_clear(&err);
    out[(sink.len < cap) ? sink.len : (cap - 1u)] = '\0';
    return ok ? out : NULL;
}

static void test_writes(void) {
    static const struct {
        const char* json;
        const char* want; /* NULL: refused */
    } docs[] = {
        {"{}", ""},
        {"{\"a\":-1,\"b\":true,\"c\":false,\"d\":null,\"e\":\"\"}",
         "a -1\nb #true\nc #false\nd #null\ne \"\"\n"},
#if CF_WITH_REAL
        {"{\"a\":1.0,\"b\":[1.5,\"x\",null]}", "a 1.0\nb 1.5 \"x\" #null\n"},
#endif
        {"{\"s\":{\"p\":1,\"t\":{\"l\":[1,2]}},\"z\":2}",
         "s {\n    p 1\n    t {\n        l 1 2\n    }\n}\nz 2\n"},
        /* names that are no words of KDL's, or its keywords */
        {"{\"a-b_9\":1,\"true\":1,\"inf\":1,\"nan\":1,\"null\":1,\"-a\":1,\"9\":1,\"a "
         "b\":1,\"a=\":1,\"\":1,\"\xC4\x9F\":1}",
         "a-b_9 1\n\"true\" 1\n\"inf\" 1\n\"nan\" 1\n\"null\" 1\n\"-a\" 1\n\"9\" 1\n"
         "\"a b\" 1\n\"a=\" 1\n\"\" 1\n\"\xC4\x9F\" 1\n"},
        {"{\"a\":\"\\\"\\\\\\b\\t\\n\\f\\r/\"}", "a \"\\\"\\\\\\b\\t\\n\\f\\r/\"\n"},
        /* what a document may not have as it is, and the line ends past ASCII */
        {"{\"a\":\"\\u0000\\u000b\\u001f\\u007f\\u0085x\\u2028\\u202e\\u2066\\ufeff\"}",
         "a \"\\u{0}\\u{b}\\u{1f}\\u{7f}\\u{85}x\\u{2028}\\u{202e}\\u{2066}\\u{feff}"
         "\"\n"},
        {"{\"a\":\"\xC2\xA0\xE2\x82\xAC\xF0\x9F\x98\x80\"}",
         "a \"\xC2\xA0\xE2\x82\xAC\xF0\x9F\x98\x80\"\n"},
        {"{\"a\":[1]}", NULL}, /* it would be 1 */
        {"{\"a\":[]}", NULL},
        {"{\"a\":{}}", NULL},
        {"{\"a\":[1,[2,3]]}", NULL},
        {"{\"a\":[{\"b\":1},{\"b\":2}]}", NULL}};
    static char kdl[1024];
    static char json[1024];
    static char again[1024];
    size_t      i;

    for (i = 0u; i < sizeof docs / sizeof docs[0]; ++i) {
        const char* const got = turned(docs[i].json, "json", "kdl", kdl, sizeof kdl);

        check((docs[i].want == NULL) == (got == NULL), docs[i].json);
        if ((docs[i].want != NULL) && (got != NULL)) {
            check_text(got, docs[i].want, docs[i].json);
            check(
                (turned(got, "kdl", "json", json, sizeof json) != NULL) &&
                    (turned(docs[i].json, "json", "json", again, sizeof again) != NULL),
                "it is read");
            check_text(json, again, "back as it was");
        }
    }
}

#endif

int main(void) {
    test_document();
    test_top();
    test_both();
    test_again();
    test_words();
    test_strings();
    test_lines();
    test_numbers();
    test_keywords();
    test_out();
    test_blanks();
    test_version();
    test_large();
    test_depth();
    test_codec();
#if CF_WITH_EMIT && CF_WITH_DOM && CF_WITH_JSON
    test_writes();
#endif
    return cf_test_done();
}

#else

int main(void) {
    check(cf_codec_by_name("kdl") == NULL, "no KDL in this build");
    return cf_test_done();
}

#endif /* CF_WITH_KDL */
