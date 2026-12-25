/*
 * test_env_names.c - a key read from an environment variable of a chosen name
 * (Y-63, D-285): one name, several, beside the derived one; lists, secrets and
 * policies; a .env file; a schema there and back; and what is refused.
 */

#include <configforge/cf_define.h>
#include <configforge/cf_fields.h>
#include <configforge/cf_report.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

static cf_error err = CF_ERROR_INIT;
static char     text[4096]; /* what the library writes */

/* The contract: a port with two names, a list, a secret, a key without one. */
static cf_builder* contract(void) {
    cf_builder* b = cf_build(NULL);
    cf_def      d;

    cf_builder_int(b, "server.port", 80, 1, 65535, 0);
    cf_builder_text(b, "db.url", NULL, CF_SENSITIVE);
    cf_builder_text(b, "name", "none", 0);
    cf_def_init(&d, CF_TYPE_INT, "ports");
    d.list_mode      = CF_LIST_REPLACE;
    d.list_separator = ',';
    cf_builder_define(b, &d);
    check(cf_builder_env_name(b, "server.port", "PORT") != CF_FALSE, "a name");
    check(cf_builder_env_name(b, "server.port", "HTTP_PORT") != CF_FALSE, "a second");
    cf_builder_env_name(b, "db.url", "DATABASE_URL");
    cf_builder_env_name(b, "ports", "PORTS");
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    return b;
}

static cf_config* made(cf_builder* b, char* const* env) {
    cf_config* c;

    if (env != NULL) {
        cf_builder_env(b, "env", CF_RANK_ENV, "APP_", env);
    }
    cf_error_clear(&err);
    c = cf_builder_create(b, &err);
    if (c == NULL) {
        printf("  %s\n", err.message);
    }
    return c;
}

static char e_other[]   = "HOME=/root";
static char e_port[]    = "PORT=1001";
static char e_http[]    = "HTTP_PORT=1002";
static char e_natural[] = "APP_SERVER_PORT=1003";
static char e_escaped[] = "APP_SERVER__PORT=1004";
static char e_url[]     = "DATABASE_URL=postgres://u:hunter2@h/d";
static char e_ports[]   = "PORTS=1,2,3";
static char e_mine[]    = "APP_PORTS=7";
static char e_bad[]     = "PORT=high";

/* The port of an environment, and the variable that explains it. */
static void port_is(char* const* env, cf_i64 want, const char* from, const char* what) {
    cf_config* c = made(contract(), env);

    check((c != NULL) && (cf_get_int(c, "server.port", 0) == want), what);
    if ((c != NULL) && (from != NULL)) {
        const char* at = cf_where(c, "server.port");
        check((at != NULL) && (strstr(at, from) != NULL),
              "its place names the variable");
    }
    cf_config_free(c);
}

static void test_which_wins(void) {
    char* none[]    = {e_other, NULL};
    char* one[]     = {e_other, e_port, NULL};
    char* second[]  = {e_http, NULL};
    char* both[]    = {e_port, e_http, NULL};
    char* turned[]  = {e_http, e_port, NULL};
    char* natural[] = {e_natural, e_port, e_http, NULL};
    char* escaped[] = {e_escaped, e_port, NULL};
    char* all[]     = {e_escaped, e_natural, e_http, e_port, NULL};

    port_is(none, 80, NULL, "no variable: the default");
    port_is(one, 1001, "PORT", "the first name");
    port_is(second, 1002, "HTTP_PORT", "the second name");
    port_is(both, 1001, "PORT", "of two the first given wins");
    port_is(turned, 1001, "PORT", "in any order of the environment");
    port_is(natural, 1003, "APP_SERVER_PORT", "the derived name wins");
    port_is(escaped, 1004, "APP_SERVER__PORT", "the escaped one too");
    port_is(all, 1004, "APP_SERVER__PORT", "all of them");
}

static void test_list(void) {
    char*      own[]  = {e_ports, NULL};
    char*      both[] = {e_mine, e_ports, NULL};
    cf_config* c      = made(contract(), own);

    check((c != NULL) && (cf_get_int(c, "ports.count", 0) == 3) &&
              (cf_get_int(c, "ports.2", 0) == 3),
          "a list by its separator");
    cf_config_free(c);
    c = made(contract(), both);
    check((c != NULL) && (cf_get_int(c, "ports.count", 0) == 1) &&
              (cf_get_int(c, "ports.0", 0) == 7),
          "the derived name's list replaces it whole");
    cf_config_free(c);
}

static void test_refused_value(void) {
    char*      bad[] = {e_bad, NULL};
    cf_config* c     = made(contract(), bad);

    check(c == NULL, "a value of the wrong type is refused");
    check((strstr(err.message, "server.port") != NULL) ||
              (strcmp(err.key, "server.port") == 0),
          "by the key");
    check((strstr(err.message, "PORT") != NULL) || (strcmp(err.source, "PORT") == 0),
          "and the variable");
    cf_config_free(c);
}

static void test_secret(void) {
    char*      env[] = {e_url, NULL};
    cf_config* c     = made(contract(), env);

    check((c != NULL) && (strstr(cf_get_text(c, "db.url", ""), "hunter2") != NULL),
          "a secret by its own name");
    if (c != NULL) {
        (void)cf_explain(c, "db.url", text, sizeof text);
        check(strstr(text, "hunter2") == NULL, "is not said");
        check(strstr(text, "DATABASE_URL") != NULL, "and its variable is");
    }
    cf_config_free(c);
}

static void test_policy(void) {
    static const char* const only_files[] = {"file", NULL};
    char*                    env[]        = {e_port, NULL};
    cf_builder*              b            = cf_build(NULL);
    cf_config*               c;
    cf_def                   d;

    cf_def_init(&d, CF_TYPE_INT, "server.port");
    d.policy = only_files;
    cf_builder_define(b, &d);
    cf_builder_env_name(b, "server.port", "PORT");
    c = made(b, env);
    check((c == NULL) || !cf_has(c, "server.port"),
          "a policy without the environment holds for it too");
    cf_config_free(c);
}

static void test_derived(void) {
    char*      env[] = {e_port, NULL};
    cf_config* c     = made(contract(), env);
    cf_config* d     = (c != NULL) ? cf_derive(c, "change", NULL, 0, &err) : NULL;

    check((d != NULL) && (cf_get_int(d, "server.port", 0) == 1001),
          "a derived configuration keeps the value");
    if (d != NULL) {
        (void)cf_usage(d, "app", "APP_", text, sizeof text);
        check(strstr(text, "env APP_SERVER_PORT") != NULL, "usage: the derived name");
        check(strstr(text, "env PORT") != NULL, "usage: the first name");
        check(strstr(text, "env HTTP_PORT") != NULL, "usage: the second");
    }
    cf_config_free(d);
    cf_config_free(c);
}

/* One name that is refused, and what the message says. */
static void refused(const char* key, const char* name, const char* says,
                    const char* what) {
    cf_builder* b  = contract();
    cf_bool     ok = cf_builder_env_name(b, key, name);
    cf_config*  c  = cf_builder_create(b, &err);

    check((ok == CF_FALSE) && (c == NULL), what);
    check(strstr(err.message, says) != NULL, says);
    cf_config_free(c);
}

static void test_refused(void) {
    refused("server.host", "HOST", "no key of the contract",
            "a key that is not defined");
    refused(NULL, "HOST", "no key of the contract", "no key");
    refused("ports.0", "HOST", "no key of the contract", "an element of a list");
    refused("name", "", "is not empty", "an empty name");
    refused("name", NULL, "is not empty", "no name");
    refused("name", "A=B", "has no '='", "a name with '='");
    refused("name", "PORT", "cannot give 'name' too", "a name that another key has");
    refused("server.port", "PORT", "cannot give 'server.port' too", "a name twice");
    check(cf_builder_env_name(NULL, "name", "NAME") == CF_FALSE, "no builder");
}

static const char schema_text[] =
    "{\"type\":\"object\",\"properties\":{"
    "\"port\":{\"type\":\"integer\",\"x-env\":[\"PORT\",\"HTTP_PORT\"]},"
    "\"on\":{\"type\":\"boolean\",\"x-env\":[\"ON\"]},"
    "\"tags\":{\"type\":\"array\",\"items\":{\"type\":\"string\"},"
    "\"x-env\":[\"TAGS\"]}}}";

#if CF_WITH_SCHEMA
static void schema_refused(const char* json, const char* says) {
    cf_builder* b = cf_build(NULL);
    cf_config*  c;

    cf_builder_schema(b, json, strlen(json), "s.json");
    c = cf_builder_create(b, &err);
    check((c == NULL) && (strstr(err.message, says) != NULL), says);
    if ((c != NULL) || (strstr(err.message, says) == NULL)) {
        printf("  %s\n", err.message);
    }
    cf_config_free(c);
}

static void test_schema(void) {
    char*       env[] = {e_http, NULL};
    cf_builder* b     = cf_build(NULL);
    cf_config*  c;

    cf_builder_schema(b, schema_text, sizeof schema_text - 1u, "s.json");
    c = made(b, env);
    check((c != NULL) && (cf_get_int(c, "port", 0) == 1002), "x-env is read");
#if CF_WITH_REPORT
    if (c != NULL) {
        (void)cf_schema_write(cf_defs(c), "s", CF_FALSE, text, sizeof text, &err);
        check(strstr(text, "\"x-env\": [\"PORT\", \"HTTP_PORT\"]") != NULL,
              "x-env is written");
        check(strstr(text, "\"x-env\": [\"TAGS\"]") != NULL, "a list's too");
    }
#endif
    cf_config_free(c);
    schema_refused("{\"properties\":{\"a\":{\"type\":\"integer\",\"x-env\":\"A\"}}}",
                   "x-env is an array");
    schema_refused("{\"properties\":{\"a\":{\"type\":\"integer\",\"x-env\":[1]}}}",
                   "x-env holds names of variables");
    schema_refused("{\"properties\":{\"a\":{\"type\":\"integer\",\"x-env\":[\"\"]}}}",
                   "is not empty");
    schema_refused("{\"properties\":{\"a\":{\"type\":\"array\",\"items\":"
                   "{\"type\":\"integer\",\"x-env\":[\"A\"]}}}}",
                   "belong to its array");
}
#else
static void test_schema(void) {
    check(sizeof schema_text > 1u, "a build without schemas");
}
#endif

typedef struct settings {
    int      port;
    char     name[16];
    unsigned level;
} settings;

static const cf_field fields[] = {
    CF_FIELD_INT(settings, port, "server.port", 80, 1, 65535),
    CF_FIELD_ENV(settings, "PORT"),
    CF_FIELD_ENV(settings, "HTTP_PORT"),
    CF_FIELD_TEXT(settings, name, "name", "none"),
    CF_FIELD_UINT(settings, level, "level", 1, 0, 9),
    CF_FIELD_ENV(settings, "LEVEL"),
};

static void test_fields(void) {
    static const cf_field first[] = {CF_FIELD_ENV(settings, "PORT")};
    static char           level[] = "LEVEL=4";
    char*                 env[]   = {e_http, level, NULL};
    settings              s;
    cf_builder*           b = cf_build(NULL);
    cf_config*            c;

    check(cf_fields_define(b, CF_FIELDS_OF(fields)) != CF_FALSE, "the fields");
    c = made(b, env);
    check((c != NULL) && cf_fields_read(c, CF_FIELDS_OF(fields), &s, &err) &&
              (s.port == 1002) && (s.level == 4u) && (strcmp(s.name, "none") == 0),
          "fields by their variables");
    cf_config_free(c);
    b = cf_build(NULL);
    check(cf_fields_define(b, CF_FIELDS_OF(first)) == CF_FALSE,
          "says more of a field, and no field before it");
    cf_builder_abort(b);
}

#if CF_WITH_DOTENV
static void test_dotenv(void) {
    static const char path[] = "test_env_names.env";
    cf_builder*       b      = contract();
    cf_config*        c;
    FILE*             f = fopen(path, "wb");

    check(f != NULL, "the .env file");
    if (f == NULL) {
        cf_builder_abort(b);
        return;
    }
    (void)fputs("# a comment\nHTTP_PORT=1002\nPORT=1001\nAPP_NAME=x\n", f);
    (void)fclose(f);
    cf_builder_dotenv(b, "dotenv", CF_RANK_ENV, path, "APP_", 0);
    c = made(b, NULL);
    check((c != NULL) && (cf_get_int(c, "server.port", 0) == 1001) &&
              (strcmp(cf_get_text(c, "name", ""), "x") == 0),
          "a .env file has the names too");
    cf_config_free(c);
    (void)remove(path);
}
#else
static void test_dotenv(void) {
    check(1, "a build without .env files");
}
#endif

int main(void) {
    test_which_wins();
    test_list();
    test_refused_value();
    test_secret();
    test_policy();
    test_derived();
    test_refused();
    test_schema();
    test_fields();
    test_dotenv();
    return cf_test_done();
}
