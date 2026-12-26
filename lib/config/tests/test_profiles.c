/*
 * test_profiles.c - the settings of a profile in the file itself (Y-80, D-301):
 * [profile.production] over the keys beside it, in every format and by every way
 * a document is added, and what stands where such a table should. C89.
 */

#include "configforge/configforge.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"

#include "cf_test.h"

#include <string.h>

static cf_error g_err = CF_ERROR_INIT;

static void value(const cf_config* c, const char* key, const char* want) {
    check_text(cf_get_text(c, key, (c != NULL) ? "(none)" : g_err.message), want, key);
}

/* `text` as a document of `format` for the profile `active`. */
static cf_config* made(const char* text, const char* format, const char* active) {
    cf_builder* b = cf_build(NULL);

    cf_error_clear(&g_err);
    cf_builder_profiles(b, NULL, active);
    (void)cf_builder_document(b, "doc", CF_RANK_USER_FILE, text, strlen(text), format,
                              0u);
    cf_builder_text(b, "port", NULL, 0u);
    return cf_builder_create(b, &g_err);
}

static void both(const char* text, const char* format) {
    cf_config* c = made(text, format, "prod");
    cf_iter    it;
    size_t     n = 0;

    value(c, "host", "h");
    value(c, "port", "80");
    value(c, "db.name", "live");
    value(c, "db.user", "u");
    cf_config_free(c);

    c = made(text, format, "");
    value(c, "port", "8080");
    value(c, "db.name", "test");
    check(cf_iter_keys(&it, c, NULL), "a walk");
    while (cf_iter_next(&it)) {
        n += (strstr(it.key, "prof") != NULL && strcmp(it.key, "profile") != 0) ? 1u
                                                                                : 0u;
    }
    check(n == 0u, "no key is a profile's");
    cf_config_free(c);

    c = made(text, format, "unheard-of");
    value(c, "port", "8080");
    cf_config_free(c);
}

static void refused(const char* text, const char* format, const char* why) {
    static const char* const actives[] = {"prod", ""};
    size_t                   i;

    for (i = 0; i < 2u; ++i) {
        cf_config* c = made(text, format, actives[i]);

        check(c == NULL, text);
        has(g_err.message, why, text);
        cf_config_free(c);
    }
}

static void test_formats(void) {
#if CF_WITH_JSON
    /* The profile before what it is over: the order in the file is not asked. */
    both("{\"profile\": {\"prod\": {\"port\": \"80\", \"db\": {\"name\": \"live\"}},"
         " \"dev\": {\"port\": \"1\", \"l\": [1, {\"a\": 1}]}},"
         " \"host\": \"h\", \"port\": \"8080\","
         " \"db\": {\"name\": \"test\", \"user\": \"u\"}}",
         "json");
    /* Nothing at a profile's name, or for all of them, is a table with nothing in it.
     */
    {
        static const char* const none[] = {
            "{\"port\": \"1\", \"profile\": null}",
            "{\"port\": \"1\", \"profile\": {\"prod\": null}}"};
        size_t i;

        for (i = 0; i < (sizeof none / sizeof none[0]); ++i) {
            cf_config* c = made(none[i], "json", "prod");

            value(c, "port", "1");
            cf_config_free(c);
        }
    }
    refused("{\"profile\": 1}", "json", "a table for each profile");
    refused("{\"profile\": [1]}", "json", "a table for each profile");
    refused("{\"profile\": {\"port\": 1}}", "json", "a table for each profile");
    refused("{\"profile\": {\"prod\": [1]}}", "json", "a table for each profile");
#endif
#if CF_WITH_TOML
    both("host = \"h\"\nport = \"8080\"\n[db]\nname = \"test\"\nuser = \"u\"\n"
         "[profile.prod]\nport = \"80\"\ndb.name = \"live\"\n"
         "[profile.dev]\nport = \"1\"\n",
         "toml");
    both("profile.prod = {port = \"80\", db = {name = \"live\"}}\n"
         "host = \"h\"\nport = \"8080\"\ndb = {name = \"test\", user = \"u\"}\n",
         "toml");
    refused("[profile]\nport = 1\n", "toml", "a table for each profile");
#endif
#if CF_WITH_INI
    both("host = h\nport = 8080\n[db]\nname = test\nuser = u\n"
         "[profile.prod]\nport = 80\n[profile.prod.db]\nname = live\n"
         "[profile.dev]\nport = 1\n",
         "ini");
    refused("[profile]\nport = 1\n", "ini", "a table for each profile");
#endif
#if CF_WITH_YAML
    both("host: h\nport: \"8080\"\nprofile:\n  prod:\n    port: \"80\"\n    db:\n"
         "      name: live\n  dev:\n    port: \"1\"\n"
         "db:\n  name: test\n  user: u\n",
         "yaml");
#endif
}

#if CF_WITH_INI
/* An array by its whole name is the one that a section has. */
static void test_dotted(void) {
    static const char* const same[] = {"[profile.prod]\nl[] = 9\n",
                                       "profile.prod.l[] = 9\n",
                                       "[profile]\nprod.l[] = 9\n"};
    size_t                   i;

    for (i = 0; i < sizeof same / sizeof same[0]; ++i) {
        cf_builder* b = cf_build(NULL);
        cf_config*  c;
        cf_def      d;

        cf_error_clear(&g_err);
        cf_builder_profiles(b, NULL, "prod");
        (void)cf_builder_document(b, "doc", CF_RANK_USER_FILE, same[i], strlen(same[i]),
                                  "ini", 0u);
        cf_def_init(&d, CF_TYPE_INT, "l");
        d.list_mode = CF_LIST_REPLACE;
        (void)cf_builder_define(b, &d);
        c = cf_builder_create(b, &g_err);
        check(c != NULL, g_err.message);
        check(cf_get_int(c, "l.0", -1) == 9, same[i]);
        cf_config_free(c);
    }
    check(made("profile[] = 9\n", "ini", "prod") == NULL, "the profiles are no array");
    check(made("profile.prod[] = 9\n", "ini", "prod") == NULL, "nor is one of them");
}
#endif

#if CF_WITH_JSON
/* A list of the profile's is the file's, a shorter one too: a list that appends does so
   from source to source, and this is one. */
static void test_lists(void) {
    static const char below[] = "{\"a\": [7]}";
    static const char doc[]   = "{\"l\": [1, 2, 3], \"a\": [1, 2, 3],"
                                " \"profile\": {\"prod\": {\"l\": [9], \"a\": [2]}}}";
    cf_builder*       b       = cf_build(NULL);
    cf_config*        c;
    cf_def            d;

    cf_builder_profiles(b, NULL, "prod");
    (void)cf_builder_document(b, "doc", CF_RANK_USER_FILE, doc, sizeof doc - 1u, "json",
                              0u);
    (void)cf_builder_document(b, "sys", CF_RANK_SYS_FILE, below, sizeof below - 1u,
                              "json", 0u);
    cf_def_init(&d, CF_TYPE_INT, "l");
    d.list_mode = CF_LIST_REPLACE;
    cf_builder_define(b, &d);
    cf_def_init(&d, CF_TYPE_INT, "a");
    d.list_mode = CF_LIST_APPEND;
    cf_builder_define(b, &d);
    c = cf_builder_create(b, &g_err);
    check(cf_get_int(c, "l.count", 0) == 1 && cf_get_int(c, "l.0", 0) == 9,
          "a list that replaces");
    check(cf_get_int(c, "a.count", 0) == 2 && cf_get_int(c, "a.0", 0) == 7 &&
              cf_get_int(c, "a.1", 0) == 2 && cf_get_int(c, "a.2", 9) == 9,
          "and one that appends, after another source's");
    cf_config_free(c);
}

/* A file, a part of one, and a stronger source over both. */
static void test_files(void) {
    cf_file_source_options o;
    cf_builder*            b = cf_build(NULL);
    cf_config*             c;
    static char            text[1024];
    static const cf_pair   cli = {"b", "typed"};

    check(spill("cf_profiles.json",
                "{\"tool\": {\"me\": {\"a\": \"1\", \"b\": \"1\", \"envs\":"
                " {\"prod\": {\"a\": \"2\", \"b\": \"2\"}}}, \"you\": 1}}"),
          "a file");
    cf_file_source_options_init(&o);
    o.part  = "tool.me";
    o.under = "x";
    cf_builder_profiles(b, "envs", "prod");
    (void)cf_builder_file_with(b, "file", CF_RANK_USER_FILE, "cf_profiles.json", &o);
    c = cf_builder_create(b, &g_err);
    value(c, "x.a", "2");
    cf_explain(c, "x.a", text, sizeof text);
    has(text, "cf_profiles.json", "explain() says where");
    check_text(cf_profile(c), "prod", "and cf_profile which");
    cf_config_free(c);

    check(spill("cf_profiles.json",
                "{\"a\": \"1\", \"b\": \"1\","
                " \"profile\": {\"p\": {\"a\": \"2\", \"b\": \"2\"}}}"),
          "a file");
    b = cf_build(NULL);
    cf_builder_profiles(b, NULL, "p");
    cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_profiles.json", NULL, 0u);
    cf_builder_memory(b, "cli", CF_RANK_CLI, &cli, 1);
    c = cf_builder_create(b, &g_err);
    value(c, "a", "2");
    value(c, "b", "typed");
    cf_config_free(c);
    remove("cf_profiles.json");
}
#endif

#if CF_WITH_TOML
/* `$include` beside the profile's keys and in its table: each is read in its place,
   another profile's is not, and both files are the source's. */
static void test_include(void) {
    static const char* const actives[] = {"p", ""};
    size_t                   i;

    check(spill("cf_prof_a.toml", "x = \"a\"\ny = \"a\"\n") &&
              spill("cf_prof_b.toml", "y = \"b\"\n") &&
              spill("cf_prof.cfx.toml",
                    "\"$include\" = \"cf_prof_a.toml\"\n"
                    "[profile.p]\n\"$include\" = \"cf_prof_b.toml\"\n"
                    "[profile.q]\n\"$include\" = \"cf_none.toml\"\n"),
          "three files");
    for (i = 0; i < 2u; ++i) {
        cf_builder* b = cf_build(NULL);
        cf_config*  c;

        cf_builder_profiles(b, NULL, actives[i]);
        cf_builder_file(b, "file", CF_RANK_USER_FILE, "cf_prof.cfx.toml", NULL, 0u);
        c = cf_builder_create(b, &g_err);
        value(c, "x", "a");
        value(c, "y", (i == 0u) ? "b" : "a");
        cf_config_free(c);
    }
    remove("cf_prof.cfx.toml");
    remove("cf_prof_a.toml");
    remove("cf_prof_b.toml");
}
#endif

/* The name, from where cf_builder_app_files has it. */
static void test_name(void) {
    static char  prog[] = "me", flag[] = "--profile", x[] = "x", bad[] = "../x";
    static char  var[] = "ME_PROFILE=y", bare[] = "PROFILE=z";
    static char* env[]      = {bare, var, NULL};
    static char* env_bare[] = {bare, NULL};
    char*        argv[4];
    cf_builder*  b;
    cf_config*   c;

    argv[0] = prog;
    argv[1] = flag;
    argv[2] = x;
    argv[3] = NULL;
    b       = cf_app_builder("me", 3, argv);
    cf_builder_profiles(b, NULL, NULL);
    c = cf_builder_create(b, &g_err);
    check_text(cf_profile(c), "x", "the command line's");
    value(c, "profile", "x");
    cf_config_free(c);

    b = cf_app_builder("me", 1, argv);
    cf_builder_env(b, "env", CF_RANK_ENV, "ME_", env);
    cf_builder_profiles(b, NULL, NULL);
    c = cf_builder_create(b, &g_err);
    check_text(cf_profile(c), "y", "the environment's");
    cf_config_free(c);

    b = cf_build(NULL);
    cf_builder_env(b, "env", CF_RANK_ENV, NULL, env_bare);
    cf_builder_profiles(b, NULL, NULL);
    c = cf_builder_create(b, &g_err);
    check(c != NULL && cf_profile(c) == NULL, "PROFILE is nobody's");
    cf_config_free(c);

    argv[2] = bad;
    b       = cf_app_builder("me", 3, argv);
    check(!cf_builder_profiles(b, NULL, NULL), "a path is no name");
    check(cf_builder_create(b, &g_err) == NULL && g_err.code == CF_E_POLICY,
          "and the builder has it");
    b = cf_build(NULL);
    check(!cf_builder_profiles(b, NULL, "a b"), "nor is this");
    cf_builder_abort(b);
    b = cf_build(NULL);
    check(!cf_builder_profiles(b, "a.b", "x"), "nor this the name of a table");
    cf_builder_abort(b);
    check(!cf_builder_profiles(NULL, NULL, "x"), "nor NULL a builder");
}

int main(void) {
    /* Used by the formats that are in. */
    (void)both;
    (void)refused;
    if (!cf_has_feature("include")) {
        cf_builder* b = cf_build(NULL);

        check(!cf_builder_profiles(b, NULL, "x"), "this build cannot");
        check(cf_builder_create(b, &g_err) == NULL && g_err.code == CF_E_CAPABILITY,
              "and says so");
        cf_error_clear(&g_err);
        return cf_test_done();
    }
    test_formats();
#if CF_WITH_INI
    test_dotted();
#endif
#if CF_WITH_JSON
    test_lists();
    test_files();
#endif
#if CF_WITH_TOML
    test_include();
#endif
    test_name();
    cf_error_clear(&g_err);
    return cf_test_done();
}
