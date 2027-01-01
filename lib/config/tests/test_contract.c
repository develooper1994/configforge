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
#else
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

int main(void) {
    test_nothing();
    test_asked();
    return cf_test_done();
}
