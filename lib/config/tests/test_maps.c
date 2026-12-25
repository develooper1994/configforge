/*
 * test_maps.c - a contract for tables whose names the user picks (D-290): a
 * definition of "server.<name>.host" is of that member under every name that a
 * source gives, with its type, its range, its default and whether it is required.
 */

#include <configforge/cf_alloc.h>
#include <configforge/cf_define.h>
#include <configforge/configforge.h>

#include <stddef.h>
#include <string.h>

#include "cf_test.h"

#define N(a) (sizeof(a) / sizeof((a)[0]))

static void define(cf_builder* b, cf_type type, const char* key, unsigned flags,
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

static void define_list(cf_builder* b, const char* key) {
    cf_def d;

    cf_def_init(&d, CF_TYPE_TEXT, key);
    d.list_mode      = CF_LIST_REPLACE;
    d.list_separator = ',';
    cf_builder_define(b, &d);
}

static cf_builder* contract(void) {
    cf_builder* b = cf_build(NULL);

    define(b, CF_TYPE_TEXT, "server.<name>.host", CF_REQUIRED, NULL);
    define(b, CF_TYPE_INT, "server.<name>.port", 0, "80");
    define(b, CF_TYPE_TEXT, "server.<name>.tls.key", CF_SENSITIVE, NULL);
    define(b, CF_TYPE_INT, "server.<name>.up.*.weight", 0, "80");
    define(b, CF_TYPE_TEXT, "server.<name>.up.*.at", 0, NULL);
    define_list(b, "server.<name>.tags");
    define(b, CF_TYPE_INT, "labels.<label>", 0, NULL);
    define(b, CF_TYPE_INT, "pool.*.limit.<user>.max", 0, "80");
    define(b, CF_TYPE_TEXT, "pool.*.limit.<user>.why", 0, NULL);
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    return b;
}

static cf_config* from(const cf_pair* low, size_t nlow, const cf_pair* high,
                       size_t nhigh, cf_error* err) {
    cf_builder* b = contract();

    cf_builder_memory(b, "low", CF_RANK_USER_FILE, low, nlow);
    if (high != NULL) {
        cf_builder_memory(b, "high", CF_RANK_ENV, high, nhigh);
    }
    return cf_builder_create(b, err);
}

/* What is made of the contract and the pairs; the reason when nothing is. */
static cf_config* made(cf_builder* b) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = cf_builder_create(b, &err);

    check(c != NULL, err.message);
    cf_error_clear(&err);
    return c;
}

static void refused(const cf_pair* v, size_t n, int code, const char* key,
                    const char* words) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = from(v, n, NULL, 0, &err);

    check(c == NULL && err.code == code, words);
    check_text(err.key, key, "of the key that it is");
    has(err.message, words, words);
    cf_config_free(c);
    cf_error_clear(&err);
}

static void test_read(void) {
    static const cf_pair low[]  = {{"server.alpha.host", "a"},
                                   {"server.alpha.tags.0", "x"},
                                   {"server.alpha.tags.count", "1"},
                                   {"server.beta.host", "b"},
                                   {"server.beta.port", "8080"},
                                   {"server.beta.up.0.at", "u"},
                                   {"server.beta.up.count", "1"},
                                   {"server.0.host", "zero"},
                                   {"server.count.host", "counted"},
                                   {"labels.count", "7"},
                                   {"labels.0", "8"}};
    static const cf_pair high[] = {{"server.alpha.port", "9"},
                                   {"server.gamma.host", "g"}};
    cf_error             err    = CF_ERROR_INIT;
    cf_config*           c      = from(low, N(low), high, N(high), &err);
    const cf_def*        d;
    char                 why[1024];

    check(c != NULL, err.message);
    if (c == NULL) {
        cf_error_clear(&err);
        return;
    }
    check_text(cf_get_text(c, "server.alpha.host", ""), "a", "from the one below");
    check(cf_get_int(c, "server.alpha.port", 0) == 9, "and from the one above");
    check(cf_get_int(c, "server.beta.port", 0) == 8080, "of its type");
    check(cf_get_int(c, "server.gamma.port", 0) == 80, "a name of the one above");
    check(cf_get_int(c, "server.0.port", 0) == 80, "a number is a name");
    check(cf_get_int(c, "server.count.port", 0) == 80, "and so is count");
    check(cf_get_int(c, "server.beta.up.0.weight", 0) == 80, "a list in a table");
    check(cf_array_count(c, "server.alpha.tags") == 1, "a list of values in one");
    check(cf_get_int(c, "labels.count", 0) == 7 && cf_get_int(c, "labels.0", 0) == 8,
          "a value of each name");
    check(!cf_has(c, "server.delta.port") && !cf_has(c, "server.alpha.up.0.weight"),
          "nothing is made that no source has");
    cf_explain(c, "server.gamma.port", why, sizeof why);
    has(why, "default", "explain() says that it is the default");

    d = cf_defset_find(cf_defs(c), "server.x.port", strlen("server.x.port"));
    check(d != NULL && strcmp(d->key, "server.<name>.port") == 0,
          "the definition is found by a key");
    check(cf_defset_find(cf_defs(c), "server.x", strlen("server.x")) == NULL &&
              cf_defset_find(cf_defs(c), "server", strlen("server")) == NULL,
          "and by no table");
    cf_config_free(c);

    c = from(low, 0, NULL, 0, &err);
    check(c != NULL && cf_count(c) == 0, "a map nobody gives asks nothing");
    cf_config_free(c);
    cf_error_clear(&err);
}

/* A map in a list's tables. */
static void test_in_list(void) {
    static const cf_pair low[]  = {{"pool.0.limit.ann.max", "3"},
                                   {"pool.0.limit.bob.why", "new"},
                                   {"pool.1.limit.ann.why", "old"},
                                   {"pool.count", "2"}};
    static const cf_pair high[] = {{"pool.0.limit.cid.why", "one"},
                                   {"pool.count", "1"}};
    cf_error             err    = CF_ERROR_INIT;
    cf_config*           c      = from(low, N(low), NULL, 0, &err);

    check(c != NULL, err.message);
    check(cf_get_int(c, "pool.0.limit.ann.max", 0) == 3 &&
              cf_get_int(c, "pool.0.limit.bob.max", 0) == 80 &&
              cf_get_int(c, "pool.1.limit.ann.max", 0) == 80,
          "each name in each table");
    cf_config_free(c);

    c = from(low, N(low), high, N(high), &err);
    check(c != NULL, err.message);
    check(cf_get_int(c, "pool.0.limit.cid.max", 0) == 80 &&
              !cf_has(c, "pool.0.limit.ann.max"),
          "a list that is replaced takes its maps with it");
    cf_config_free(c);
    cf_error_clear(&err);
}

static void test_refused(void) {
    static const cf_pair port[]  = {{"server.a.host", "h"}, {"server.a.port", "0"}};
    static const cf_pair none[]  = {{"server.a.host", "h"}, {"server.b.port", "9"}};
    static const cf_pair typo[]  = {{"server.a.hots", "h"}};
    static const cf_pair deep[]  = {{"labels.a.b", "1"}};
    static const cf_pair label[] = {{"labels.a", "x"}};
    static const cf_pair up[]    = {{"server.a.host", "h"}, {"server.a.up.0.at", "u"}};
    static const cf_pair tags[]  = {
        {"server.a.host", "h"}, {"server.a.tags.0", "x"}, {"server.a.tags.count", "2"}};
    static const cf_pair upper[] = {{"server.a.up.0.weight", "x"},
                                    {"server.a.up.count", "1"},
                                    {"server.a.host", "h"}};

    refused(port, N(port), CF_E_VALIDATE, "server.a.port",
            "server.a.port: 0 is outside 1..65535");
    refused(none, N(none), CF_E_REQUIRED, "server.b.host",
            "'server.b.host' is required");
    refused(typo, N(typo), CF_E_KEY, "server.a.hots",
            "did you mean 'server.<name>.host'?");
    refused(deep, N(deep), CF_E_KEY, "labels.a.b", "unknown key");
    refused(label, N(label), CF_E_VALIDATE, "labels.a", "not a valid int");
    refused(up, N(up), CF_E_VALIDATE, "server.a.up.count", "has no value");
    refused(tags, N(tags), CF_E_VALIDATE, "server.a.tags", "server.a.tags");
    refused(upper, N(upper), CF_E_VALIDATE, "server.a.up.0.weight", "not a valid int");
}

/* The list that each name has at its end. */
static void test_named_lists(void) {
    static const cf_pair good[]   = {{"group.a.0", "x"},
                                     {"group.a.1", "y"},
                                     {"group.a.count", "2"},
                                     {"group.count.0", "z"},
                                     {"group.count.count", "1"}};
    static const cf_pair short_[] = {{"group.a.0", "x"}, {"group.a.count", "2"}};
    cf_error             err      = CF_ERROR_INIT;
    cf_builder*          b        = cf_build(NULL);
    cf_config*           c;

    define_list(b, "group.<name>");
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    cf_builder_memory(b, "low", CF_RANK_USER_FILE, good, N(good));
    c = made(b);
    check(cf_array_count(c, "group.a") == 2 && cf_array_count(c, "group.count") == 1,
          "a list of each name");
    cf_config_free(c);

    b = cf_build(NULL);
    define_list(b, "group.<name>");
    cf_builder_memory(b, "low", CF_RANK_USER_FILE, short_, N(short_));
    check(cf_builder_create(b, &err) == NULL && err.code == CF_E_VALIDATE,
          "one that is shorter than it says");
    check_text(err.key, "group.a", "is said");
    cf_error_clear(&err);
}

/* The environment and the command line name a table as they do any key. */
static void test_text_sources(void) {
    static char  e0[]   = "APP_SERVER__ALPHA__HOST=e";
    static char  e1[]   = "APP_SERVER__ALPHA__TAGS=x,y";
    static char  e2[]   = "APP_LABELS__RED=3";
    static char  a0[]   = "app";
    static char  a1[]   = "--server.alpha.port=7";
    static char  a2[]   = "--server.beta.host=c";
    static char* env[]  = {e0, e1, e2, NULL};
    static char* argv[] = {a0, a1, a2, NULL};
    cf_builder*  b      = contract();
    cf_config*   c;

    cf_builder_env(b, "env", CF_RANK_ENV, "APP_", env);
    cf_builder_cli(b, "cli", CF_RANK_CLI, 3, argv);
    c = made(b);
    check_text(cf_get_text(c, "server.alpha.host", ""), "e", "a variable");
    check(cf_array_count(c, "server.alpha.tags") == 2, "a list in a variable");
    check(cf_get_int(c, "labels.red", 0) == 3, "a value of a name");
    check(cf_get_int(c, "server.alpha.port", 0) == 7 &&
              cf_get_int(c, "server.beta.port", 0) == 80,
          "and the command line");
    cf_config_free(c);
}

static void test_secret(void) {
    static const cf_pair low[] = {{"server.a.host", "h"},
                                  {"server.a.tls.key", "hunter2"}};
    cf_error             err   = CF_ERROR_INIT;
    cf_config*           c     = from(low, N(low), NULL, 0, &err);
    char                 why[1024];

    check(c != NULL, err.message);
    cf_explain(c, "server.a.tls.key", why, sizeof why);
    check(strstr(why, "hunter2") == NULL, "a secret is not shown");
    check_text(cf_get_text(c, "server.a.tls.key", ""), "hunter2", "and is read");
    cf_config_free(c);
    cf_error_clear(&err);
}

static void test_policy(void) {
    static const char* const only[] = {"file", NULL};
    static const cf_pair     file[] = {{"u.a.host", "file"}};
    static const cf_pair     env[]  = {{"u.a.host", "env"}, {"u.b.host", "env"}};
    cf_builder*              b      = cf_build(NULL);
    cf_config*               c;
    cf_def                   d;

    cf_def_init(&d, CF_TYPE_TEXT, "u.<name>.host");
    d.policy = only;
    cf_builder_define(b, &d);
    define(b, CF_TYPE_INT, "u.<name>.port", 0, "80");
    cf_builder_memory(b, "file", CF_RANK_USER_FILE, file, N(file));
    cf_builder_memory(b, "env", CF_RANK_ENV, env, N(env));
    c = made(b);
    check_text(cf_get_text(c, "u.a.host", ""), "file", "a member's policy holds");
    check(!cf_has(c, "u.b.host") && !cf_has(c, "u.b.port"),
          "and a name that only the refused source has is none");
    cf_config_free(c);
}

static void test_definitions(void) {
    static const char* const wrong[] = {"<name>",    "<name>.a", "a.<>.b",   "a.<n.b",
                                        "a.n>.b",    "a.x<n>.b", "a.<n>x.b", "a.<N>.b",
                                        "a.<<n>>.b", "a.<n>.*",  "a.<*>.b"};
    /* The first ones may not stand beside "u.v.<n>.w". */
    static const char* const beside[] = {
        "u.v",     "u.v.x",   "u.v.x.w", "u.v.count", "u.v.<m>.x",
        "u.v.*.w", "u.v.<n>", "u.vx",    "u",         "u.v.<n>.x"};
    const size_t bad = 6u;
    cf_error     err = CF_ERROR_INIT;
    cf_builder*  b;
    cf_config*   c;
    size_t       i;

    for (i = 0; i < N(wrong); ++i) {
        b = cf_build(NULL);
        define(b, CF_TYPE_INT, wrong[i], 0, NULL);
        check(cf_builder_create(b, &err) == NULL && err.code == CF_E_DEFINITION,
              wrong[i]);
        cf_error_clear(&err);
    }
    for (i = 0; i < N(beside); ++i) {
        size_t k;

        for (k = 0; k < 2u; ++k) { /* in either order */
            b = cf_build(NULL);
            define(b, CF_TYPE_INT, (k == 0) ? "u.v.<n>.w" : beside[i], 0, NULL);
            define(b, CF_TYPE_INT, (k == 0) ? beside[i] : "u.v.<n>.w", 0, NULL);
            c = cf_builder_create(b, &err);
            check((c == NULL) == (i < bad), beside[i]);
            cf_config_free(c);
            cf_error_clear(&err);
        }
    }

    b = cf_build(NULL);
    define(b, CF_TYPE_INT, "labels.<name>", CF_REQUIRED, NULL);
    check(cf_builder_create(b, &err) == NULL, "a value of every name is not required");
    has(err.message, "no name is known", "for the reason said");
    cf_error_clear(&err);
    b = cf_build(NULL);
    define(b, CF_TYPE_INT, "labels.<name>", 0, "80");
    check(cf_builder_create(b, &err) == NULL, "and has no default");
    cf_error_clear(&err);
}

/* A prefix that is open under each name. */
static void test_open(void) {
    static const cf_pair low[] = {{"u.a.port", "3"}, {"u.a.more.x", "4"}};
    cf_builder*          b     = cf_build(NULL);
    cf_config*           c;

    define(b, CF_TYPE_INT, "u.<name>.port", 0, NULL);
    cf_builder_open(b, "u.<name>.more");
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    cf_builder_memory(b, "low", CF_RANK_USER_FILE, low, N(low));
    c = made(b);
    check(cf_get_int(c, "u.a.more.x", 0) == 4, "a key that nothing names");
    cf_config_free(c);
}

/* A secret under a mistyped name of the map, or in the map's own place, is as hidden
   as one under a mistyped plain key (D-84). */
static void test_mistyped_secret(void) {
    static const char* const keys[] = {"srvs.a.password", "srv.a.pasword", "labs.x",
                                       "lab", "srvs.long_name_of_it.password"};
    size_t                   k;

    for (k = 0; k < N(keys); ++k) {
        cf_builder* b = cf_build(NULL);
        cf_pair     v;
        cf_config*  c;
        static char why[1024];

        v.key   = keys[k];
        v.value = "hunter2";
        define(b, CF_TYPE_TEXT, "srv.<name>.password", CF_SENSITIVE, NULL);
        define(b, CF_TYPE_TEXT, "lab.<name>", CF_SENSITIVE, NULL);
        cf_builder_unknown(b, CF_UNKNOWN_WARN);
        cf_builder_memory(b, "low", CF_RANK_USER_FILE, &v, 1);
        c      = made(b);
        why[0] = '\0';
        cf_explain(c, keys[k], why, sizeof why);
        check(why[0] != '\0' && strstr(why, "hunter2") == NULL, keys[k]);
        cf_config_free(c);
    }
}

#if CF_WITH_JSON
/* An array is no table of names; and a name "count" is no length. */
static void test_array_there(void) {
    static const char* const docs[] = {
        "{\"lab\": [2, 4]}", "{\"lab\": []}", "{\"srv\": [{\"port\": 1}]}",
        "{\"lab\": {\"0\": 5, \"count\": 1}}", "{\"lab\": {\"count\": 0}}"};
    cf_error err = CF_ERROR_INIT;
    size_t   k;

    for (k = 0; k < N(docs); ++k) {
        cf_builder* b = cf_build(NULL);
        cf_config*  c;
        cf_def      d;

        cf_def_init(&d, CF_TYPE_INT, "lab.<name>");
        cf_builder_define(b, &d);
        cf_def_init(&d, CF_TYPE_INT, "srv.<name>.port");
        cf_builder_define(b, &d);
        cf_builder_unknown(b, CF_UNKNOWN_REJECT);
        cf_builder_document(b, "doc", CF_RANK_USER_FILE, docs[k], strlen(docs[k]),
                            "json", 0);
        c = cf_builder_create(b, &err);
        check((c == NULL) == (k < 3u), docs[k]);
        if (k < 2u) {
            has(err.message, "'lab' is an array", "says what is there");
        }
#if CF_WITH_EMIT
        if (c != NULL) {
            static char text[256];
            cf_error    w = CF_ERROR_INIT;

            (void)cf_emit(c, "json", CF_EMIT_ALL, 0, text, sizeof text, &w);
            has(text, "\"count\"", "and is written as the table that it is");
            cf_error_clear(&w);
        }
#endif
        cf_config_free(c);
        cf_error_clear(&err);
    }
}
#endif

#if CF_WITH_JSON && CF_WITH_SCHEMA
/* The contract as a schema and back, and maps from a document. */
static void test_schema(void) {
    static const char schema1[] =
        "{\"type\":\"object\",\"$defs\":{\"S\":{\"type\":\"object\","
        "\"required\":[\"host\"],\"properties\":{\"host\":{\"type\":\"string\"},"
        "\"port\":{\"type\":\"integer\",\"default\":80,\"minimum\":1},"
        "\"env\":{\"type\":\"object\",\"additionalProperties\":"
        "{\"type\":\"string\"}}}}},\"properties\":{"
        "\"server\":{\"type\":\"object\",\"additionalProperties\":"
        "{\"$ref\":\"#/$defs/S\"}},";
    static const char schema2[] =
        "\"labels\":{\"type\":\"object\",\"x-name\":\"label\","
        "\"additionalProperties\":{\"type\":\"integer\"}},"
        "\"tags\":{\"type\":\"object\",\"additionalProperties\":{\"type\":\"array\","
        "\"items\":{\"type\":\"string\"}}},"
        "\"hosts\":{\"type\":\"object\",\"additionalProperties\":{\"type\":\"array\","
        "\"items\":{\"type\":\"object\",\"properties\":{"
        "\"ip\":{\"type\":\"string\"}}}}},"
        "\"any\":{\"type\":\"object\",\"additionalProperties\":{}},"
        "\"b\":{\"type\":\"integer\"}}}";
    static char       schema[1024];
    static const char good[] =
        "{\"server\":{\"a\":{\"host\":\"x\",\"env\":{\"p\":\"q\"}},"
        "\"b\":{\"host\":\"y\",\"port\":2}},\"labels\":{\"r\":4},"
        "\"tags\":{\"t\":[\"1\",\"2\"]},\"hosts\":{\"h\":[{\"ip\":\"i\"}]},"
        "\"any\":{\"k\":1}}";
    static const char* const wrong[] = {
        "{\"additionalProperties\":{\"type\":\"string\"}}",
        "{\"properties\":{\"a\":{\"type\":\"object\",\"properties\":{\"b\":"
        "{\"type\":\"string\"}},\"additionalProperties\":{\"type\":\"string\"}}}}",
        "{\"properties\":{\"a\":{\"type\":\"object\",\"x-name\":\"A b\","
        "\"additionalProperties\":{\"type\":\"string\"}}}}",
        "{\"properties\":{\"a\":{\"type\":\"object\",\"additionalProperties\":3}}}",
        "{\"properties\":{\"<a>\":{\"type\":\"string\"}}}",
        "{\"properties\":{\"a\":{\"type\":\"object\",\"required\":[\"x\"],"
        "\"additionalProperties\":{\"type\":\"string\"}}}}",
        "{\"properties\":{\"a\":{\"type\":\"object\",\"required\":[\"x\"],"
        "\"additionalProperties\":true}}}"};
    static const char* const words[] = {"at the top level",
                                        "beside properties",
                                        "x-name is a word",
                                        "true, false or a schema",
                                        "has a '<' in its name",
                                        "is required and is not a property",
                                        "is required and is not a property"};
    /* a build without reports reads a schema, and writes none */
    const size_t rounds = CF_WITH_REPORT ? 2u : 1u;
    static char  text[2][2048];
    cf_error     err = CF_ERROR_INIT;
    size_t       k;

    (void)cf_fmt(schema, sizeof schema, "%s%s", schema1, schema2);
    for (k = 0; k < rounds; ++k) {
        const char* from_ = (k == 0u) ? schema : text[0];
        cf_builder* b     = cf_build(NULL);
        cf_config*  c;

        cf_builder_schema(b, from_, strlen(from_), "s.json");
        cf_builder_unknown(b, CF_UNKNOWN_REJECT);
        cf_builder_document(b, "doc", CF_RANK_USER_FILE, good, strlen(good), "json", 0);
        c = made(b);
        check(c != NULL && cf_get_int(c, "server.a.port", 0) == 80 &&
                  cf_get_int(c, "server.b.port", 0) == 2,
              "tables from a document, with their defaults");
        check(c != NULL && cf_get_int(c, "labels.r", 0) == 4, "values");
        check(c != NULL && cf_array_count(c, "tags.t") == 2, "lists of values");
        check(c != NULL && cf_defset_find(cf_defs(c), "hosts.h.0.ip", 12) != NULL &&
                  cf_defset_find(cf_defs(c), "server.a.env.p", 14) != NULL,
              "and tables and maps in them");
#if CF_WITH_REPORT
        check(c != NULL && cf_schema_write(cf_defs(c), NULL, CF_TRUE, text[k],
                                           sizeof text[k], &err) < sizeof text[k],
              "the contract as a schema");
#endif
        cf_config_free(c);
        cf_error_clear(&err);
    }
#if CF_WITH_REPORT
    has(text[0], "\"x-name\": \"label\"", "keeps the word");
    check(strcmp(text[0], text[1]) == 0, "which reads back as it was written");
#endif
    for (k = 0; k < N(wrong); ++k) {
        cf_builder* b = cf_build(NULL);

        cf_builder_schema(b, wrong[k], strlen(wrong[k]), "s.json");
        check(cf_builder_create(b, &err) == NULL, words[k]);
        has(err.message, words[k], words[k]);
        cf_error_clear(&err);
    }
}
#endif

/* A build without the option refuses the definition and says which one. */
static int without_maps(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);

    define(b, CF_TYPE_TEXT, "server.<name>.host", 0, NULL);
    check(cf_builder_create(b, &err) == NULL && err.code == CF_E_CAPABILITY,
          "a part that is not in this build");
    has(err.message, "CF_WITH_MEMBERS", "the option is named");
    cf_error_clear(&err);
    return cf_test_done();
}

int main(void) {
    if (!cf_has_feature("members")) {
        return without_maps();
    }
    test_read();
    test_in_list();
    test_refused();
    test_named_lists();
    test_text_sources();
    test_secret();
    test_policy();
    test_definitions();
    test_open();
    test_mistyped_secret();
#if CF_WITH_JSON
    test_array_there();
#endif
#if CF_WITH_JSON && CF_WITH_SCHEMA
    test_schema();
#endif
    return cf_test_done();
}
