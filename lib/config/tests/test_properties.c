/*
 * test_properties.c - Java .properties: the separators, comments,
 * continuations and escapes java.util.Properties reads, the keys it
 * refuses, and the build that left it out.
 */

#include <configforge/cf_dom.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#define FILE_NAME "cf_props.properties"

static cf_config* load(const char* text, cf_error* err) {
    cf_builder* b = cf_build(NULL);
    if (!spill(FILE_NAME, text)) {
        cf_builder_abort(b);
        return NULL;
    }
    cf_builder_file(b, "file", CF_RANK_USER_FILE, FILE_NAME, NULL, 0);
    return cf_builder_create(b, err);
}

#if CF_WITH_PROPERTIES

static const char g_doc[] = "# a comment\n"
                            "! and another\n"
                            "\n"
                            "server.port = 8080\n"
                            "server.host:0.0.0.0\n"
                            "greeting hello world\n"
                            "path=C:\\\\data\\\\app\n"
                            "tab=a\\tb\n"
                            "long = first, \\\n"
                            "       second\n"
                            "emoji=\\"
                            "ud83d\\"
                            "ude00\n"
                            "empty=\n"
                            "   indented.key = yes\r\n"
                            "server.port = 9090\n";

static void test_reads(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c   = load(g_doc, &err);
    static char ex[1024];

    check(c != NULL, "a .properties file builds");
    if (c == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_get_int(c, "server.port", 0) == 9090,
          "'=' separates, and a later line wins within the file");
    check(strcmp(cf_get_text(c, "server.host", ""), "0.0.0.0") == 0, "so does ':'");
    check(strcmp(cf_get_text(c, "greeting", ""), "hello world") == 0,
          "and whitespace; the value runs to the end of the line");
    check(strcmp(cf_get_text(c, "path", ""), "C:\\data\\app") == 0,
          "\\\\ is a backslash");
    check(strcmp(cf_get_text(c, "tab", ""), "a\tb") == 0, "\\t is a tab");
    check(strcmp(cf_get_text(c, "long", ""), "first, second") == 0,
          "a continuation joins the lines without the next line's indentation");
    check(strcmp(cf_get_text(c, "emoji", ""), "\xf0\x9f\x98\x80") == 0,
          "a surrogate pair in \\"
          "u escapes is one character");
    check(cf_has(c, "empty") && strcmp(cf_get_text(c, "empty", "x"), "") == 0,
          "an empty value");
    check(strcmp(cf_get_text(c, "indented.key", ""), "yes") == 0,
          "leading whitespace and a CRLF line end");

    cf_explain(c, "server.host", ex, sizeof ex);
    has(ex, FILE_NAME ":5:1", "explain names the line");
    cf_config_free(c);
}

static void refused(const char* text, const char* why, const char* what) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load(text, &err);
    check(c == NULL, what);
    if (c == NULL) {
        has(err.message, why, what);
    }
    cf_config_free(c);
}

static void test_refuses(void) {
    refused("server.Port=1\n", "that is not a valid key",
            "a key the library cannot hold - Spring's camelCase - is refused, not "
            "guessed at");
    refused("caf\\"
            "u00e9.name=x\n",
            "that is not a valid key", "so is one it cannot spell");
    refused("colon\\:-key=1\n", "a name that is not a valid key",
            "an escaped separator is part of the key, and named when it cannot be one");
    refused("a=\\"
            "u12\n",
            "four hexadecimal digits",
            "a short \\"
            "u escape");
    refused("a=\\"
            "ud83d\n",
            "half a surrogate pair", "half a surrogate pair");
    refused("=value\n", "empty key", "a line with no key");
}

static void test_typed_by_contract(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    check(spill(FILE_NAME, "port=8080\nname=007\n"), "wrote it");
    cf_builder_file(b, "file", CF_RANK_USER_FILE, FILE_NAME, NULL, 0);
    cf_builder_int(b, "port", 1, 1, 65535, 0);
    cf_builder_text(b, "name", "", 0);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_get_int(c, "port", 0) == 8080, "a defined int");
    check(c != NULL && strcmp(cf_get_text(c, "name", ""), "007") == 0,
          "and a defined text keeps its leading zeros");
    cf_config_free(c);
}

static void test_empty(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load("# nothing\n", &err);
    check(c != NULL && cf_count(c) == 0,
          "a file of comments is an empty configuration");
    cf_config_free(c);
}

#if CF_WITH_EMIT && CF_WITH_DOM && CF_WITH_JSON
/* `json` as .properties: the text, or NULL where the writer refuses. */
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
    ok = cf_dom_write(d, cf_codec_by_name("properties"), &sink, &err);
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
        {"{\"server\":{\"port\":8080,\"tls\":{\"on\":true}},\"name\":\"a b\"}",
         "server.port=8080\nserver.tls.on=true\nname=a b\n"},
        /* a blank first in a value, and any in a name */
        {"{\"a b\":\"  x \",\"e\":\"\"}", "a\\ b=\\  x \ne=\n"},
        {"{\"a\":\"=:#!\\\\\\t\\n\\r\\f\"}", "a=\\=\\:\\#\\!\\\\\\t\\n\\r\\f\n"},
        {"{\"a\":\"\\u0001\\u0000\\u001f\"}", "a=\\u0001\\u0000\\u001F\n"},
        {"{\"\xC4\x9F\":\"\xE2\x82\xAC\"}", "\xC4\x9F=\xE2\x82\xAC\n"},
        {"{\"a.b\":1}", NULL}, /* it would be b in a */
        {"{\"\":1}", NULL},
        {"{\"a\":null}", "a=null\n"}, /* as INI, and as an edit in place */
        {"{\"a\":[1]}", NULL},
        {"{\"a\":{}}", NULL},
        {"{\"a\":{\"b\":{}}}", NULL}};
    char   out[256];
    size_t i;

    for (i = 0; i < sizeof docs / sizeof docs[0]; ++i) {
        const char* const got = written(docs[i].json, out, sizeof out);

        check((docs[i].want == NULL) ? (got == NULL)
                                     : (got != NULL && strcmp(got, docs[i].want) == 0),
              docs[i].json);
    }
}

/* What is written is what the reader takes. */
static void test_written_is_read(void) {
    static char  json[(CF_PATH_MAX * 2) + 32];
    static char  out[(CF_PATH_MAX * 2) + 32];
    const size_t most = (size_t)CF_PATH_MAX * 2u;
    cf_error     err  = CF_ERROR_INIT;
    cf_config*   c;

    check(written("{\"a\":{\"b c\":\" #x\\n\\\\y \"}}", out, sizeof out) != NULL,
          "it is written");
    c = load("", &err);
    cf_config_free(c);
    c = load(out, &err);
    check(c == NULL, "a name with a blank is no key of a configuration");
    cf_error_clear(&err);
    check(written("{\"a\":{\"b\":\" #x\\n\\\\y \"}}", out, sizeof out) != NULL,
          "and another");
    c = load(out, &err);
    check(c != NULL && strcmp(cf_get_text(c, "a.b", ""), " #x\n\\y ") == 0,
          "it is read back as it was");
    cf_config_free(c);

    /* longer than any buffer of the reader's own, plain and escaped */
    (void)strcpy(json, "{\"a\":\"");
    (void)memset(&json[6], 'x', most);
    (void)strcpy(&json[6u + most], "yy\"}");
    check(written(json, out, sizeof out) != NULL, "a long value");
    c = load(out, &err);
    check(c != NULL && strlen(cf_get_text(c, "a", "")) == most + 2u, "is read back");
    cf_config_free(c);
    (void)strcpy(&json[6u + most], "\\ty\"}");
    check(written(json, out, sizeof out) != NULL, "a long value with an escape");
    c = load(out, &err);
    check(c != NULL && strlen(cf_get_text(c, "a", "")) == most + 2u &&
              cf_get_text(c, "a", "")[most] == '\t',
          "is read back too");
    cf_config_free(c);
}
#endif

#else

static void test_disabled(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load("a=1\n", &err);
    check(c == NULL, "a .properties file is refused without CF_WITH_PROPERTIES");
    has(err.message, "CF_WITH_PROPERTIES", "and the error names the option");
    cf_config_free(c);
}

#endif /* CF_WITH_PROPERTIES */

int main(void) {
#if CF_WITH_PROPERTIES
    test_reads();
    test_refuses();
    test_typed_by_contract();
    test_empty();
#if CF_WITH_EMIT && CF_WITH_DOM && CF_WITH_JSON
    test_writes();
    test_written_is_read();
#endif
#else
    test_disabled();
#endif
    remove(FILE_NAME);
    return cf_test_done();
}
