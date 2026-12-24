/*
 * test_members.c - a contract for the tables of a list (D-270): a definition
 * of "upstream.*.host" is of that member in every element, with its type, its
 * range, its default and whether it is required.
 */

#include <configforge/configforge.h>

#include <stddef.h>
#include <string.h>

#include "cf_test.h"

static void member(cf_builder* b, cf_type type, const char* key, unsigned flags,
                   const char* dflt) {
    cf_def d;

    cf_def_init(&d, type, key);
    d.flags = flags;
    if (type == CF_TYPE_INT) {
        d.has_range = CF_TRUE;
        d.imin      = 1;
        d.imax      = 65535;
    }
    if (dflt != NULL) {
        d.has_default = CF_TRUE;
        if (type == CF_TYPE_INT) {
            cf_value_int(&d.default_value, 80);
        } else {
            cf_value_text(&d.default_value, dflt, strlen(dflt));
        }
    }
    cf_builder_define(b, &d);
}

static cf_builder* contract(void) {
    cf_builder* b = cf_build(NULL);

    member(b, CF_TYPE_TEXT, "upstream.*.host", CF_REQUIRED, NULL);
    member(b, CF_TYPE_INT, "upstream.*.port", 0, "80");
    member(b, CF_TYPE_TEXT, "upstream.*.tls.key", CF_SENSITIVE, NULL);
    member(b, CF_TYPE_INT, "upstream.*.path.*.max", 0, "80");
    member(b, CF_TYPE_TEXT, "upstream.*.path.*.name", 0, NULL);
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    return b;
}

#define N(a) (sizeof(a) / sizeof((a)[0]))

static cf_config* from(const cf_pair* low, size_t nlow, const cf_pair* high,
                       size_t nhigh, cf_error* err) {
    cf_builder* b = contract();

    cf_builder_memory(b, "low", CF_RANK_USER_FILE, low, nlow);
    if (high != NULL) {
        cf_builder_memory(b, "high", CF_RANK_ENV, high, nhigh);
    }
    return cf_builder_create(b, err);
}

static void refused(const cf_pair* v, size_t n, int code, const char* key,
                    const char* words) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = from(v, n, NULL, 0, &err);

    check(c == NULL && err.code == code, words);
    check(strcmp(err.key, key) == 0, key);
    has(err.message, words, words);
    cf_config_free(c);
    cf_error_clear(&err);
}

static const cf_pair two[] = {
    {"upstream.0.host", "a"},         {"upstream.0.port", "8080"},
    {"upstream.1.host", "b"},         {"upstream.1.path.0.name", "/"},
    {"upstream.1.path.1.name", "/x"}, {"upstream.1.path.1.max", "7"},
    {"upstream.1.path.count", "2"},   {"upstream.count", "2"}};

static void test_read(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = from(two, N(two), NULL, 0, &err);
    char       why[1024];

    check(c != NULL, "two tables, one with a list of its own");
    if (c == NULL) {
        cf_error_clear(&err);
        return;
    }
    check(cf_get_int(c, "upstream.0.port", 0) == 8080, "a member is of its type");
    check(cf_get_int(c, "upstream.1.port", 0) == 80, "one that is left out");
    check(cf_get_int(c, "upstream.1.path.0.max", 0) == 80, "one in a list in a table");
    check(cf_get_int(c, "upstream.1.path.1.max", 0) == 7, "and one that is there");
    check(!cf_has(c, "upstream.0.path.0.max"), "no element is made");
    check(!cf_has(c, "upstream.2.port"), "none past the end");
    cf_explain(c, "upstream.1.port", why, sizeof why);
    has(why, "default", "explain() says that it is the default");
    cf_config_free(c);

    c = from(two, 0, NULL, 0, &err);
    check(c != NULL && !cf_has(c, "upstream.count"), "a list nobody gives is no error");
    cf_config_free(c);
}

static void test_refused(void) {
    static const cf_pair port[] = {{"upstream.0.host", "a"},
                                   {"upstream.1.host", "b"},
                                   {"upstream.1.port", "99999"},
                                   {"upstream.count", "2"}};
    static const cf_pair none[] = {
        {"upstream.0.host", "a"}, {"upstream.1.port", "9"}, {"upstream.count", "2"}};
    static const cf_pair typo[]  = {{"upstream.0.hots", "a"}, {"upstream.count", "1"}};
    static const cf_pair bare[]  = {{"upstream.0.host", "a"}};
    static const cf_pair many[]  = {{"upstream.0.host", "a"},
                                    {"upstream.count", "9223372036854775807"}};
    static const cf_pair below[] = {{"upstream.0.host", "a"}, {"upstream.count", "-1"}};
    static const cf_pair path[]  = {{"upstream.0.host", "a"},
                                    {"upstream.0.path.0.max", "x"},
                                    {"upstream.0.path.count", "1"},
                                    {"upstream.count", "1"}};
    static const cf_pair lead[]  = {{"upstream.00.host", "a"}, {"upstream.count", "1"}};

    refused(port, N(port), CF_E_VALIDATE, "upstream.1.port",
            "upstream.1.port: 99999 is outside 1..65535");
    refused(none, N(none), CF_E_REQUIRED, "upstream.1.host",
            "'upstream.1.host' is required");
    refused(typo, N(typo), CF_E_KEY, "upstream.0.hots",
            "did you mean 'upstream.*.host'?");
    refused(bare, N(bare), CF_E_VALIDATE, "upstream.count",
            "'upstream.count' has no value");
    refused(many, N(many), CF_E_VALIDATE, "upstream.count", "and 1 elements have");
    refused(below, N(below), CF_E_VALIDATE, "upstream.count", "-1 is outside 0..");
    refused(path, N(path), CF_E_VALIDATE, "upstream.0.path.0.max", "not a valid int");
    refused(lead, N(lead), CF_E_KEY, "upstream.00.host", "unknown key");
}

/* A list is of the source that has its length; one above it changes members. */
static void test_layers(void) {
    static const cf_pair one[]   = {{"upstream.0.host", "c"}, {"upstream.count", "1"}};
    static const cf_pair patch[] = {{"upstream.1.port", "9"}};
    cf_error             err     = CF_ERROR_INIT;
    cf_config*           c       = from(two, N(two), one, N(one), &err);
    cf_config*           d;
    char                 why[1024];

    check(c != NULL && cf_get_int(c, "upstream.0.port", 0) == 80,
          "the port of another list's table is not mixed in");
    check(c != NULL && !cf_has(c, "upstream.1.host"), "nor is its second table");
    cf_explain(c, "upstream.0.port", why, sizeof why);
    has(why, "of a list that a source above it replaces", "explain() says why");
    cf_config_free(c);

    c = from(two, N(two), patch, N(patch), &err);
    check(c != NULL && cf_get_int(c, "upstream.1.port", 0) == 9 &&
              strcmp(cf_get_text(c, "upstream.1.host", ""), "b") == 0,
          "one member is changed from above");
    d = cf_derive(c, "again", patch, N(patch), &err);
    check(d != NULL && cf_get_int(d, "upstream.0.port", 0) == 8080 &&
              cf_get_int(d, "upstream.1.path.0.max", 0) == 80,
          "a derived configuration has the same lists");
    check(d != NULL && cf_fingerprint(d) == cf_fingerprint(c), "and nothing else");
    cf_config_free(d);
    d = cf_derive(c, "less", one, N(one), &err);
    check(d != NULL && cf_get_int(d, "upstream.count", 0) == 1 &&
              cf_get_int(d, "upstream.0.port", 0) == 80 &&
              !cf_has(d, "upstream.1.port"),
          "or a shorter one, whole");
    cf_config_free(d);
    cf_config_free(c);
    cf_error_clear(&err);
}

static void test_secret(void) {
    static const cf_pair v[] = {{"upstream.0.host", "a"},
                                {"upstream.0.tls.key", "hush"},
                                {"upstream.count", "1"}};
    cf_error             err = CF_ERROR_INIT;
    cf_config*           c   = from(v, N(v), NULL, 0, &err);
    char                 why[1024];

    check(c != NULL, "a secret in a table");
    cf_explain(c, "upstream.0.tls.key", why, sizeof why);
    check(strstr(why, "hush") == NULL, "explain() does not show it");
    cf_config_free(c);
}

static void refuse_def(cf_type type, const char* key, void (*more)(cf_def* d),
                       const char* words) {
    cf_def      d;
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    cf_def_init(&d, type, key);
    if (more != NULL) {
        more(&d);
    }
    cf_builder_define(b, &d);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_DEFINITION, key);
    has(err.message, words, key);
    cf_config_free(c);
    cf_error_clear(&err);
}

static void as_list(cf_def* d) {
    d->list_mode = CF_LIST_REPLACE;
}

static void as_old(cf_def* d) {
    d->flags       = CF_DEPRECATED;
    d->replaced_by = "b";
}

#if CF_WITH_JSON && CF_WITH_SCHEMA
/* The contract as a schema and back, and a list of tables from a document. */
static void test_schema(void) {
    static const char schema[] =
        "{\"type\":\"object\",\"properties\":{\"up\":{\"type\":\"array\","
        "\"description\":\"The servers.\",\"items\":{\"type\":\"object\","
        "\"required\":[\"host\"],\"additionalProperties\":true,\"properties\":{"
        "\"host\":{\"type\":\"string\"},"
        "\"port\":{\"type\":\"integer\",\"default\":80,\"minimum\":1},"
        "\"in\":{\"type\":\"array\",\"items\":{\"properties\":{"
        "\"a\":{\"type\":\"boolean\",\"default\":true}}}}}}},"
        "\"any\":{\"type\":\"array\",\"items\":{\"type\":\"object\","
        "\"additionalProperties\":true}},"
        "\"b\":{\"type\":\"integer\"}}}";
    static const char good[] =
        "{\"up\":[{\"host\":\"x\",\"in\":[{\"a\":false},{\"z\":1}]},"
        "{\"host\":\"y\",\"port\":2,\"more\":3}],\"b\":4,\"any\":[{\"q\":1}]}";
    static char text[2][2048];
    cf_error    err = CF_ERROR_INIT;
    size_t      k;

    for (k = 0; k < 2u; ++k) {
        const char* from_ = (k == 0u) ? schema : text[0];
        cf_builder* b     = cf_build(NULL);
        cf_config*  c;

        cf_builder_schema(b, from_, strlen(from_), "s.json");
        cf_builder_unknown(b, CF_UNKNOWN_REJECT);
        cf_builder_document(b, "doc", CF_RANK_USER_FILE, good, strlen(good), "json", 0);
        c = cf_builder_create(b, &err);
        check(c != NULL && cf_get_int(c, "up.0.port", 0) == 80 &&
                  cf_get_int(c, "up.1.port", 0) == 2,
              "tables from a document, with their defaults");
        check(c != NULL && !cf_get_bool(c, "up.0.in.0.a", 1) &&
                  cf_get_bool(c, "up.0.in.1.a", 0),
              "and tables in them");
        check(c != NULL && cf_get_int(c, "up.1.more", 0) == 3,
              "a member that an open table has of its own");
        check(c != NULL && cf_schema_write(cf_defs(c), NULL, CF_TRUE, text[k],
                                           sizeof text[k], &err) < sizeof text[k],
              "the contract as a schema");
        cf_config_free(c);
        cf_error_clear(&err);
    }
    has(text[0], "\"up\": { \"type\": \"array\", \"items\": {", "a list of tables");
    check(strcmp(text[0], text[1]) == 0, "which reads back as it was written");
}
#endif

static void test_definitions(void) {
    static const char* const wrong[]  = {"*",       "*.a",    "a.*",   "a.b*.c",
                                         "a.0.*.b", "a..*.b", "a.*.B", "a.**.b"};
    static const char* const ports[]  = {"up.*.b"};
    static const char* const beside[] = {"u.v", "u.v.x", "u.v.count", "u.vx", "u"};
    cf_config*               c;
    cf_builder*              b;
    cf_error                 err = CF_ERROR_INIT;
    size_t                   i;

    for (i = 0; i < N(wrong); ++i) {
        refuse_def(CF_TYPE_INT, wrong[i], NULL, "'*' stands for the index");
    }
    refuse_def(CF_TYPE_INT, "a.*.b", as_list, "one value, not a list");
    refuse_def(CF_TYPE_INT, "a.*.b", as_old, "no other name");

    for (i = 0; i < N(beside); ++i) {
        size_t k;

        for (k = 0; k < 2u; ++k) { /* in either order */
            b = cf_build(NULL);
            member(b, CF_TYPE_INT, (k == 0) ? "u.v.*.w" : beside[i], 0, NULL);
            member(b, CF_TYPE_INT, (k == 0) ? beside[i] : "u.v.*.w", 0, NULL);
            c = cf_builder_create(b, &err);
            check((c == NULL) == (i < 3u), beside[i]);
            cf_config_free(c);
            cf_error_clear(&err);
        }
    }

    b = contract();
    member(b, CF_TYPE_TEXT, "upstream.*.host", 0, NULL);
    check(cf_builder_create(b, &err) == NULL, "a member defined twice");
    has(err.message, "defined twice", "is said to be");
    cf_error_clear(&err);

    b = cf_build(NULL);
    member(b, CF_TYPE_INT, "up.*.a", 0, NULL);
    member(b, CF_TYPE_INT, "up.*.b", 0, NULL);
    cf_builder_relation(b, CF_REL_REQUIRES, "up.*.a", ports, 1, NULL, NULL);
    check(cf_builder_create(b, &err) == NULL, "a relation is not of members");
    cf_error_clear(&err);
}

int main(void) {
    test_read();
    test_refused();
    test_layers();
    test_secret();
    test_definitions();
#if CF_WITH_JSON && CF_WITH_SCHEMA
    test_schema();
#endif
    return cf_test_done();
}
