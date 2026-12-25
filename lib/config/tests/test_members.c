/*
 * test_members.c - a contract for the tables of a list (D-270): a definition
 * of "upstream.*.host" is of that member in every element, with its type, its
 * range, its default and whether it is required.
 */

#include <configforge/cf_alloc.h>
#include <configforge/cf_define.h>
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

/* A list of values in a table, whose members all have a default. */
static cf_builder* values(cf_bool required) {
    static cf_value initial[2];
    cf_builder*     b = cf_build(NULL);
    cf_def          d;

    member(b, CF_TYPE_INT, "u.*.port", 0, "80");
    cf_value_text(&initial[0], "x", 1);
    cf_value_text(&initial[1], "y", 1);
    cf_def_init(&d, CF_TYPE_TEXT, "u.*.tags");
    d.list_mode          = CF_LIST_REPLACE;
    d.list_separator     = ',';
    d.has_default        = CF_TRUE;
    d.list_defaults      = initial;
    d.list_default_count = 2;
    d.max_len            = 3;
    cf_builder_define(b, &d);
    cf_def_init(&d, CF_TYPE_INT, "u.*.n");
    d.list_mode = CF_LIST_REPLACE;
    d.flags     = required ? (unsigned)CF_REQUIRED : 0u;
    cf_builder_define(b, &d);
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    return b;
}

static void test_values(void) {
    static const cf_pair low[]  = {{"u.0.tags.0", "a"},
                                   {"u.0.tags.count", "1"},
                                   {"u.1.port", "8"},
                                   {"u.count", "3"}};
    static const cf_pair hole[] = {
        {"u.0.n.0", "1"}, {"u.0.n.count", "2"}, {"u.count", "1"}};
    static const cf_pair wide[] = {
        {"u.0.tags.0", "long"}, {"u.0.tags.count", "1"}, {"u.count", "1"}};
    static const cf_pair more[]     = {{"u.count", "5000"}};
    static char          arg[5][16] = {"prog", "--u.1.n=4", "--u.1.n=5", "--u.0.n=6",
                                       "--u.2.port=9"};
    char*                argv[5];
    int                  i;
    cf_error             err = CF_ERROR_INIT;
    cf_builder*          b   = values(CF_FALSE);
    cf_config*           c;
    cf_config*           d;

    cf_builder_memory(b, "low", CF_RANK_USER_FILE, low, N(low));
    for (i = 0; i < 5; ++i) {
        argv[i] = arg[i];
    }
    cf_builder_cli(b, "cli", CF_RANK_CLI, 5, argv);
    c = cf_builder_create(b, &err);
    check(c != NULL, "lists of values in tables");
    if (c == NULL) {
        cf_error_clear(&err);
        return;
    }
    check(cf_array_count(c, "u.0.tags") == 1 && !cf_has(c, "u.0.tags.1"),
          "one that is given is that one");
    check(cf_array_count(c, "u.1.tags") == 2 &&
              strcmp(cf_get_text(c, "u.1.tags.1", ""), "y") == 0,
          "one that is not is the default");
    check(cf_array_count(c, "u.1.n") == 2 && cf_get_int(c, "u.1.n.1", 0) == 5 &&
              cf_array_count(c, "u.0.n") == 1 && cf_get_int(c, "u.0.n.0", 0) == 6,
          "a repeated argument is a list of its own table");
    check(cf_get_int(c, "u.2.port", 0) == 9 && cf_array_count(c, "u.2.tags") == 2,
          "a table no file has a member of");
    d = cf_derive(c, "same", low, 0, &err);
    check(d != NULL && cf_fingerprint(d) == cf_fingerprint(c), "derived, the same");
    cf_config_free(d);
    cf_config_free(c);

    b = values(CF_FALSE);
    cf_builder_memory(b, "low", CF_RANK_USER_FILE, more, 1);
    check(cf_builder_create(b, &err) == NULL && err.code == CF_E_VALIDATE,
          "a length alone does not make thousands of tables");
    cf_error_clear(&err);
    b = values(CF_FALSE);
    cf_builder_memory(b, "low", CF_RANK_USER_FILE, hole, N(hole));
    check(cf_builder_create(b, &err) == NULL && strcmp(err.key, "u.0.n") == 0,
          "a list with a hole");
    cf_error_clear(&err);
    b = values(CF_FALSE);
    cf_builder_memory(b, "low", CF_RANK_USER_FILE, wide, N(wide));
    check(cf_builder_create(b, &err) == NULL && strcmp(err.key, "u.0.tags.0") == 0,
          "an element of the wrong length");
    cf_error_clear(&err);
    b = values(CF_TRUE);
    cf_builder_memory(b, "low", CF_RANK_USER_FILE, low, N(low));
    check(cf_builder_create(b, &err) == NULL && err.code == CF_E_REQUIRED &&
              strcmp(err.key, "u.0.n") == 0,
          "a required list");
    cf_error_clear(&err);
}

/* How many tables there may be, and whether there must be a list. */
static void test_length(void) {
    static const cf_pair three[] = {{"u.count", "3"}};
    cf_error             err     = CF_ERROR_INIT;
    int                  k;

    for (k = 0; k < 2; ++k) {
        cf_builder* b = values(CF_FALSE);

        cf_builder_int(b, "u.count", 1, 1, 2, 0);
        if (k == 1) {
            cf_builder_memory(b, "low", CF_RANK_USER_FILE, three, 1);
        }
        {
            cf_config* c = cf_builder_create(b, &err);
            if (k == 0) {
                check(c != NULL && cf_get_int(c, "u.0.port", 0) == 80,
                      "a length with a default makes the table");
            } else {
                check(c == NULL, "more than there may be");
                has(err.message, "u.count: 3 is outside 1..2", "is said");
            }
            cf_config_free(c);
        }
        cf_error_clear(&err);
    }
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
    d->list_mode = CF_LIST_APPEND;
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
        "\"description\":\"The servers.\",\"minItems\":1,"
        "\"maxItems\":9,\"items\":{\"type\":\"object\","
        "\"required\":[\"host\"],\"additionalProperties\":true,\"properties\":{"
        "\"host\":{\"type\":\"string\"},"
        "\"tags\":{\"type\":\"array\",\"items\":{\"type\":\"string\"}},"
        "\"port\":{\"type\":\"integer\",\"default\":80,\"minimum\":1},"
        "\"in\":{\"type\":\"array\",\"items\":{\"properties\":{"
        "\"a\":{\"type\":\"boolean\",\"default\":true}}}}}}},"
        "\"any\":{\"type\":\"array\",\"items\":{\"type\":\"object\","
        "\"additionalProperties\":true}},"
        "\"b\":{\"type\":\"integer\"}}}";
    static const char good[] =
        "{\"up\":[{\"host\":\"x\",\"tags\":[\"p\",\"q\"],\"in\":[{\"a\":false},{}]},"
        "{\"host\":\"y\",\"port\":2,\"more\":3}],\"b\":4,\"any\":[{\"q\":1}]}";
    /* a build without reports reads a schema, and writes none */
    const size_t rounds = CF_WITH_REPORT ? 2u : 1u;
    static char  text[2][2048];
    cf_error     err = CF_ERROR_INIT;
    size_t       k;

    for (k = 0; k < rounds; ++k) {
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
        check(c != NULL && cf_array_count(c, "up.0.tags") == 2, "and lists of values");
        check(c != NULL && cf_get_int(c, "up.1.more", 0) == 3,
              "a member that an open table has of its own");
#if CF_WITH_REPORT
        check(c != NULL && cf_schema_write(cf_defs(c), NULL, CF_TRUE, text[k],
                                           sizeof text[k], &err) < sizeof text[k],
              "the contract as a schema");
#endif
        cf_config_free(c);
        cf_error_clear(&err);
    }
#if CF_WITH_REPORT
    has(text[0],
        "\"up\": { \"type\": \"array\", \"description\": \"The servers.\", "
        "\"minItems\": 1, \"maxItems\": 9, \"items\": {",
        "a list of tables");
    check(strcmp(text[0], text[1]) == 0, "which reads back as it was written");
#endif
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
    refuse_def(CF_TYPE_INT, "a.*.b", as_list, "not appended to it");
    refuse_def(CF_TYPE_INT, "a.*.b", as_old, "no other name");

    for (i = 0; i < N(beside); ++i) {
        size_t k;

        for (k = 0; k < 2u; ++k) { /* in either order */
            b = cf_build(NULL);
            member(b, CF_TYPE_INT, (k == 0) ? "u.v.*.w" : beside[i], 0, NULL);
            member(b, CF_TYPE_INT, (k == 0) ? beside[i] : "u.v.*.w", 0, NULL);
            c = cf_builder_create(b, &err);
            check((c == NULL) == (i < 2u), beside[i]);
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

/* ------------------------------------------------------------------ *
 * Whose the list is, when a policy, a refused value or a table without a
 * member is in it
 * ------------------------------------------------------------------ */

static void policed(cf_builder* b, cf_type type, const char* key,
                    const char* const* policy) {
    cf_def d;

    cf_def_init(&d, type, key);
    d.policy = policy;
    cf_builder_define(b, &d);
}

static cf_config* made(cf_builder* b, cf_error* err) {
    cf_config* c = cf_builder_create(b, err);

    check(c != NULL, err->message);
    cf_error_clear(err);
    return c;
}

static void test_policy(void) {
    static const char* const file_first[] = {"file", "env", NULL};
    static const cf_pair     file[]       = {{"u.0.host", "file"}, {"u.count", "1"}};
    static const cf_pair     env[]        = {{"u.0.host", "env"}};
    static const cf_pair     whole[]      = {{"u.0.host", "env"}, {"u.count", "1"}};
    cf_error                 err          = CF_ERROR_INIT;
    cf_builder*              b            = cf_build(NULL);
    cf_config*               c;
    static char              why[1024];

    policed(b, CF_TYPE_TEXT, "u.*.host", file_first);
    cf_builder_memory(b, "file", CF_RANK_USER_FILE, file, N(file));
    cf_builder_memory(b, "env", CF_RANK_ENV, env, N(env));
    c = made(b, &err);
    check_text(cf_get_text(c, "u.0.host", ""), "file", "a member's policy holds");
    cf_explain(c, "u.0.host", why, sizeof why);
    has(why, "policy puts file first", "and explain() says so");
    check(strstr(why, "selected: ") == NULL, "of the one that lost");
    cf_config_free(c);

    /* A list that is replaced: the policy is among what is left. */
    b = cf_build(NULL);
    policed(b, CF_TYPE_TEXT, "u.*.host", file_first);
    cf_builder_memory(b, "file", CF_RANK_USER_FILE, file, N(file));
    cf_builder_memory(b, "env", CF_RANK_ENV, whole, N(whole));
    c = made(b, &err);
    check_text(cf_get_text(c, "u.0.host", ""), "env", "of the list that is there");
    cf_config_free(c);
}

/* A list in an element of a list that is replaced goes with it, its defaults too. */
static void test_replaced(void) {
    static const cf_pair low[]  = {{"upstream.0.host", "a"},
                                   {"upstream.0.path.0.name", "/"},
                                   {"upstream.0.path.count", "1"},
                                   {"upstream.count", "1"}};
    static const cf_pair high[] = {{"upstream.0.host", "b"}, {"upstream.count", "1"}};
    cf_error             err    = CF_ERROR_INIT;
    cf_config*           c      = from(low, N(low), high, N(high), &err);

    check(c != NULL, err.message);
    check_text(cf_get_text(c, "upstream.0.host", ""), "b", "the list above");
    check(!cf_has(c, "upstream.0.path.0.max") && !cf_has(c, "upstream.0.path.count"),
          "without the list of the one below");
    cf_config_free(c);
    cf_error_clear(&err);
}

/* A table that no member is left of is a table still, whatever its members were. */
static void test_empty_tables(void) {
    static const cf_pair low[] = {
        {"u.0.host", "x"}, {"u.1.host", "y"}, {"u.count", "2"}};
    static const cf_pair high[] = {{"u.0.host", "a"}, {"u.count", "2"}};
    static const cf_pair past[] = {{"u.5.host", "x"}};
    static const cf_pair late[] = {{"u.1.host", "b"}, {"u.count", "2"}};
    static const cf_pair word[] = {{"u.count", "x"}};
    static const cf_pair gap[]  = {
        {"u.0.host", "a"}, {"u.7.host", "b"}, {"u.count", "2"}, {"u.note", "n"}};
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;
    cf_def      d;

    member(b, CF_TYPE_TEXT, "u.*.host", 0, NULL);
    member(b, CF_TYPE_INT, "u.*.port", 0, "80");
    cf_builder_memory(b, "low", CF_RANK_USER_FILE, low, N(low));
    cf_builder_memory(b, "high", CF_RANK_ENV, high, N(high));
    c = made(b, &err);
    check(cf_get_int(c, "u.count", 0) == 2 && !cf_has(c, "u.1.host") &&
              cf_get_int(c, "u.1.port", 0) == 80,
          "over a table that a source below had");
    cf_config_free(c);

    b = cf_build(NULL);
    member(b, CF_TYPE_TEXT, "u.*.host", 0, NULL);
    member(b, CF_TYPE_INT, "u.*.port", 0, "80");
    cf_builder_memory(b, "low", CF_RANK_USER_FILE, high, N(high));
    cf_builder_memory(b, "high", CF_RANK_ENV, past, N(past));
    c = made(b, &err);
    check(cf_get_int(c, "u.1.port", 0) == 80 && !cf_has(c, "u.5.host"),
          "beside one past the end");
    cf_config_free(c);

    /* A length that is refused leaves the list to the source below. */
    b = cf_build(NULL);
    member(b, CF_TYPE_TEXT, "u.*.host", 0, NULL);
    member(b, CF_TYPE_INT, "u.*.port", 0, "80");
    cf_def_init(&d, CF_TYPE_INT, "u.count");
    d.on_invalid = CF_INVALID_FALLBACK;
    cf_builder_define(b, &d);
    cf_builder_memory(b, "low", CF_RANK_USER_FILE, late, N(late));
    cf_builder_memory(b, "high", CF_RANK_ENV, word, N(word));
    c = made(b, &err);
    check(cf_get_int(c, "u.0.port", 0) == 80, "whose empty table has its default");
    cf_config_free(c);

    /* What stands beside the elements does not make the list a table. */
    b = cf_build(NULL);
    member(b, CF_TYPE_TEXT, "u.*.host", CF_REQUIRED, NULL);
    cf_builder_unknown(b, CF_UNKNOWN_IGNORE);
    cf_builder_memory(b, "low", CF_RANK_USER_FILE, gap, N(gap));
    check(cf_builder_create(b, &err) == NULL && err.code == CF_E_REQUIRED,
          "a gap beside an unknown key");
    check_text(err.key, "u.1.host", "is the table that is not there");
    cf_error_clear(&err);
}

static void test_said(void) {
    static const cf_pair secret[] = {{"u.0.host", "a"}, {"u.count", "31337"}};
    static char          name[CF_KEY_MAX];
    static char          at[CF_KEY_MAX];
    cf_pair              deep[2];
    cf_error             err = CF_ERROR_INIT;
    cf_builder*          b   = cf_build(NULL);
    cf_config*           c;
    size_t               n;

    member(b, CF_TYPE_TEXT, "u.*.host", 0, NULL);
    cf_builder_int(b, "u.count", 0, 0, 100000, CF_SENSITIVE);
    cf_builder_memory(b, "low", CF_RANK_USER_FILE, secret, N(secret));
    check(cf_builder_create(b, &err) == NULL && err.code == CF_E_VALIDATE,
          "a secret length that is not the list's");
    check(strstr(err.message, "31337") == NULL, "is not shown");
    cf_error_clear(&err);

    /* A default whose key does not fit: past the end it is nothing, and in the list
       it is a key that is too long. */
    n = cf_fmt(name, sizeof name, "u.*.");
    memset(&name[n], 'm', (sizeof name / 2u) - n);
    n = cf_fmt(at, sizeof at, "u.");
    memset(&at[n], '1', sizeof name / 2u);
    (void)cf_fmt(&at[n + (sizeof name / 2u)], sizeof at - n - (sizeof name / 2u),
                 ".host");
    deep[0].key   = at;
    deep[0].value = "x";
    deep[1].key   = "u.count";
    deep[1].value = "1";
    b             = cf_build(NULL);
    member(b, CF_TYPE_TEXT, "u.*.host", 0, NULL);
    member(b, CF_TYPE_INT, name, 0, "80");
    cf_builder_memory(b, "low", CF_RANK_USER_FILE, deep, 2u);
    c = made(b, &err);
    check(cf_get_int(c, "u.count", 0) == 1, "an index past the end is not a refusal");
    cf_config_free(c);
}

/* A build without the option refuses the definition and says which one. */
static int without_members(void) {
    cf_error  err = CF_ERROR_INIT;
    cf_arena* ar  = cf_arena_new(NULL, 0);
    cf_defset ds;
    cf_def    d;

    if (ar == NULL || !cf_defset_init(&ds, ar, 4u)) {
        cf_arena_free(ar);
        return 1;
    }
    cf_def_init(&d, CF_TYPE_TEXT, "upstream.*.host");
    check(!cf_define(&ds, &d, &err), "a member is refused");
    check(err.code == CF_E_CAPABILITY, "as a part that is not in this build");
    has(err.message, "CF_WITH_MEMBERS", "the option is named");
    cf_error_clear(&err);
    check(!cf_defset_open(&ds, "upstream.*", &err) && err.code == CF_E_CAPABILITY,
          "and so is a prefix");
    has(err.message, "CF_WITH_MEMBERS", "with the option too");
    cf_error_clear(&err);
    cf_arena_free(ar);
    return cf_test_done();
}

int main(void) {
    if (!cf_has_feature("members")) {
        return without_members();
    }
    test_read();
    test_refused();
    test_layers();
    test_secret();
    test_values();
    test_length();
    test_definitions();
    test_policy();
    test_replaced();
    test_empty_tables();
    test_said();
#if CF_WITH_JSON && CF_WITH_SCHEMA
    test_schema();
#endif
    return cf_test_done();
}
