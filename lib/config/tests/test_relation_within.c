/*
 * test_relation_within.c - relations of the keys of one table of a list or a map
 * (D-305): "peers.*.key" requires "peers.*.cert" of the same peer, through the call
 * and through a schema, and a table in there that may be null. C89.
 */

#include "configforge/configforge.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_text.h"

#include "cf_test.h"

#include <string.h>

#if CF_WITH_MEMBERS

static cf_error err = CF_ERROR_INIT;

static cf_builder* contract(void) {
    cf_builder* b = cf_build(NULL);

    (void)cf_builder_text(b, "peers.*.cert", NULL, 0u);
    (void)cf_builder_text(b, "peers.*.key", NULL, 0u);
    (void)cf_builder_int(b, "peers.*.low", 1, 0, 9, 0u);
    (void)cf_builder_int(b, "peers.*.high", 5, 0, 9, 0u);
    (void)cf_builder_text(b, "peers.*.url", NULL, 0u);
    (void)cf_builder_text(b, "zone.<name>.host", NULL, 0u);
    (void)cf_builder_text(b, "zone.<name>.port", NULL, 0u);
    (void)cf_builder_text(b, "zone.<name>.tag.*.a", NULL, 0u);
    (void)cf_builder_text(b, "zone.<name>.tag.*.b", NULL, 0u);
    (void)cf_builder_text(b, "top", NULL, 0u);
    return b;
}

static void relate(cf_builder* b, cf_relation kind, const char* key, const char* other,
                   const char* value) {
    const char* others[1];

    others[0] = other;
    check(cf_builder_relation(b, kind, key, others, 1u, value, &err), err.message);
}

/* The pairs hold, or are refused with a message that has `why`. */
static void run(cf_builder* b, const cf_pair* pairs, size_t n, const char* why) {
    cf_config* c;

    (void)cf_builder_memory(b, "memory", CF_RANK_ENV, pairs, n);
    cf_error_clear(&err);
    c = cf_builder_create(b, &err);
    if (why == NULL) {
        check(c != NULL, (c != NULL) ? "it holds" : err.message);
    } else {
        check(c == NULL, why);
        check_text(err.message, why, "the message");
    }
    cf_config_free(c);
    cf_error_clear(&err);
}

static void test_requires(void) {
    static const cf_pair good[] = {{"peers.count", "3"},
                                   {"peers.0.key", "k"},
                                   {"peers.0.cert", "c"},
                                   {"peers.1.cert", "c"}};
    static const cf_pair bad[]  = {
        {"peers.count", "2"}, {"peers.0.cert", "c"}, {"peers.1.key", "k"}};
    cf_builder* b = contract();

    relate(b, CF_REL_REQUIRES, "peers.*.key", "peers.*.cert", NULL);
    run(b, good, 4u, NULL);
    b = contract();
    relate(b, CF_REL_REQUIRES, "peers.*.key", "peers.*.cert", NULL);
    run(b, bad, 3u,
        "'peers.1.key' (memory) requires 'peers.1.cert', which no source sets");
}

static void test_others(void) {
    static const cf_pair low[]  = {{"peers.count", "2"}, {"peers.1.low", "6"}};
    static const cf_pair none[] = {{"peers.count", "2"}, {"peers.0.url", "u"}};
    static const cf_pair both[] = {
        {"peers.count", "1"}, {"peers.0.url", "u"}, {"peers.0.cert", "c"}};
    static const cf_pair same[] = {{"peers.count", "1"}, {"peers.0.url", "tls"}};
    cf_builder*          b      = contract();

    relate(b, CF_REL_AT_LEAST, "peers.*.high", "peers.*.low", NULL);
    run(b, low, 2u,
        "'peers.1.high' (its default) must be at least 'peers.1.low' (memory)");
    b = contract();
    relate(b, CF_REL_ONE_OF, "peers.*.url", "peers.*.cert", NULL);
    run(b, none, 2u,
        "exactly one of 'peers.1.url', 'peers.1.cert' must be set; none is");
    b = contract();
    relate(b, CF_REL_AT_MOST_ONE, "peers.*.url", "peers.*.cert", NULL);
    run(b, both, 3u,
        "at most one of 'peers.0.url', 'peers.0.cert' may be set; both are (memory, "
        "memory)");
    b = contract();
    relate(b, CF_REL_AT_MOST_ONE, "peers.*.url", "peers.*.cert", NULL);
    run(b, none, 2u, NULL);
    b = contract();
    relate(b, CF_REL_IF_EQUALS, "peers.*.url", "peers.*.cert", "tls");
    run(b, same, 2u,
        "'peers.0.url' (memory) has a value that requires 'peers.0.cert', which no "
        "source sets");
}

static void test_maps(void) {
    static const cf_pair good[] = {
        {"zone.a.host", "h"}, {"zone.a.port", "1"}, {"zone.b.port", "1"}};
    static const cf_pair bad[]  = {{"zone.a.port", "1"}, {"zone.b.host", "h"}};
    static const cf_pair deep[] = {
        {"zone.a.tag.count", "2"}, {"zone.a.tag.0.b", "1"}, {"zone.a.tag.1.a", "1"}};
    int i;

    for (i = 0; i < 3; ++i) {
        cf_builder* b = contract();

        relate(b, CF_REL_REQUIRES, "zone.<name>.host", "zone.<name>.port", NULL);
        relate(b, CF_REL_REQUIRES, "zone.<name>.tag.*.a", "zone.<name>.tag.*.b", NULL);
        if (i == 0) {
            run(b, good, 3u, NULL);
        } else if (i == 1) {
            run(b, bad, 2u,
                "'zone.b.host' (memory) requires 'zone.b.port', which no source sets");
        } else {
            run(b, deep, 3u,
                "'zone.a.tag.1.a' (memory) requires 'zone.a.tag.1.b', which no source "
                "sets");
        }
    }
}

static void test_refused(void) {
    static const char* const others[] = {"top", "zone.<name>.host",
                                         "zone.<name>.tag.*.a", "peers.*.none"};
    size_t                   i;

    for (i = 0u; i < (sizeof others / sizeof others[0]); ++i) {
        cf_builder* b = contract();

        check(!cf_builder_relation(b, CF_REL_REQUIRES, "peers.*.key", &others[i], 1u,
                                   NULL, &err),
              others[i]);
        has(err.message, (i < 3u) ? "are not in one table" : "no key of the contract",
            others[i]);
        cf_error_clear(&err);
        cf_builder_abort(b);
    }
}

/* Every element that breaks one is told. */
static void test_all(void) {
    static const cf_pair bad[] = {
        {"peers.count", "2"}, {"peers.0.key", "k"}, {"peers.1.key", "k"}};
    static const char* cert[] = {"peers.*.cert"};
    cf_builder*        b      = contract();
    cf_config*         c;
    cf_config*         d;

    (void)cf_builder_memory(b, "memory", CF_RANK_ENV, bad, 1u);
    check(cf_builder_relation(b, CF_REL_REQUIRES, "peers.*.key", cert, 1u, NULL, &err),
          err.message);
    c = cf_builder_create(b, &err);
    check(c != NULL, err.message);
    d = cf_derive(c, "more", bad, 3u, &err);
    check(d == NULL, "a derived configuration has the relation");
    has(err.message, "'peers.0.key' (more) requires", "and says the table");
    cf_error_clear(&err);
    cf_config_free(d);
    cf_config_free(c);
}

#if CF_WITH_SCHEMA && CF_WITH_JSON
static cf_config* by_schema(const char* schema, const char* doc) {
    cf_builder* b = cf_build(NULL);

    check(cf_builder_schema(b, schema, strlen(schema), "s.json"), "a schema");
    check(spill("within.json", doc), "a file");
    (void)cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    (void)cf_builder_file(b, "f", CF_RANK_USER_FILE, "within.json", NULL, 0u);
    cf_error_clear(&err);
    return cf_builder_create(b, &err);
}

static void refused(const char* schema, const char* doc, const char* why) {
    cf_config* c = by_schema(schema, doc);

    check(c == NULL, doc);
    has(err.message, why, doc);
    cf_config_free(c);
    cf_error_clear(&err);
}

/* A table that may be null in a list's table and under a name. */
static void test_schema(void) {
    static const char schema[] =
        "{\"$defs\":{\"tls\":{\"required\":[\"cert\",\"key\"],\"properties\":{"
        "\"cert\":{\"type\":\"string\"},\"key\":{\"type\":\"string\"},"
        "\"n\":{\"type\":\"integer\"}}},"
        "\"p\":{\"properties\":{\"tls\":{\"anyOf\":[{\"$ref\":\"#/$defs/tls\"},"
        "{\"type\":\"null\"}]}}}},\"properties\":{"
        "\"peers\":{\"type\":\"array\",\"items\":{\"$ref\":\"#/$defs/p\"}},"
        "\"zone\":{\"type\":\"object\",\"additionalProperties\":{\"$ref\":"
        "\"#/$defs/p\"}}}}";
    static const char* const good =
        "{\"peers\": [{\"tls\": null}, {}, {\"tls\": {\"cert\": \"c\", \"key\": "
        "\"k\"}}], \"zone\": {\"a\": {\"tls\": null}, \"b\": {\"tls\": {\"cert\": "
        "\"c\", \"key\": \"k\"}}}}";
    cf_config* c = by_schema(schema, good);

    check(c != NULL, (c != NULL) ? "tables that are null" : err.message);
#if CF_WITH_REPORT
    if (c != NULL) {
        static char text[8192];
        static char again[8192];
        cf_config*  d;

        (void)cf_schema(c, NULL, text, sizeof text);
        d = by_schema(text, good);
        check(d != NULL, (d != NULL) ? "what is written is read" : err.message);
        (void)cf_schema(d, NULL, again, sizeof again);
        check_text(again, text, "and written so again");
        cf_config_free(d);
        refused(text, "{\"peers\": [{\"tls\": {\"n\": 1}}]}",
                "'peers.0.tls.n' (within.json:1:26) requires 'peers.0.tls.cert'");
    }
#endif
    cf_config_free(c);
    refused(schema, "{\"peers\": [{}, {\"tls\": {\"n\": 1}}]}", "'peers.1.tls.cert'");
    refused(schema, "{\"zone\": {\"b\": {\"tls\": {\"key\": \"k\"}}}}",
            "'zone.b.tls.key' (within.json:1:32) requires 'zone.b.tls.cert'");
}

/* What a schema's own words say in the items of a list. */
static void test_words(void) {
    static const char schema[] =
        "{\"properties\":{\"l\":{\"type\":\"array\",\"items\":{\"properties\":{"
        "\"a\":{\"type\":\"integer\"},\"b\":{\"type\":\"integer\"},"
        "\"c\":{\"type\":\"string\"},\"d\":{\"type\":\"string\"}},"
        "\"dependentRequired\":{\"a\":[\"b\"]},"
        "\"oneOf\":[{\"required\":[\"c\"]},{\"required\":[\"d\"]}],"
        "\"x-configforge-atleast\":{\"key\":\"b\",\"other\":\"a\"}}}}}";
    cf_config* c = by_schema(schema, "{\"l\": [{\"a\": 1, \"b\": 2, \"c\": \"\"}]}");

    check(c != NULL, (c != NULL) ? "it holds" : err.message);
    cf_config_free(c);
    refused(schema, "{\"l\": [{\"a\": 1, \"c\": \"\"}]}", "requires 'l.0.b'");
    refused(schema, "{\"l\": [{}]}", "exactly one of 'l.0.c', 'l.0.d'");
    refused(schema, "{\"l\": [{\"a\": 3, \"b\": 2, \"c\": \"\"}]}", "at least 'l.0.a'");
}

#if CF_WITH_PATTERN
static void test_pattern(void) {
    static const char schema[] =
        "{\"properties\":{\"l\":{\"type\":\"array\",\"items\":{\"properties\":{"
        "\"a\":{\"type\":\"string\",\"pattern\":\"^[a-z]+$\"}}}},"
        "\"labels\":{\"type\":\"object\",\"additionalProperties\":{\"type\":"
        "\"string\",\"pattern\":\"^v[0-9]$\"}}}}";
    cf_config* c =
        by_schema(schema, "{\"l\": [{\"a\": \"x\"}, {}], \"labels\": {\"q\": \"v1\"}}");

    check(c != NULL, (c != NULL) ? "it matches" : err.message);
    cf_config_free(c);
    refused(schema, "{\"l\": [{}, {\"a\": \"1\"}]}", "'l.1.a' (");
    refused(schema, "{\"labels\": {\"p\": \"v1\", \"q\": \"w\"}}", "'labels.q' (");
}
#endif
#endif
#endif

int main(void) {
#if CF_WITH_MEMBERS
    test_requires();
    test_others();
    test_maps();
    test_refused();
    test_all();
#if CF_WITH_SCHEMA && CF_WITH_JSON
    test_schema();
    test_words();
#if CF_WITH_PATTERN
    test_pattern();
#endif
#endif
#endif
    return cf_test_done();
}
