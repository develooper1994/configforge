/*
 * test_file_relative.c - CF_FILE_RELATIVE (Y-73, D-294): a path is relative to the
 * file that gives it, whichever way that file is read. C89.
 */

#include "configforge/configforge.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_define.h"
#include "configforge/cf_error.h"
#include "configforge/cf_platform_file.h"
#include "configforge/cf_port.h"

#include "cf_test.h"

#include <string.h>

static cf_error g_err = CF_ERROR_INIT;

static void define(cf_builder* b, const char* key, cf_list_mode mode, const char* dflt,
                   unsigned flags) {
    cf_def d;

    cf_def_init(&d, CF_TYPE_TEXT, key);
    d.flags     = flags;
    d.list_mode = mode;
    if (dflt != NULL) {
        d.has_default = CF_TRUE;
        cf_value_text(&d.default_value, dflt, strlen(dflt));
    }
    (void)cf_builder_define(b, &d);
}

static void test_definition(void) {
    cf_builder* b = cf_build(NULL);
    cf_config*  c;
    cf_def      d;

    cf_def_init(&d, CF_TYPE_INT, "n");
    d.flags = CF_FILE_RELATIVE;
    (void)cf_builder_define(b, &d);
    c = cf_builder_create(b, &g_err);
    check(c == NULL && g_err.code == CF_E_DEFINITION, "a number is no path");
    has(g_err.message, "CF_FILE_RELATIVE is for a text", "and is told so");
    cf_config_free(c);
}

#if CF_WITH_JSON
static void value(const cf_config* c, const char* key, const char* want) {
    check_text(cf_get_text(c, key, "(none)"), want, key);
}

static void test_values(void) {
    static const cf_pair pairs[] = {{"m", "data/m"}};
    cf_builder*          b       = cf_build(NULL);
    char                 var[]   = "APP_E=data/e";
    char*                env[2];
    cf_config*           c;
    cf_config*           two;
    static const cf_pair more[] = {{"plain", "p"}, {"m", "x"}};

    env[0] = var;
    env[1] = NULL;
    check(spill("cf_rel/app.json", "{\"a\": \"data/a\", \"up\": \"../b\", \"root\": "
                                   "\"/etc/x\", \"none\": \"\", \"plain\": \"data\", "
                                   "\"base\": \"dir\", \"ref\": \"${base}/x\", "
                                   "\"e\": \"lost\", \"list\": [\"one\", \"/two\"], "
                                   "\"m\": \"lost\"}"),
          "a file in a directory");
    define(b, "a", CF_LIST_NONE, NULL, CF_FILE_RELATIVE);
    define(b, "up", CF_LIST_NONE, NULL, CF_FILE_RELATIVE);
    define(b, "root", CF_LIST_NONE, NULL, CF_FILE_RELATIVE);
    define(b, "none", CF_LIST_NONE, NULL, CF_FILE_RELATIVE);
    define(b, "plain", CF_LIST_NONE, NULL, 0u);
    define(b, "base", CF_LIST_NONE, NULL, CF_FILE_RELATIVE);
    define(b, "ref", CF_LIST_NONE, NULL, CF_FILE_RELATIVE);
    define(b, "d", CF_LIST_NONE, "data/d", CF_FILE_RELATIVE);
    define(b, "e", CF_LIST_NONE, NULL, CF_FILE_RELATIVE);
    define(b, "m", CF_LIST_NONE, NULL, CF_FILE_RELATIVE);
    define(b, "list", CF_LIST_REPLACE, NULL, CF_FILE_RELATIVE);
    (void)cf_builder_file(b, "f", CF_RANK_USER_FILE, "cf_rel/app.json", NULL, 0u);
    (void)cf_builder_env(b, "env", CF_RANK_ENV, "APP_", env);
    (void)cf_builder_memory(b, "mem", CF_RANK_CLI, pairs, 1);
    c = cf_builder_create(b, &g_err);
    check(c != NULL, g_err.message);
    if (c == NULL) {
        return;
    }
    value(c, "a", "cf_rel/data/a");
    value(c, "up", "cf_rel/../b");
    value(c, "root", "/etc/x");
    value(c, "none", "");
    value(c, "plain", "data");
    value(c, "base", "cf_rel/dir");
    value(c, "ref", "cf_rel/dir/x");
    value(c, "d", "data/d");
    value(c, "e", "data/e");
    value(c, "m", "data/m");
    value(c, "list.0", "cf_rel/one");
    value(c, "list.1", "/two");
#if CF_WITH_REPORT
    {
        char text[512];

        (void)cf_explain(c, "a", text, sizeof text);
        has(text, "from \"data/a\"", "explain has what the file says");
    }
#endif
    two = cf_derive(c, "more", more, 2, &g_err);
    check(two != NULL, g_err.message);
    if (two != NULL) {
        value(two, "a", "cf_rel/data/a");
        value(two, "ref", "cf_rel/dir/x");
        value(two, "list.0", "cf_rel/one");
        value(two, "plain", "p");
        value(two, "m", "x");
    }
    cf_config_free(two);
    cf_config_free(c);
}

/* The longest place is cut (cf_loc_text), the file's name is not. Windows opens no name
   as long as this one, so it has none to lose. */
#ifndef _WIN32
static void test_long(void) {
    char        path[CF_KEY_MAX + 64];
    char        want[CF_KEY_MAX + 64];
    size_t      n = 0;
    cf_builder* b = cf_build(NULL);
    cf_config*  c;

    (void)strcpy(path, "cf_rel/");
    n = strlen(path);
    while (n < (size_t)CF_KEY_MAX + 8u) {
        path[n++] = '.';
        path[n++] = '/';
    }
    path[n] = '\0';
    (void)strcpy(want, path);
    (void)strcat(want, "d");
    (void)strcat(path, "long.json");
    check(spill(path, "{\"a\": \"d\"}"), "a file with a long name");
    define(b, "a", CF_LIST_NONE, NULL, CF_FILE_RELATIVE);
    (void)cf_builder_file(b, "f", CF_RANK_USER_FILE, path, NULL, 0u);
    c = cf_builder_create(b, &g_err);
    check(c != NULL, g_err.message);
    if (c != NULL) {
        value(c, "a", want);
    }
    cf_config_free(c);
}
#endif

#if CF_WITH_DIR && !CF_PLATFORM_NONE
static void test_many(void) {
    cf_builder* b = cf_build(NULL);
    cf_config*  c;

    check(spill("cf_rel/d/one.json",
                "{\"l\": [\"1\"], \"s\": {\"x\": {\"dir\": \"v\"}}}") &&
              spill("cf_rel/two.json", "{\"l\": [\"2\", \"3\"], \"doc\": \"d\"}"),
          "two files");
    define(b, "l", CF_LIST_APPEND, NULL, CF_FILE_RELATIVE);
    define(b, "s.<name>.dir", CF_LIST_NONE, NULL, CF_FILE_RELATIVE);
    define(b, "doc", CF_LIST_NONE, NULL, CF_FILE_RELATIVE);
    (void)cf_builder_dir(b, "d", CF_RANK_SYS_FILE, "cf_rel/d", NULL, 0u);
    (void)cf_builder_file(b, "f", CF_RANK_USER_FILE, "cf_rel/two.json", NULL, 0u);
    (void)cf_builder_document(b, "doc", CF_RANK_CLI, "{\"doc\": \"m\"}", 12, "json",
                              0u);
    c = cf_builder_create(b, &g_err);
#if CF_WITH_MEMBERS
    check(c != NULL, g_err.message);
    if (c != NULL) {
        char   got[64];
        size_t i;

        got[0] = '\0';
        for (i = 0; i < 3; ++i) {
            char key[8];

            (void)strcpy(key, "l.0");
            key[2] = (char)('0' + (int)i);
            (void)strcat(got, cf_get_text(c, key, "(none)"));
            (void)strcat(got, ";");
        }
        has(got, "cf_rel/d/1;", "each part of a list is its own file's");
        has(got, "cf_rel/2;cf_rel/3;", "and so is the other");
        value(c, "s.x.dir", "cf_rel/d/v");
        value(c, "doc", "m");
        {
            static const cf_pair more = {"other", "1"};
            cf_config*           two  = cf_derive(c, "more", &more, 1, &g_err);

            check(two != NULL, g_err.message);
            if (two != NULL) {
                value(two, "l.0", cf_get_text(c, "l.0", "(none)"));
                value(two, "l.1", cf_get_text(c, "l.1", "(none)"));
                value(two, "l.2", cf_get_text(c, "l.2", "(none)"));
                value(two, "s.x.dir", "cf_rel/d/v");
            }
            cf_config_free(two);
        }
    }
#endif
    cf_config_free(c);
}
#endif

#if CF_WITH_INCLUDE
static void test_include(void) {
    cf_file_source_options o;
    cf_builder*            b = cf_build(NULL);
    cf_config*             c;

    check(spill("cf_rel/d/in.json", "{\"a\": \"x\", \"b\": \"y\"}") &&
              spill("cf_rel/out.json", "{\"$include\": \"d/in.json\", \"b\": \"z\"}"),
          "a file and the one it includes");
    cf_file_source_options_init(&o);
    o.extensions |= CF_EXT_INCLUDE;
    define(b, "a", CF_LIST_NONE, NULL, CF_FILE_RELATIVE);
    define(b, "b", CF_LIST_NONE, NULL, CF_FILE_RELATIVE);
    check(cf_builder_file_with(b, "f", CF_RANK_USER_FILE, "cf_rel/out.json", &o),
          "with include");
    c = cf_builder_create(b, &g_err);
    check(c != NULL, g_err.message);
    if (c != NULL) {
        value(c, "a", "cf_rel/d/x");
        value(c, "b", "cf_rel/z");
    }
    cf_config_free(c);
}
#endif
#endif

#if CF_WITH_JSON && CF_WITH_SCHEMA
static void test_schema(void) {
    static const char text[] =
        "{\"properties\": {\"a\": {\"type\": \"string\", \"x-file-relative\": true}, "
        "\"l\": {\"type\": \"array\", \"items\": {\"type\": \"string\"}, "
        "\"x-file-relative\": true}}}";
    cf_builder* b = cf_build(NULL);
    cf_config*  c;

    check(spill("cf_rel/s.json", "{\"a\": \"x\", \"l\": [\"y\"]}"), "a file");
    (void)cf_builder_schema(b, text, sizeof text - 1u, "schema.json");
    (void)cf_builder_file(b, "f", CF_RANK_USER_FILE, "cf_rel/s.json", NULL, 0u);
    c = cf_builder_create(b, &g_err);
    check(c != NULL, g_err.message);
    if (c != NULL) {
        value(c, "a", "cf_rel/x");
        value(c, "l.0", "cf_rel/y");
#if CF_WITH_REPORT
        {
            static char out[2048];

            (void)cf_schema(c, NULL, out, sizeof out);
            has(out, "\"x-file-relative\": true", "it is written");
        }
#endif
    }
    cf_config_free(c);
}
#endif

int main(void) {
    /* Used by the formats that are in. */
    (void)define;
    test_definition();
#if CF_WITH_JSON && CF_WITH_SCHEMA
    test_schema();
#endif
#if CF_WITH_JSON
    test_values();
#ifndef _WIN32
    test_long();
#endif
#if CF_WITH_DIR && !CF_PLATFORM_NONE
    test_many();
#endif
#if CF_WITH_INCLUDE
    test_include();
#endif
#endif
    return cf_test_done();
}
