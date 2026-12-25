/*
 * test_nullable.c - a null in a document as absence (D-304).
 *
 * A null where the contract allows one, and one for a table, says nothing: the sources
 * below and the default count. Anywhere else it is a value of another type.
 */
#include "configforge/configforge.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_text.h"

#include "cf_test.h"

#include <stdlib.h>
#include <string.h>

#define NULL_KEY ((unsigned)CF_NULLABLE)

#if CF_WITH_JSON

static cf_builder* contract(void) {
    cf_builder* b = cf_build(NULL);

    (void)cf_builder_int(b, "port", 8080, 1, 65535, NULL_KEY);
    (void)cf_builder_text(b, "host", NULL, NULL_KEY);
    (void)cf_builder_text(b, "name", "n", 0u);
    (void)cf_builder_int(b, "server.limit", 5, 0, 100, 0u);
    (void)cf_builder_text(b, "server.tls.cert", NULL, 0u);
    return b;
}

static cf_config* load(cf_builder* b, const char* base, const char* over,
                       cf_error* err) {
    static const char low[]  = "nullable_base.json";
    static const char high[] = "nullable_over.json";

    check(spill(low, base) && spill(high, (over != NULL) ? over : "{}"), "two files");
    (void)cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    (void)cf_builder_file(b, "base", CF_RANK_SYS_FILE, low, NULL, 0u);
    (void)cf_builder_file(b, "over", CF_RANK_USER_FILE, high, NULL, 0u);
    return cf_builder_create(b, err);
}

static void refused(cf_builder* b, const char* doc, const char* why, const char* what) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load(b, "{}", doc, &err);

    check(c == NULL, what);
    has(err.message, why, what);
    cf_config_free(c);
}

static void test_absent(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = load(
        contract(), "{\"port\": null, \"host\": null, \"server\": null}", NULL, &err);
    char told[1024];

    check(c != NULL, "nulls where they may be are read");
    if (c == NULL) {
        return;
    }
    check(cf_get_int(c, "port", 0) == 8080, "the default counts");
    check(!cf_has(c, "host"), "a key without one has no value");
    check(!cf_has(c, "server"), "nor is a table a key");
    check(cf_get_int(c, "server.limit", 0) == 5, "a table's keys have their defaults");
    (void)cf_explain(c, "port", told, sizeof told);
    has(told, "null", "explain tells the null");
    cf_config_free(c);
}

static void test_below(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c =
        load(contract(),
             "{\"port\": 90, \"host\": \"h\", \"server\": {\"limit\": 7, "
             "\"tls\": {\"cert\": \"c\"}}}",
             "{\"port\": null, \"host\": null, \"server\": {\"tls\": null}}", &err);

    check(c != NULL, "nulls over values are read");
    if (c != NULL) {
        check(cf_get_int(c, "port", 0) == 90, "the source below counts");
        check_text(cf_get_text(c, "host", ""), "h", "for a text too");
        check_text(cf_get_text(c, "server.tls.cert", ""), "c", "and for a table");
    }
    cf_config_free(c);
}

static void test_refused(void) {
    refused(contract(), "{\"name\": null}", "null where text was declared",
            "a key that may not be null");
    refused(contract(), "{\"nothing\": null}", "unknown key", "a key nobody knows");
    refused(contract(), "{\"serve\": null}", "unknown key", "nor a table");
}

static void test_required(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    (void)cf_builder_text(b, "token", NULL, CF_REQUIRED | NULL_KEY);
    c = load(b, "{\"token\": null}", NULL, &err);
    check((c != NULL) && !cf_has(c, "token"), "a null is what a required key asks");
    cf_config_free(c);

    b = cf_build(NULL);
    (void)cf_builder_text(b, "token", NULL, CF_REQUIRED | NULL_KEY);
    refused(b, "{}", "is required and has no value", "and nothing is not");
}

#if CF_WITH_SCHEMA
/* A long literal is no C89: two texts, put together by by_schema(). */
static const char k_parts[] =
    "{\"required\":[\"level\",\"tags\",\"peers\"],\"$defs\":{"
    "\"n\":{\"type\":\"integer\"},\"t\":{\"type\":[\"string\",\"null\"]},"
    "\"l\":{\"type\":\"string\",\"enum\":[\"a\",\"b\"]},"
    "\"p\":{\"required\":[\"host\"],\"properties\":{\"host\":{\"$ref\":\"#/$defs/"
    "t\"}}}},";
static const char k_keys[] =
    "\"properties\":{\"level\":{\"anyOf\":[{\"$ref\":\"#/$defs/"
    "l\"},{\"type\":\"null\"}]},"
    "\"tags\":{\"type\":[\"array\",\"null\"],\"items\":{\"$ref\":\"#/$defs/n\"}},"
    "\"plain\":{\"type\":\"array\",\"items\":{\"$ref\":\"#/$defs/n\"}},"
    "\"peers\":{\"type\":[\"array\",\"null\"],\"items\":{\"$ref\":\"#/$defs/p\"}},"
    "\"users\":{\"type\":\"object\",\"additionalProperties\":{\"properties\":{"
    "\"id\":{\"$ref\":\"#/$defs/n\"}}}}}}";

static cf_builder* by_schema(void) {
    cf_builder* b = cf_build(NULL);
    char        text[1024];

    (void)cf_fmt(text, sizeof text, "%s%s", k_parts, k_keys);
    check(cf_builder_schema(b, text, strlen(text), "s.json"), "the schema is read");
    return b;
}

static void test_schema(void) {
    static const char* const all = "{\"level\": null, \"tags\": null, \"peers\": null}";
    cf_error                 err = CF_ERROR_INIT;
    cf_config*               c   = load(by_schema(), all, NULL, &err);
    char*                    text = NULL;
    size_t                   n    = 0u;

    check(c != NULL, "every key that may be null is");
    if (c != NULL) {
        check(!cf_has(c, "level") && !cf_has(c, "tags.count") &&
                  !cf_has(c, "peers.count"),
              "and has no value");
        n    = cf_schema(c, NULL, NULL, 0u);
        text = (char*)malloc(n + 1u);
    }
    if ((text != NULL) && (cf_has_feature("report") != CF_FALSE)) {
        (void)cf_schema(c, NULL, text, n + 1u);
        has(text, "\"level\": { \"type\": [\"string\", \"null\"]", "a value's schema");
        has(text, "\"tags\": { \"type\": [\"array\", \"null\"]", "a list's");
        has(text, "\"peers\": { \"type\": [\"array\", \"null\"]", "a list of tables'");
        has(text, "\"host\": { \"type\": [\"string\", \"null\"]", "a member's");
        has(text, "\"plain\": { \"type\": \"array\"", "and one that may not");
    }
    free(text);
    cf_config_free(c);

    c = load(by_schema(),
             "{\"level\": \"a\", \"tags\": [1, 2], \"peers\": [{\"host\": null}, "
             "{\"host\": \"h\"}], \"users\": {\"u\": null}}",
             "{\"tags\": null, \"peers\": null, \"users\": null}", &err);
    check(c != NULL, "a null over lists is read");
    if (c != NULL) {
        check(cf_get_int(c, "tags.count", 0) == 2, "the list below counts");
        check(cf_get_int(c, "peers.count", 0) == 2, "and that of tables");
        check(!cf_has(c, "peers.0.host"), "a member that is required may be null");
        check_text(cf_get_text(c, "peers.1.host", ""), "h", "or have a value");
    }
    cf_config_free(c);
}

static void test_schema_refused(void) {
    static const char* const rest = "\"tags\": null, \"peers\": null";
    char                     doc[256];

    refused(by_schema(), "{\"level\": null, \"tags\": null}",
            "'peers.count' is required and has no value", "a list that is not said");
    refused(by_schema(), "{\"level\": null, \"tags\": [1, null], \"peers\": null}",
            "null where int", "a null in a list");
    refused(by_schema(), "{\"level\": null, \"tags\": null, \"peers\": [null]}",
            "unknown key 'peers.0'", "nor in one of tables");
    (void)cf_fmt(doc, sizeof doc, "{\"level\": null, %s, \"plain\": null}", rest);
    refused(by_schema(), doc, "declared list", "a list that may not be null");
}

/* A table that may be null asks for its keys when it is there. */
static void test_table(void) {
    static const char schema[] =
        "{\"type\": \"object\", \"required\": [\"db\"], \"properties\": {\n"
        " \"db\": {\"type\": [\"object\", \"null\"], \"required\": [\"host\", "
        "\"user\"],\n"
        "  \"properties\": {\"host\": {\"type\": \"string\"}, \"user\": {\"type\": "
        "[\"string\", \"null\"]}, \"port\": {\"type\": \"integer\"}}}}}\n";
    static const char* const good[] = {"{\"db\": null}", "{\"db\": {\"host\": \"h\"}}",
                                       "{\"db\": {\"host\": \"h\", \"user\": null}}"};
    cf_error                 err    = CF_ERROR_INIT;
    size_t                   i;

    for (i = 0u; i <= (sizeof good / sizeof good[0]); ++i) {
        cf_builder* b = cf_build(NULL);

        check(cf_builder_schema(b, schema, sizeof schema - 1u, "s.json"),
              "the schema is read");
        if (i < (sizeof good / sizeof good[0])) {
            cf_config* c = load(b, "{}", good[i], &err);

            check(c != NULL, good[i]);
            cf_config_free(c);
        } else {
            refused(b, "{\"db\": {\"port\": 1}}", "db.host",
                    "a table asks for its keys");
        }
    }
}
#endif
#endif

int main(void) {
#if CF_WITH_JSON
    test_absent();
    test_below();
    test_refused();
    test_required();
#if CF_WITH_SCHEMA
    test_schema();
    test_schema_refused();
    test_table();
#endif
#endif
    return cf_test_done();
}
