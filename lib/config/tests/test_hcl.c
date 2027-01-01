/*
 * test_hcl.c - HashiCorp's configuration language read as far as it is values (D-144):
 * attributes, blocks and their labels, each kind of value, strings and heredocs, the
 * places, and what is refused by name because it would have to be evaluated.
 */

#include <configforge/cf_dom.h>
#include <configforge/cf_emit.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_HCL

static cf_config* read_as(const char* format, const char* p, size_t n, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, p, n, format, 0);
    return cf_builder_create(b, err);
}

static cf_config* reads(const char* text) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read_as("hcl", text, strlen(text), &err);

    check(c != NULL, err.message);
    cf_error_clear(&err);
    return c;
}

static void refused(const char* text, const char* words) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = read_as("hcl", text, strlen(text), &err);

    check(c == NULL, words);
    has(err.message, words, words);
    cf_config_free(c);
    cf_error_clear(&err);
}

static void one_text(const char* doc, const char* want) {
    cf_config* c = reads(doc);

    check_text(cf_get_text(c, "a", "?"), want, doc);
    cf_config_free(c);
}

static void test_document(void) {
    static const char doc[] = "\xEF\xBB\xBF# an agent\r\n"
                              "region = \"eu\"   // a comment\n"
                              "retries=3\n"
#if CF_WITH_REAL
                              "ratio = 0.5 /* and\n another */\n"
#else
                              "ratio = 5 /* and\n another */\n"
#endif
                              "on = true\noff = false\n"
                              "nothing = null\n"
                              "ports = [80, 443,\n  8080, # the last\n]\n"
                              "tags = { env = \"prod\", \"team\": \"core\"\n"
                              "  deep = { x = [1, { y = 2 }] } }\n"
                              "server \"web\" edge {\n"
                              "  port = 8080\n"
                              "  tls { on = true }\n"
                              "  empty {}\n"
                              "}\n"
                              "server \"db\" {\n  port = 5432\n}\n"
                              "last = -7";
    cf_config*  c = reads(doc);
    static char text[2048];

    check_text(cf_get_text(c, "region", ""), "eu", "a string");
    check(cf_get_int(c, "retries", 0) == 3, "an integer");
#if CF_WITH_REAL
    check(cf_get_real(c, "ratio", 0.0) == 0.5, "a real");
#endif
    check(cf_get_bool(c, "on", CF_FALSE) && !cf_get_bool(c, "off", CF_TRUE),
          "booleans");
    check(cf_get_int(c, "ports.2", 0) == 8080, "a list over lines");
    check_text(cf_get_text(c, "tags.env", ""), "prod", "an object");
    check_text(cf_get_text(c, "tags.team", ""), "core", "a quoted name and a colon");
    check(cf_get_int(c, "tags.deep.x.1.y", 0) == 2, "and deeper");
    check(cf_get_int(c, "server.web.edge.port", 0) == 8080, "a block with two labels");
    check(cf_get_bool(c, "server.web.edge.tls.on", CF_FALSE), "a block on one line");
    check(cf_get_int(c, "server.db.port", 0) == 5432, "another of the type");
    check(cf_get_int(c, "last", 0) == -7, "a last line without an end");
    cf_explain(c, "server.db.port", text, sizeof text);
    has(text, "doc:20:10", "a value has its line and column");
    cf_config_free(c);
    cf_config_free(reads(""));
    cf_config_free(reads("  # nothing\n"));
}

static void test_strings(void) {
    one_text("a = \"\"", "");
    one_text("a = \"x\\ty\\\"z\\\\\"", "x\ty\"z\\");
    one_text("a = \"\\u00e9\\U0001F600\"", "\xC3\xA9\xF0\x9F\x98\x80");
    one_text("a = \"100% of $5 $$\"", "100% of $5 $$");
    one_text("a = \"x %%{ if }\"", "x %{ if }");
    /* What it writes is a text, in which the configuration finds its own references. */
    one_text("a = \"<$${b}>\"\nb = \"c\"", "<c>");
    one_text("a = \"# no comment // either\"", "# no comment // either");
    one_text("a = <<EOT\none\n  two\n\nEOT\n", "one\n  two\n\n");
    one_text("a = <<EOT\n  one\n  EOT\n", "  one\n");
    one_text("a = <<EOT\nEOT\n", "");
    one_text("a = <<EOT\nEOTX\nEOT\n", "EOTX\n");
    one_text("a = <<-EOT\n    one\n      two\n\n    three\n    EOT\nb = 1",
             "one\n  two\n\nthree\n");
    one_text("a = <<EOT\r\none\r\nEOT\r\n", "one\r\n");
    one_text("a = <<EOT\n\\n stays, %%{x} is written\nEOT\n",
             "\\n stays, %{x} is written\n");
    {
        cf_config* c = reads("l = [<<A\nx\nA\n, <<B\ny\nB\n]");

        check_text(cf_get_text(c, "l.1", ""), "y\n", "heredocs in a list");
        cf_config_free(c);
    }
}

static void test_refused(void) {
    /* Code, by name and with its place. */
    refused("a = 1\nb = var.x\n", "doc:2:5: an expression");
    refused("b = var.x", "value and not as code");
    refused("a = 1 + 2", "doc:1:7: an expression");
    refused("a = -x", "value and not as code");
    refused("a = !true", "value and not as code");
    refused("a = (1)", "value and not as code");
    refused("a = f(1)", "value and not as code");
    refused("a = x ? 1 : 2", "value and not as code");
    refused("a = true ? 1 : 2", "value and not as code");
    refused("a = [for x in y : x]", "value and not as code");
    refused("a = {for k, v in y : k => v}", "value and not as code");
    refused("a = [1, 2][0]", "value and not as code");
    refused("a = \"x\".y", "value and not as code");
    refused("a = {(x) = 1}", "value and not as code");
    refused("a = {x.y = 1}", "value and not as code");
    refused("a = \"x ${y}\"", "doc:1:8: a template");
    refused("a = \"x %{ if y }\"", "a template");
    refused("a = <<EOT\none\nis ${y}\nEOT\n", "doc:3:4: a template");
    /* What a body may not say twice. */
    refused("a = 1\na = 2", "doc:2:1: an attribute defined twice, 'a'");
    refused("a { x = 1 }\na { y = 1 }",
            "a block defined twice, with the same labels, 'a'");
    refused("a \"b\" {}\na b {}", "a block defined twice");
    refused("a = 1\na {}", "an attribute and a block of one name, 'a'");
    refused("a {}\na = 1", "an attribute and a block of one name, 'a'");
    refused("a {\n b = 1\n}\na b {}", "an attribute and a block of one name, 'b'");
    /* Its form. */
    refused("a = 1 b = 2", "doc:1:7: a line that goes on");
    refused("a {} b {}", "a line that goes on");
    refused("a {\n b = 1 }", "a line that goes on");
    refused("a { b = 1, c = 2 }", "written on one line");
    refused("a { b = 1\n}", "written on one line");
    refused("a { b {} }", "written on one line");
    refused("a = ", "no value where one belongs");
    refused("a =\n1", "no value where one belongs");
    refused("a = [,]", "no value where one belongs");
    refused("a = [1 2]", "value and not as code");
    refused("a = {b = 1 c = 2}", "value and not as code");
    refused("a = {b = 1\n, c = 2}", "value and not as code");
    refused("a = {for = 1}", "value and not as code");
    refused("a = {b", "a name without its value");
    refused("a", "neither = and a value");
    refused("a 1 {}", "neither = and a value");
    refused("a == 1", "neither = and a value");
    refused("a {", "doc:1:1: a block that does not end");
    refused("a = [1", "doc:1:5: a list that does not end");
    refused("a = {b = 1", "an object that does not end");
    refused("a = \"x", "a string that does not end");
    refused("a = \"x\ny\"", "a string that does not end on its line");
    refused("a = \"\\q\"", "a backslash before");
    refused("a = \"\\u12\"", "hexadecimal digits");
    refused("a = \"\\uD800\"", "an escape that is no character");
    refused("a = <<EOT\nx\n", "a heredoc that does not end");
    refused("a = <<EOT\nx\nEOT", "a heredoc that does not end");
    refused("a = << EOT\nx\nEOT\n", "a heredoc is <<");
    refused("a = 1 /* x", "a comment that does not end");
    refused("}", "a } that closes nothing");
    refused("\"a\" = 1", "no name of an attribute");
    refused("\xC3\xA9 = 1", "an identifier with a letter past ASCII");
    refused("a = 9223372036854775808", "an integer past 64 bits");
#if CF_WITH_REAL
    refused("a = 1e999", "a real out of a double's range");
#endif
    refused("a = \"caf\xE9\"", "UTF-8");
}

/* The later of two members of an object is the object's, whatever they are. */
static void test_twice(void) {
    cf_config* c =
        reads("o = { a = { x = 1 }, a = { y = 2 }, b = 1, b = 2, c = [1], c = 3\n"
              "d = 1, d = 2, d = { e = 4 } }");

    check(cf_get_int(c, "o.a.y", 0) == 2, "the later object");
    check(cf_get_int(c, "o.a.x", 0) == 0, "and nothing of the earlier");
    check(cf_get_int(c, "o.b", 0) == 2, "the later value");
    check(cf_get_int(c, "o.c", 0) == 3, "a value after a list");
    check(cf_get_int(c, "o.d.e", 0) == 4, "an object after two values");
    check(!cf_has(c, "o.d"), "neither of which is left");
    cf_config_free(c);
}

static void test_depth(void) {
    static char doc[8 * CF_MAX_DEPTH + 16];
    cf_config*  c;
    int         i, n;

    for (n = CF_MAX_DEPTH - 1; n <= CF_MAX_DEPTH; ++n) {
        strcpy(doc, "a = ");
        for (i = 1; i < n; ++i) {
            strcat(doc, "[");
        }
        strcat(doc, "1");
        for (i = 1; i < n; ++i) {
            strcat(doc, "]");
        }
        /* The key of the innermost count has to be one the build holds. */
        if (n < CF_MAX_DEPTH && (size_t)n * 2u + 8u < CF_KEY_MAX) {
            c = reads(doc);
            cf_config_free(c);
        }
    }
    strcpy(doc, "a = ");
    for (i = 0; i < CF_MAX_DEPTH + 1; ++i) {
        strcat(doc, "[");
    }
    refused(doc, "nests deeper than");
    doc[0] = '\0';
    for (i = 0; i < CF_MAX_DEPTH + 1; ++i) {
        strcat(doc, "a {\n");
    }
    refused(doc, "nests deeper than");
    strcpy(doc, "a");
    for (i = 0; i < CF_MAX_DEPTH + 1; ++i) {
        strcat(doc, " b");
    }
    strcat(doc, " {}");
    refused(doc, "nests deeper than");
}

/* Many members, so the tree grows and its buckets with it. */
static void test_many(void) {
    static char doc[60000];
    cf_config*  c;
    size_t      n = 0;
    int         i;

    for (i = 0; i < 2000; ++i) {
        n += (size_t)sprintf(doc + n, "k%d = %d\n", i, i);
    }
    for (i = 0; i < 500; ++i) {
        n += (size_t)sprintf(doc + n, "t l%d {\n v = %d\n}\n", i, i);
    }
    c = reads(doc);
    check(cf_get_int(c, "k1999", 0) == 1999 && cf_get_int(c, "k0", 9) == 0,
          "attributes");
    check(cf_get_int(c, "t.l0.v", 9) == 0 && cf_get_int(c, "t.l499.v", 0) == 499,
          "blocks of one type");
    cf_config_free(c);
    strcpy(doc + n, "k77 = 1\n");
    refused(doc, "an attribute defined twice, 'k77'");
}

#if CF_WITH_EMIT && CF_WITH_DOM && CF_WITH_JSON

/* `json` as HCL: the text, or NULL where the writer refuses. */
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
    ok = cf_dom_write(d, cf_codec_by_name("hcl"), &sink, &err);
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
    } docs[] = {
        {"{}", ""},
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
        {"{\"for\":1,\"null\":2}", "for = 1\nnull = 2\n"}, /* attributes, at the top */
        {"{\"a b\":1}", NULL},
        {"{\"9\":1}", NULL},
        {"{\"\":1}", NULL},
        {"{\"a\":\"\\\"\\\\\\n\\r\\t\\b\\u0000\\u007f\"}",
         "a = \"\\\"\\\\\\n\\r\\t\\u0008\\u0000\\u007f\"\n"},
        {"{\"a\":\"${x} %{y} $${ $ %\"}", "a = \"$${x} %%{y} $\\u0024{ $ %\"\n"}};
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

#if CF_WITH_EMIT && CF_WITH_JSON
/* A text with a ${ of its own, saved by cf_emit in each format, is that text again: one
   layer is the reference's $${ and the other is the format's. */
static void test_refs(void) {
    static const char* const formats[] = {
        "hcl",  "json", "hocon",  "kdl", "plist", "properties", "toml",
        "yaml", "ion",  "bplist", "xml", "ini",   "bencode",    "cbor"};
    /* as JSON says them, where a ${ is $${, and what they are */
    static const char* const text[][2] = {
        {"a$${b}c", "a${b}c"}, {"$$${b}", "$${b}"},
        {"$$$${b}", "$$${b}"}, {"x$$${y}$$${z}", "x$${y}$${z}"},
        {"%{b}", "%{b}"},      {"%%{b}", "%%{b}"},
        {"%$${b}", "%${b}"},   {"$", "$"}};
    size_t i;
    size_t k;

    for (i = 0; i < sizeof formats / sizeof formats[0]; ++i) {
        for (k = 0; k < sizeof text / sizeof text[0]; ++k) {
            cf_error   err = CF_ERROR_INIT;
            char       in[64];
            char       out[512];
            cf_config* c;
            size_t     n;

            if (cf_codec_by_name(formats[i]) == NULL) {
                continue;
            }
            (void)sprintf(in, "{\"t\":\"%s\"}", text[k][0]);
            c = read_as("json", in, strlen(in), &err);
            check(c != NULL, err.message);
            check_text(cf_get_text(c, "t", "?"), text[k][1], "what is saved");
            memset(out, '#', sizeof out);
            n = cf_emit(c, formats[i], CF_EMIT_ALL, 0, out, sizeof out, &err);
            check(n != 0 && n < sizeof out, formats[i]);
            check((cf_codec_by_name(formats[i])->caps & CF_CODEC_BINARY) != 0u ||
                      n == strlen(out),
                  "no byte of it is missing");
            cf_config_free(c);
            c = read_as(formats[i], out, n, &err);
            check(c != NULL, err.message);
            check_text((c != NULL) ? cf_get_text(c, "t", "?") : "", text[k][1],
                       formats[i]);
            cf_config_free(c);
            cf_error_clear(&err);
        }
    }
}
#endif

int main(void) {
    test_document();
    test_strings();
    test_refused();
    test_twice();
    test_depth();
    test_many();
#if CF_WITH_EMIT && CF_WITH_DOM && CF_WITH_JSON
    test_writes();
#endif
#if CF_WITH_EMIT && CF_WITH_JSON
    test_refs();
#endif
    return cf_test_done();
}

#else

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, "a = 1", 5, "hcl", 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a build without HCL refuses it");
    has(err.message, "CF_WITH_HCL", "by the option's name");
    cf_config_free(c);
    cf_error_clear(&err);
    return cf_test_done();
}

#endif
