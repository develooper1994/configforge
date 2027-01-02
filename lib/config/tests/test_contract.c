/*
 * test_contract.c - a contract asked of values with no configuration (D-345). C89.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

static const char g_schema[] =
    "{\"type\":\"object\",\"properties\":{"
    "\"port\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":65535},"
    "\"db\":{\"type\":\"object\",\"properties\":{"
    "\"password\":{\"type\":\"string\",\"writeOnly\":true}}},"
    "\"level\":{\"type\":\"string\",\"enum\":[\"info\",\"debug\"]},"
    "\"hosts\":{\"type\":\"array\",\"items\":{\"type\":\"string\"}}}}";

static void test_nothing(void) {
    cf_error err = CF_ERROR_INIT;

    check(cf_contract_count(NULL) == 0, "no contract has no definition");
    check(cf_contract_at(NULL, 0) == NULL, "nor one at a place");
    check(cf_contract_find(NULL, "a", 1) == NULL, "nor one by a key");
    check(!cf_contract_schema(NULL, "{}", 2, "s", &err), "nothing to read into");
    has(err.message, "no contract", "and the error says so");
    check(!cf_contract_schema_file(NULL, "s", &err), "nor from a file");
    cf_contract_free(NULL);
    cf_error_clear(&err);
}

#if CF_WITH_SCHEMA
static void test_asked(void) {
    cf_error      err = CF_ERROR_INIT;
    cf_contract*  ct  = cf_contract_new(NULL);
    const cf_def* d;
    cf_value      v;

    check(ct != NULL, "a contract");
    check(cf_contract_count(ct) == 0, "is empty at first");
    check(cf_contract_schema(ct, g_schema, sizeof g_schema - 1, "app", &err),
          err.message);
    check(cf_contract_count(ct) == 4, "every key of the schema");
    d = cf_contract_at(ct, 0);
    check((d != NULL) && (strcmp(d->key, "port") == 0), "in its order");
    check(cf_contract_at(ct, 4) == NULL, "and none past the last");

    d = cf_contract_find(ct, "port", 4);
    check((d != NULL) && (d->type == CF_TYPE_INT), "found by its key");
    cf_value_int(&v, 8080);
    check(cf_def_refusal(d, &v) == CF_REFUSAL_NONE, "a port is permitted");
    cf_value_int(&v, 70000);
    check(cf_def_refusal(d, &v) == CF_REFUSAL_RANGE, "one past the range is not");

    d = cf_contract_find(ct, "level", 5);
    cf_value_text(&v, "loud", 4);
    check((d != NULL) && (cf_def_refusal(d, &v) == CF_REFUSAL_ALLOWED),
          "nor a word that is none of the allowed");
    d = cf_contract_find(ct, "db.password", 11);
    check((d != NULL) && ((d->flags & CF_SENSITIVE) != 0u), "a secret is one");
    d = cf_contract_find(ct, "hosts.0", 7);
    check((d != NULL) && (strcmp(d->key, "hosts") == 0), "an element is its list's");
    check(cf_contract_find(ct, "portal", 4) != NULL, "the key is as long as it says");
    check(cf_contract_find(ct, "portal", 6) == NULL, "an unknown key has none");
    check(cf_contract_find(ct, NULL, 0) == NULL, "nor has no key");

    check(!cf_contract_schema(ct, g_schema, sizeof g_schema - 1, "again", &err),
          "a key that is there is refused");
    cf_contract_free(ct);
    cf_error_clear(&err);

    ct = cf_contract_new(NULL);
    check(!cf_contract_schema_file(ct, "cf_no_such.schema.json", &err),
          "a schema that is not there is refused");
    has(err.message, "cf_no_such.schema.json", "by its name");
    cf_contract_free(ct);
    cf_error_clear(&err);
}

/* What a contract says besides its definitions, and a program with commands. */
static void test_facts(void) {
    static const char schema[] =
        "{\"type\": \"object\", \"properties\": {"
        "\"run\": {\"type\": \"string\", \"enum\": [\"serve\", \"stop\"], "
        "\"x-command\": true},"
        "\"serve\": {\"type\": \"object\", \"description\": \"Answers requests\","
        " \"properties\": {\"port\": {\"type\": \"integer\", \"minimum\": 1,"
        " \"x-env\": [\"PORT\", \"SERVE_PORT\"]},"
        " \"root\": {\"type\": \"string\", \"x-argument\": 1}}},"
        "\"peers\": {\"type\": \"array\", \"items\": {\"type\": \"object\","
        " \"properties\": {\"host\": {\"type\": \"string\", \"format\": \"ipv4\"}}}},"
        "\"plugin\": {\"type\": \"object\"}},"
        "\"dependentRequired\": {\"serve.port\": [\"serve.root\"]}}";
    static const cf_contract_fact start = CF_CONTRACT_FACT_INIT;
    cf_error                      err   = CF_ERROR_INIT;
    cf_contract*                  ct    = cf_contract_new(NULL);
    cf_contract_fact              f     = CF_CONTRACT_FACT_INIT;
    const cf_def*                 d;
    char                          range[CF_RANGE_TEXT_MAX];
    int                           part, n = 0;

    check(cf_contract_schema(ct, schema, sizeof schema - 1, "app", &err), err.message);

    check(cf_contract_next(ct, CF_CONTRACT_ENV, &f) &&
              strcmp(f.key, "serve.port") == 0 && strcmp(f.text, "PORT") == 0 &&
              f.turn == 1u,
          "the variable that gives a key");
    check(cf_contract_next(ct, CF_CONTRACT_ENV, &f) &&
              strcmp(f.text, "SERVE_PORT") == 0 && f.turn == 2u,
          "and the next");
    check(!cf_contract_next(ct, CF_CONTRACT_ENV, &f) &&
              strcmp(f.text, "SERVE_PORT") == 0,
          "after the last the fact is as it was");
    f = start;
    check(cf_contract_next(ct, CF_CONTRACT_ARGUMENT, &f) &&
              strcmp(f.key, "serve.root") == 0 && f.turn == 1u && !f.rest,
          "the argument");
    f = start;
    check(cf_contract_next(ct, CF_CONTRACT_COMMAND, &f) && strcmp(f.key, "run") == 0,
          "the key that names a command");
    f = start;
    while (cf_contract_next(ct, CF_CONTRACT_TABLE, &f)) {
        n += (strcmp(f.key, "serve") == 0 && strcmp(f.text, "Answers requests") == 0)
                 ? 1
                 : 0;
    }
    check(n == 1, "what the command is for, once");
    for (part = 0; part <= (int)CF_CONTRACT_RELATION + 1; ++part) {
        f = start;
        check(!cf_contract_next(NULL, (cf_contract_part)part, &f),
              "nothing of nothing");
    }
    f = start;
    check(!cf_contract_next(ct, (cf_contract_part)0, &f) &&
              !cf_contract_next(ct, CF_CONTRACT_OPEN, NULL),
          "nor of a part that is none");

    check(cf_contract_told(ct, "serve", 5) != NULL &&
              cf_contract_told(ct, "server", 6) == NULL &&
              cf_contract_told(NULL, "serve", 5) == NULL,
          "a table's text by its name");
    check(cf_contract_table_of(ct, "serve.port") != NULL &&
              strcmp(cf_contract_table_of(ct, "serve.port"), "serve") == 0 &&
              cf_contract_table_of(ct, "run") == NULL,
          "the table that a key is in");
    d = cf_contract_command(ct, "");
    check(d != NULL && strcmp(d->key, "run") == 0 &&
              cf_contract_command(ct, "serve.") == NULL,
          "what names a command, and where none follows");
    check(strcmp(cf_contract_typed(ct, "serve.", "serve.port"), "port") == 0 &&
              cf_contract_typed(ct, "stop.", "serve.port") == NULL &&
              strcmp(cf_contract_typed(ct, "", "run"), "run") == 0 &&
              cf_contract_typed(ct, NULL, "run") == NULL,
          "how a key is typed after a command, and where it has no meaning");
    check(!cf_contract_is_length(ct, "serve.port") &&
              !cf_contract_is_length(ct, "no.such") && !cf_contract_is_length(ct, NULL),
          "no length of a list of tables");

    d = cf_contract_find(ct, "serve.port", 10);
    check(strcmp(cf_def_range_text(d, range, sizeof range), "1..") == 0,
          "a range with one end");
    check(strcmp(cf_text_format_name(CF_FORMAT_DATE_TIME), "date-time") == 0 &&
              cf_text_format_name(CF_FORMAT_NONE) == NULL &&
              cf_text_format_name((cf_text_format)99) == NULL,
          "a format by its name");

    cf_contract_seal(ct);
    cf_contract_seal(NULL);
    check(strcmp(cf_contract_at(ct, cf_contract_count(ct) - 1u)->key, "serve.root") ==
              0,
          "a sealed contract is in the order of its keys");
    check(!cf_contract_schema(ct, schema, sizeof schema - 1, "more", &err),
          "and takes no more");
    cf_contract_free(ct);
    cf_error_clear(&err);
}
#else
static void test_facts(void) {
}
static void test_asked(void) {
    cf_error     err = CF_ERROR_INIT;
    cf_contract* ct  = cf_contract_new(NULL);

    check(!cf_contract_schema(ct, g_schema, sizeof g_schema - 1, "app", &err),
          "a build without schemas refuses one");
    check(err.code == CF_E_CAPABILITY, "as a part that it does not have");
    cf_contract_free(ct);
    cf_error_clear(&err);
}
#endif

/* A contract made by a program, and written. */
static void test_made(void) {
    cf_error     err = CF_ERROR_INIT;
    cf_contract* ct  = cf_contract_new(NULL);
    const char*  md[2];
    static char  buf[2048];
    char         text[16] = "The port";
    cf_def       d;
    size_t       n;

    cf_def_init(&d, CF_TYPE_INT, "server.port");
    check(cf_contract_define(ct, &d, &err), "a definition");
    check(!cf_contract_define(ct, &d, &err) && cf_contract_count(ct) == 1u,
          "the same key again is refused");
    cf_error_clear(&err);
    check(!cf_contract_define(NULL, &d, &err), "nothing to add to");
    cf_error_clear(&err);
    cf_def_init(&d, CF_TYPE_TEXT, "name");
    check(cf_contract_define(ct, &d, &err), "another");

    check(cf_contract_describe(ct, 0, text), "a description");
    text[0] = 'X';
    check(strcmp(cf_contract_at(ct, 0)->description, "The port") == 0,
          "is the contract's own");
    check(!cf_contract_describe(ct, 2, text) && !cf_contract_describe(ct, 0, NULL) &&
              !cf_contract_describe(NULL, 0, text),
          "of a definition that is there");

    cf_contract_seal(ct);
    check(cf_contract_describe(ct, 1, "Of the server"), "also when it is sealed");
    md[0] = NULL;
    md[1] = "**Of** the server";
    n     = cf_contract_write(ct, "app", CF_TRUE, md, NULL, 0, &err);
#if CF_WITH_REPORT
    check(n > 0u && n < sizeof buf, err.message);
    check(cf_contract_write(ct, "app", CF_TRUE, md, buf, sizeof buf, &err) == n,
          "as long as it was measured");
    has(buf, "\"markdownDescription\": \"**Of** the server\"", "the Markdown");
    has(buf, "\"description\": \"Of the server\"", "the description");
    check(cf_contract_write(ct, "app", CF_TRUE, NULL, buf, sizeof buf, &err) < n,
          "and without the Markdown");
#if CF_WITH_SCHEMA
    {
        cf_contract* back = cf_contract_new(NULL);

        check(cf_contract_schema(back, buf, strlen(buf), "app", &err) &&
                  cf_contract_count(back) == 2u,
              "what is written is read back");
        cf_contract_free(back);
    }
#endif
#else
    check(n == 0u && err.code == CF_E_CAPABILITY, "a build without reports says so");
    cf_error_clear(&err);
#endif
    buf[0] = 'x';
    check(cf_contract_write(NULL, "app", CF_TRUE, NULL, buf, sizeof buf, &err) == 0u &&
              buf[0] == '\0',
          "nothing to write");
    cf_contract_free(ct);
    cf_error_clear(&err);
}

/* What needs no document. */
static void test_alone(void) {
    static const unsigned char abc[32] = {
        0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40,
        0xde, 0x5d, 0xae, 0x22, 0x23, 0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17,
        0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad};
    cf_error      err = CF_ERROR_INIT;
    cf_builder*   b;
    unsigned char sum[32];

    cf_sha256("abc", 3, sum);
    check(memcmp(sum, abc, sizeof sum) == 0, "the SHA-256 of FIPS 180-4's abc");

    b = cf_build(NULL);
    check(!cf_builder_predict(b, 4u), "no such prediction");
    check(cf_builder_create(b, &err) == NULL && err.code == CF_E_POLICY,
          "is the builder's failure");
    cf_error_clear(&err);
}

#if CF_WITH_JSON
/* A loaded configuration's contract, its keys, and a configuration made to be
   looked at. */
static void test_loaded(void) {
    static const char doc[] = "{\"port\": 9000, \"hosts\": [\"a\", \"b\"],"
                              " \"retry\": {\"count\": 3}, \"api_tokn\": \"t\"}";
    cf_error          err   = CF_ERROR_INIT;
    cf_builder*       b     = cf_build(NULL);
    cf_config*        c;
    cf_def            d;
    cf_key_info       k;
    size_t            i, seen = 0;

    (void)cf_builder_int(b, "port", 80, 1, 9999, 0u);
    (void)cf_builder_int(b, "size", 7, 1, 9, 0u);
    cf_def_init(&d, CF_TYPE_TEXT, "name");
    d.flags = CF_REQUIRED;
    (void)cf_builder_define(b, &d);
    cf_def_init(&d, CF_TYPE_TEXT, "api_token");
    d.flags = CF_SENSITIVE;
    (void)cf_builder_define(b, &d);
    (void)cf_builder_document(b, "doc", CF_RANK_USER_FILE, doc, sizeof doc - 1, "json",
                              0u);
    check(!cf_builder_predict(NULL, CF_PREDICT_LATER), "no builder");
    check(cf_builder_predict(b, CF_PREDICT_LATER), "the run has more sources");
    c = cf_builder_create(b, &err);
    check(c != NULL, "a required key may come later");

    check(cf_contract_count(cf_defs(c)) == 4u &&
              cf_contract_find(cf_defs(c), "port", 4) != NULL,
          "what a configuration was loaded with is a contract");
    for (i = 0; cf_key_info_at(c, i, &k); ++i) {
        if (strcmp(k.key, "port") == 0) {
            seen += (k.value != NULL && k.value->u.i == 9000 && !k.is_default &&
                     k.rank == (int)CF_RANK_USER_FILE && k.source != NULL &&
                     strcmp(k.source, "doc") == 0 && k.keylen == 4u && !k.secret)
                        ? 1u
                        : 0u;
        } else if (strcmp(k.key, "size") == 0) {
            seen += (k.is_default && !k.refused) ? 1u : 0u;
        } else if (strcmp(k.key, "api_tokn") == 0) {
            seen += k.secret ? 1u : 0u;
        } else {
            /* the others */
        }
    }
    check(i == cf_count(c) && seen == 3u, "every key, and where it is from");
    check(!cf_key_info_at(NULL, 0, &k) && !cf_key_info_at(c, 0, NULL), "of nothing");
#if CF_WITH_EMIT
    check(cf_is_array_length(c, "hosts.count"), "the length of an array");
#endif
    check(!cf_is_array_length(c, "retry.count") && !cf_is_array_length(c, "hosts") &&
              !cf_is_array_length(c, ".count") && !cf_is_array_length(c, NULL) &&
              !cf_is_array_length(NULL, "hosts.count"),
          "and what is none");
    cf_config_free(c);

    b = cf_build(NULL);
    (void)cf_builder_int(b, "port", 80, 1, 100, 0u);
    (void)cf_builder_document(b, "doc", CF_RANK_USER_FILE, doc, sizeof doc - 1, "json",
                              0u);
    check(cf_builder_predict(b, CF_PREDICT_REFUSED), "the refusals kept");
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_get_int(c, "port", 0) == 80, "a refused value falls back");
    cf_config_free(c);
}
#endif

int main(void) {
    test_nothing();
    test_asked();
    test_facts();
    test_made();
    test_alone();
#if CF_WITH_JSON
    test_loaded();
#endif
    return cf_test_done();
}
