/*
 * test_hocon.c - HOCON, one document of it (D-145): what may be left out of JSON, paths
 * as keys, what is joined on a line, merging, the kinds of string, the places, and what
 * is refused by name because its value is elsewhere.
 */

#include <configforge/cf_dom.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_HOCON

static cf_config* read_as(const char* p, size_t n, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, p, n, "hocon", 0);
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
    static const char doc[] = "\xEF\xBB\xBF// an application\r\n"
                              "name = demo app\r\n"
                              "http {\n"
                              "  host: \"0.0.0.0\", port = 8080 # comment\n"
                              "  tls\n  {\n    on : true }\n"
                              "}\n"
                              "http.host = localhost\n"
#if CF_WITH_REAL
                              "ratio = 0.5\n"
#endif
                              "nothing = null\n"
                              "ports = [ 80, 443\n  8080, ]\n"
                              "peers = [ { h = a } { p = 1 }, { h = b } ]\n"
                              "wait = 10 seconds";
    cf_config*  c = reads(doc);
    static char text[2048];

    check_text(cf_get_text(c, "name", ""), "demo app", "words of a line");
    check_text(cf_get_text(c, "http.host", ""), "localhost", "the later value");
    check(cf_get_int(c, "http.port", 0) == 8080, "beside it the earlier object");
    check(cf_get_bool(c, "http.tls.on", CF_FALSE), "an object after a line's end");
#if CF_WITH_REAL
    check(cf_get_real(c, "ratio", 0.0) == 0.5, "a real");
#endif
    check(cf_get_int(c, "ports.count", 0) == 3, "items on lines of their own");
    check(cf_get_int(c, "ports.2", 0) == 8080, "the last item");
    check(cf_get_int(c, "peers.count", 0) == 2, "two objects joined are one item");
    check_text(cf_get_text(c, "peers.0.h", ""), "a", "of the first object");
    check(cf_get_int(c, "peers.0.p", 0) == 1, "of the second object");
    check_text(cf_get_text(c, "wait", ""), "10 seconds", "a unit is not parsed");
    check(cf_explain(c, "http.port", text, sizeof text) != 0u, "explained");
    has(text, "doc:4:27", "the place of a value");
    cf_config_free(c);
}

static void test_top(void) {
    one_int("{ a = 1 }", "a", 1);
    one_int(" \n# c\n{ a = 1, } // c\n", "a", 1);
    cf_config_free(reads(""));
    cf_config_free(reads("{}"));
    cf_config_free(reads("# nothing"));
    refused("[1, 2]", "doc:1:1: a document that is an array, and not an object");
    refused("{ a = 1 } b", "doc:1:11: something after the document's object");
    refused("{ a = 1 } { b = 2 }", "something after the document's object");
    refused("{ a = 1", "doc:1:1: an object that does not end");
    refused("a = 1 }", "outside of quotes, '}'");
    refused("10", "a key without : or =");
}

static void test_words(void) {
    one_text("a = foo bar  baz ", "foo bar  baz");
    one_text("a = foo\t\"x  y\" # c", "foo\tx  y");
    one_text("a = null bar 42 \"baz\" true 3.14 hi", "null bar 42 baz true 3.14 hi");
    one_text("a = x\"y\\n\"z", "xy\nz");
    one_text("a = \"x\"\"\"\"y\"\"\"", "xy");
    one_text("a = \"\"b", "b");
    one_text("a = true false", "true false");
    one_text("a = truefoo", "truefoo");
    one_text("a = nullnull", "nullnull");
    one_text("a = 1e+5foo", "1e+5foo");
    one_text("a = true1e+5", "true1e+5");
    one_text("a = 2026-12-24", "2026-12-24");
    one_text("a = 1.2.3", "1.2.3");
    one_text("a = 0x10", "0x10");
    one_text("a = .33", ".33");
    one_text("a = -.33", "-.33");
    one_text("a = -", "-");
    one_text("a = /usr/bin//no", "/usr/bin");
    one_text("a = (42)", "(42)");
    one_text("a = caf\xC3\xA9", "caf\xC3\xA9");
    one_text("a =\xC2\xA0x\xE2\x80\xA8y\xE3\x80\x80", "x\xE2\x80\xA8y");
    refused("a = 1+2",
            "doc:1:6: a character that means something else outside of quotes, "
            "'+'");
    refused("a = x*", "outside of quotes, '*'");
    refused("a = http://x", "outside of quotes, ':'");
}

static void test_numbers(void) {
    one_int("a = -7", "a", -7);
    one_int("a = 007", "a", 7);
    one_int("a = -0", "a", 0);
#if CF_WITH_REAL
    {
        cf_config* c = reads("a = 1.5e3\nb = 1e+2, c = 1., d = 2.e1");

        check(cf_get_real(c, "a", 0.0) == 1500.0, "an exponent");
        check(cf_get_real(c, "b", 0.0) == 100.0, "with its sign");
        check(cf_get_real(c, "c", 0.0) == 1.0, "no digit after the point");
        check(cf_get_real(c, "d", 0.0) == 20.0, "and then an exponent");
        cf_config_free(c);
    }
    refused("a = 1e999", "a real out of a double's range");
#endif
    refused("a = 99999999999999999999", "doc:1:5: an integer past 64 bits signed");
    one_text("a = 99999999999999999999 x", "99999999999999999999 x");
}

static void test_strings(void) {
    one_text("a = \"\\\"\\\\\\/\\t\\u00e9\\ud83d\\ude00\"",
             "\"\\/\t\xC3\xA9\xF0\x9F\x98\x80");
    one_text("a = \"\"", "");
    one_text("a = \"\"\"x\\n\ny \"z\" \"\"\"", "x\\n\ny \"z\" ");
    one_text("a = \"\"\"x\"\"\"\"\"", "x\"\"");
    one_text("a = \"\"\"\"\"\"\"\"", "\"\"");
    refused("a = \"x", "doc:1:5: a string that does not end");
    refused("a = \"\"\"x\"\"", "a string that does not end");
    refused("a = \"x\ny\"", "a control character in a string");
    refused("a = \"\\q\"", "a backslash before what it does not escape");
    refused("a = \"\\ud800\"", "an escape that is half a surrogate pair");
}

static void test_paths(void) {
    one_int("a.b.c = 1", "a.b.c", 1);
    one_int("a.\"b\".c { d : 1 }", "a.b.c.d", 1);
    one_int("a.1.5 = 3", "a.1.5", 3);
    one_int("true.null = 3", "true.null", 3);
    one_int("x-\"y\"z = 3", "x-yz", 3);
    one_int("a.b\n = \n 3", "a.b", 3);
    one_int("includes = 3", "includes", 3);
    refused("a..b = 1", "doc:1:1: a path with nothing between its points");
    refused(".a = 1", "a path with nothing between its points");
    refused("a. = 1", "a path with nothing between its points");
    refused("a.\"\" = 1", "is not a valid key");
    refused("a b = 1", "'a b' is not a valid key");
    refused("a\nb = 1", "doc:1:1: a key without : or =");
    refused("a", "a key without : or =");
    refused("a, b = 1", "a key without : or =");
}

static void test_merge(void) {
    cf_config*  c = reads("o { a = 1, d { x = 1 } }\n"
                          "o { b = 2, d { y = 2 } }\n"
                          "o.d.z = 3\n"
                          "s { a = 1 }, s = null, s { b = 2 }\n"
                          "t { a = 1 }, t = 5\n"
                          "u = 5, u = 6, u { a = 1 }\n"
                          "v = 5, v.w = 1\n"
                          "l = [1, 2], l = [3]\n"
                          "j = { a = 1, k { p = 1 } } { a = 2, k { q = 1 } }\n"
                          "m = [1, 2] [3]\n");
    static char text[1024];

    check(cf_get_int(c, "o.a", 0) == 1, "of the first");
    check(cf_get_int(c, "o.b", 0) == 2, "of the second");
    check(cf_get_int(c, "o.d.x", 0) == 1, "of the first, deeper");
    check(cf_get_int(c, "o.d.y", 0) == 2, "of the second, deeper");
    check(cf_get_int(c, "o.d.z", 0) == 3, "through a path");
    check(cf_get_int(c, "s.a", 0) == 0, "a null between two objects parts them");
    check(cf_get_int(c, "s.b", 0) == 2, "and the later stands");
    check(cf_get_int(c, "t", 0) == 5, "a value after an object");
    check(cf_get_int(c, "u.a", 0) == 1, "an object after two values");
    check(!cf_has(c, "u"), "neither of which is left");
    check(cf_get_int(c, "v.w", 0) == 1, "a path through a value");
    check(cf_get_int(c, "l.count", 0) == 1, "of two arrays the later");
    check(cf_get_int(c, "j.a", 0) == 2, "joined objects, the later value");
    check(cf_get_int(c, "j.k.p", 0) + cf_get_int(c, "j.k.q", 0) == 2,
          "and both merged");
    check(cf_get_int(c, "m.count", 0) == 3, "joined arrays");
    cf_config_free(c);

    c = reads("a = 1\na = 2\n");
    check(cf_explain(c, "a", text, sizeof text) != 0u, "explained");
    has(text, "doc:2:5", "the place of the later");
    has(text, "doc:1:5", "the earlier is a candidate");
    cf_config_free(c);
}

static void test_separators(void) {
    one_int("a = [1,2,]", "a.count", 2);
    one_int("a = [1\n,2\n\n3]", "a.count", 3);
    one_int("a = [1 2 3]", "a.count", 1);
    one_int("a = [[1, 2]\n [3]]", "a.count", 2);
    one_int("a = [[1, 2] [3]]", "a.count", 1);
    one_int("a = 1\n, b = 2,", "b", 2);
    refused("a = [1,,2]", "doc:1:8: no value where one belongs");
    refused("a = [,]", "no value where one belongs");
    refused("a = 1,\n, b = 2", "outside of quotes, ','");
    refused("a = 1 b = 2", "outside of quotes, '='");
    refused("a = [1}", "outside of quotes, '}'");
    refused("a = [1", "doc:1:5: an array that does not end");
    refused("a = ", "no value where one belongs");
    refused("b { a = }", "no value where one belongs");
}

static void test_mixed(void) {
    static const char words[] = "values of different kinds beside each other";

    refused("a = [1] {b = 1}", words);
    refused("a = {b = 1} [1]", words);
    refused("a = {b = 1} x", words);
    refused("a = x {b = 1}", "doc:1:7: values of different kinds beside each other");
    refused("a = [1] \"x\"", words);
    one_int("a = [1] // x", "a.count", 1);
    /* As the language's own reader has it. */
    refused("a {b = 1} {c = 2}",
            "doc:1:11: something to join to an object that has no");
    refused("a {b = 1} x", "something to join to an object that has no : or =");
}

static void test_elsewhere(void) {
    refused("a = ${b}",
            "doc:1:5: a substitution, which takes its value from elsewhere");
    refused("a = ${?b}", "a substitution");
    refused("a = x ${b}", "doc:1:7: a substitution");
    refused("a = ${b} [1]", "a substitution");
    refused("a = [1] ${b}", "a substitution");
    refused("a = {b = 1} ${b}", "a substitution");
    refused("a = [ ${b} ]", "a substitution");
    refused("a = $b", "outside of quotes, '$'");
    refused("a += 1", "doc:1:3: an append, which needs the value that its key had");
    refused("include \"x\"",
            "doc:1:1: an include, which a document that is read alone");
    refused("b { include file(\"x\") }", "doc:1:5: an include");
    one_text("a = include", "include");
}

/* Each name's kind changes over and over, and words stand beside each other without a
   blank: neither may take a time that grows with the square. */
static void test_large(void) {
    static char doc[400000];
    size_t      n = 0u;
    size_t      i;
    cf_config*  c;

    while (n < 300000u) {
        (void)memcpy(&doc[n], "a=1\na{}\n", 8u);
        n += 8u;
    }
    (void)memcpy(&doc[n], "b=", 2u);
    n += 2u;
    for (i = 0u; i < 20000u; ++i) {
        (void)memcpy(&doc[n], "true", 4u);
        n += 4u;
    }
    doc[n] = '\0';
    c      = reads(doc);
    check(strlen(cf_get_text(c, "b", "")) == 80000u, "words without a blank");
    check(!cf_has(c, "a"), "the last is an empty object");
    cf_config_free(c);
}

static void test_depth(void) {
    static char doc[1024];
    size_t      i;

    (void)strcpy(doc, "a = ");
    for (i = 0u; i < 200u; ++i) {
        (void)strcat(doc, "[");
    }
    refused(doc, "nests deeper than");
    (void)strcpy(doc, "a");
    for (i = 0u; i < 200u; ++i) {
        (void)strcat(doc, ".a");
    }
    (void)strcat(doc, " = 1");
    refused(doc, "nests deeper than");
}

static void test_codec(void) {
    const cf_codec* codec = cf_codec_by_name("hocon");
#if CF_WITH_EMIT
    const unsigned writes = CF_CODEC_WRITE;
#else
    const unsigned writes = 0u;
#endif

    check(codec != NULL, "the codec by its name");
    check((codec != NULL) && ((codec->caps & CF_CODEC_WRITE) == writes),
          "which writes where writers are built");
    check(cf_codec_by_path("application.hocon") == codec, "and by its extension");
    check(cf_codec_by_path("application.conf") != codec, "not .conf, which is INI's");
}

#if CF_WITH_EMIT && CF_WITH_DOM && CF_WITH_JSON

/* `json` as HOCON: the text, or NULL where the writer refuses. */
static const char* written(const char* json, char* out, size_t cap) {
    cf_error err = CF_ERROR_INIT;
    cf_blob  in;
    cf_sink  sink;
    cf_dom*  d;
    cf_bool  ok;

    cf_blob_mem(&in, json, strlen(json), "doc");
    d = cf_dom_read(cf_codec_by_name("json"), &in, NULL, &err);
    check(d != NULL, json);
    cf_sink_init(&sink, out, cap);
    ok = cf_dom_write(d, cf_codec_by_name("hocon"), &sink, &err);
    cf_dom_free(d);
    cf_error_clear(&err);
    out[(sink.len < cap) ? sink.len : (cap - 1u)] = '\0';
    return ok ? out : NULL;
}

/* What is written is read back in unit.test_roundtrip. */
static void test_writes(void) {
    static const struct {
        const char* json;
        const char* want; /* NULL: refused */
    } docs[] = {{"{}", ""},
                {"{\"a\":-1,\"b\":true,\"c\":false,\"d\":null,\"e\":\"\"}",
                 "a = -1\nb = true\nc = false\nd = null\ne = \"\"\n"},
                {"{\"s\":{\"p\":1,\"t\":{\"u\":2}},\"z\":{}}",
                 "s = {\n    p = 1\n    t = {\n        u = 2\n    }\n}\nz = {}\n"},
                {"{\"l\":[1,\"x\",[],[2],{\"b\":3},{}]}",
                 "l = [1, \"x\", [], [2], {\n    b = 3\n}, {}]\n"},
                {"{\"o\":{\"9\":1,\"-a\":1,\"a "
                 "b\":1,\"\":1,\"for\":1,\"include\":1,\"null\":1}}",
                 "o = {\n    \"9\" = 1\n    \"-a\" = 1\n    \"a b\" = 1\n    \"\" = 1\n"
                 "    \"for\" = 1\n    \"include\" = 1\n    \"null\" = 1\n}\n"},
                {"{\"a b\":1,\"include\":2}", "\"a b\" = 1\n\"include\" = 2\n"},
                {"{\"a\":\"\\\"\\\\\\n\\b\\u0000 ${x}\"}",
                 "a = \"\\\"\\\\\\n\\b\\u0000 ${x}\"\n"}};
    char   out[512];
    size_t i;

    for (i = 0u; i < sizeof docs / sizeof docs[0]; ++i) {
        const char* const got = written(docs[i].json, out, sizeof out);

        check((docs[i].want == NULL) == (got == NULL), docs[i].json);
        if ((docs[i].want != NULL) && (got != NULL)) {
            check_text(got, docs[i].want, docs[i].json);
        }
    }
}

#endif

int main(void) {
    test_document();
    test_top();
    test_words();
    test_numbers();
    test_strings();
    test_paths();
    test_merge();
    test_separators();
    test_mixed();
    test_elsewhere();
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
    check(cf_codec_by_name("hocon") == NULL, "no HOCON in this build");
    return cf_test_done();
}

#endif /* CF_WITH_HOCON */
