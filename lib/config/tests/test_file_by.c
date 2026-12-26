/*
 * test_file_by.c - a file that the value of a key chooses (Y-81, D-302): from every
 * source of the value, one after the other, and what is no name. C89.
 */

#include "configforge/configforge.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include "cf_test.h"

#include <stdio.h>
#include <string.h>

#if CF_WITH_JSON

static cf_error g_err = CF_ERROR_INIT;

static const char* const g_files[][2] = {
    {"cf_by_db_mysql.json", "{\"host\": \"my\", \"pool\": \"5\"}"},
    {"cf_by_db_lite.json", "{\"host\": \"lite\", \"cache\": \"ram\"}"},
    {"cf_by_db_same.json", "{\"db\": \"same\", \"host\": \"s\"}"},
    {"cf_by_db_liar.json", "{\"db\": \"mysql\", \"host\": \"s\"}"},
    {"cf_by_db_bad.json", "{\"host\": }"},
    {"cf_by_cache_ram.json", "{\"size\": \"64\", \"host\": \"ram\"}"}};

static void value(const cf_config* c, const char* key, const char* want) {
    check_text(cf_get_text(c, key, (c != NULL) ? "(none)" : g_err.message), want, key);
}

/* `db` from the default, or from `doc` where there is one. */
static cf_builder* with(const char* dflt, const char* doc) {
    cf_builder* b = cf_build(NULL);

    cf_error_clear(&g_err);
    cf_builder_text(b, "db", dflt, 0u);
    cf_builder_file_by(b, NULL, CF_RANK_USER_FILE, "db", "cf_by_db_*.json", NULL);
    if (doc != NULL) {
        cf_builder_document(b, "doc", CF_RANK_SYS_FILE, doc, strlen(doc), "json", 0u);
    }
    return b;
}

static void refused(cf_builder* b, int code, const char* why) {
    cf_config* c = cf_builder_create(b, &g_err);

    check(c == NULL && g_err.code == code, why);
    has(g_err.message, why, why);
    cf_config_free(c);
}

static void test_value(void) {
    static const cf_pair typed = {"db", "lite"};
    static char          text[1024];
    cf_config*           c = cf_builder_create(with("mysql", NULL), &g_err);
    cf_builder*          b;

    value(c, "host", "my");
    cf_explain(c, "host", text, sizeof text);
    has(text, "cf_by_db_mysql.json", "explain() names the file");
    cf_config_free(c);

    c = cf_builder_create(with("mysql", "{\"db\": \"lite\", \"host\": \"doc\"}"),
                          &g_err);
    value(c, "host", "lite");
    value(c, "pool", "(none)");
    cf_config_free(c);

    /* A stronger source chooses, and is over the file. */
    b = with("mysql", "{\"db\": \"mysql\"}");
    cf_builder_memory(b, "cli", CF_RANK_CLI, &typed, 1);
    c = cf_builder_create(b, &g_err);
    value(c, "db", "lite");
    value(c, "host", "lite");
    cf_config_free(c);

    /* The file may say what chose it. */
    c = cf_builder_create(with("same", NULL), &g_err);
    value(c, "host", "s");
    cf_config_free(c);

    /* None, and an empty one, choose none. */
    c = cf_builder_create(with(NULL, NULL), &g_err);
    check(c != NULL && !cf_has(c, "host"), "no value");
    cf_config_free(c);
    c = cf_builder_create(with("mysql", "{\"db\": \"\"}"), &g_err);
    check(c != NULL && !cf_has(c, "host"), "an empty one");
    cf_config_free(c);
}

/* A null says nothing where the key may have one, and the next source chooses. */
static void test_null(void) {
    static const char* const text[] = {"mysql", "", NULL};
    size_t                   i;

    for (i = 0; i < (sizeof text / sizeof text[0]); ++i) {
        cf_builder* b = cf_build(NULL);
        cf_config*  c;

        cf_error_clear(&g_err);
        cf_builder_text(b, "db", text[i], CF_NULLABLE);
        cf_builder_file_by(b, NULL, CF_RANK_USER_FILE, "db", "cf_by_db_*.json", NULL);
        cf_builder_document(b, "doc", CF_RANK_CLI, "{\"db\": null}", 12u, "json", 0u);
        c = cf_builder_create(b, &g_err);
        value(c, "host", (i == 0u) ? "my" : "(none)");
        cf_config_free(c);
    }
}

/* A chosen file has the key that chooses the next. */
static void test_chain(void) {
    cf_builder* b = with("lite", NULL);
    cf_config*  c;

    cf_builder_file_by(b, "cache's", CF_RANK_USER_FILE, "cache", "cf_by_cache_*.json",
                       NULL);
    c = cf_builder_create(b, &g_err);
    value(c, "size", "64");
    value(c, "host", "ram");
    cf_config_free(c);
}

static void test_options(void) {
    cf_file_source_options o;
    cf_builder*            b = cf_build(NULL);
    cf_config*             c;
    cf_def                 d;

    /* Under the key that chose it, and by its old name. */
    cf_def_init(&d, CF_TYPE_TEXT, "engine");
    d.replaced_by = "db";
    d.flags       = CF_DEPRECATED;
    cf_builder_define(b, &d);
    cf_builder_text(b, "db", "lite", 0u);
    cf_builder_document(b, "doc", CF_RANK_SYS_FILE, "{\"engine\": \"mysql\"}", 19u,
                        "json", 0u);
    cf_file_source_options_init(&o);
    o.under = "db";
    cf_builder_file_by(b, NULL, CF_RANK_USER_FILE, "db", "cf_by_db_*.json", &o);
    c = cf_builder_create(b, &g_err);
    value(c, "db", "mysql");
    value(c, "db.host", "my");
    cf_config_free(c);

    /* One that is not there. */
    b = cf_build(NULL);
    cf_builder_text(b, "db", "none", 0u);
    cf_file_source_options_init(&o);
    o.flags = CF_OPTIONAL;
    cf_builder_file_by(b, NULL, CF_RANK_USER_FILE, "db", "cf_by_db_*.json", &o);
    c = cf_builder_create(b, &g_err);
    check(c != NULL, "an optional file");
    cf_config_free(c);
}

static void test_refused(void) {
    static const char* const bad[] = {"../mysql", "a/b", "a.b",         "${host}",
                                      "*",        "a b", "mysql\\u0000"};
    cf_file_source_options   o;
    cf_builder*              b;
    char                     doc[64];
    size_t                   i;

    for (i = 0; i < (sizeof bad / sizeof bad[0]); ++i) {
        cf_fmt(doc, sizeof doc, "{\"db\": \"%s\"}", bad[i]);
        refused(with("mysql", doc), CF_E_POLICY, "chooses a file by its name");
    }
    refused(with("none", NULL), CF_E_SOURCE, "(chosen by 'db', which is 'none')");
    refused(with("bad", NULL), CF_E_SOURCE, "(chosen by 'db', which is 'bad')");
    check(g_err.where.line == 1u, "with its line");
    refused(with("liar", NULL), CF_E_POLICY, "'db' chose a file by 'liar'");

    b = cf_build(NULL);
    cf_builder_text(b, "db", "mysql", CF_SENSITIVE);
    cf_builder_file_by(b, NULL, CF_RANK_USER_FILE, "db", "cf_by_db_*.json", NULL);
    refused(b, CF_E_DEFINITION, "is sensitive");
    b = cf_build(NULL);
    cf_builder_int(b, "db", 1, 0, 9, 0u);
    cf_builder_file_by(b, NULL, CF_RANK_USER_FILE, "db", "cf_by_db_*.json", NULL);
    refused(b, CF_E_DEFINITION, "is no text");

    b = cf_build(NULL);
    cf_builder_file_by(b, NULL, CF_RANK_USER_FILE, "db", "cf_by_db.json", NULL);
    refused(b, CF_E_DEFINITION, "has not one `*`");
    b = cf_build(NULL);
    cf_builder_file_by(b, NULL, CF_RANK_USER_FILE, "db", "*/*.json", NULL);
    refused(b, CF_E_DEFINITION, "has not one `*`");
    b = cf_build(NULL);
    cf_builder_file_by(b, NULL, CF_RANK_USER_FILE, "d b", "*.json", NULL);
    refused(b, CF_E_KEY, "is not a valid key");
    b = cf_build(NULL);
    cf_file_source_options_init(&o);
    o.writable = CF_TRUE;
    cf_builder_file_by(b, NULL, CF_RANK_USER_FILE, "db", "*.json", &o);
    refused(b, CF_E_CAPABILITY, "cannot be written to");
    check(!cf_builder_file_by(NULL, NULL, 0, "db", "*.json", NULL), "no builder");
}

/* A derived configuration has the original's file, so it keeps the value. */
static void test_derived(void) {
    cf_config*           c    = cf_builder_create(with("mysql", NULL), &g_err);
    static const cf_pair pool = {"pool", "9"}, db = {"db", "lite"};
    cf_config*           d = cf_derive(c, "change", &pool, 1, &g_err);
    cf_config*           f;

    value(d, "host", "my");
    f = cf_derive(d, "change", &db, 1, &g_err);
    check(f == NULL && g_err.code == CF_E_POLICY, "another value of db");
    has(g_err.message, "'db' chose a file by 'mysql'", "and it says why");
    cf_config_free(f);
    cf_config_free(d);
    cf_config_free(c);
}
#endif

int main(void) {
#if CF_WITH_JSON
    size_t i;

    for (i = 0; i < (sizeof g_files / sizeof g_files[0]); ++i) {
        check(spill(g_files[i][0], g_files[i][1]), g_files[i][0]);
    }
    test_value();
    test_null();
    test_chain();
    test_options();
    test_refused();
    test_derived();
    for (i = 0; i < (sizeof g_files / sizeof g_files[0]); ++i) {
        remove(g_files[i][0]);
    }
    cf_error_clear(&g_err);
#endif
    return cf_test_done();
}
