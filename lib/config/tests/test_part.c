/*
 * test_part.c - one table of a file as a source, and a file under a key (Y-72,
 * D-293): the same in every format, whichever way the file is read. C89.
 */

#include "configforge/configforge.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"

#include "cf_test.h"

#include <stddef.h>
#include <string.h>

static cf_error g_err = CF_ERROR_INIT;

/* `text` in a file of that name, read with these options. */
static cf_config* made(const char* file, const char* text, const char* part,
                       const char* under, unsigned flags, unsigned extensions) {
    cf_file_source_options o;
    cf_builder*            b = cf_build(NULL);

    check(spill(file, text), "the file is written");
    cf_file_source_options_init(&o);
    o.part  = part;
    o.under = under;
    o.flags = flags;
    o.extensions |= extensions;
    cf_error_clear(&g_err);
    (void)cf_builder_file_with(b, "file", CF_RANK_USER_FILE, file, &o);
    return cf_builder_create(b, &g_err);
}

static void value(const cf_config* c, const char* key, const char* want) {
    check_text(cf_get_text(c, key, "(none)"), want, key);
}

static void refused(cf_config* c, int code, const char* why) {
    check(c == NULL && g_err.code == code, why);
    has(g_err.message, why, why);
    cf_config_free(c);
}

#if CF_WITH_JSON
static void test_under(void) {
    static const char doc[] = "{\"size\": \"9\", \"l\": [1, 2], \"t\": {\"x\": \"y\"}}";
    cf_config*        c     = made("cf_part.json", doc, NULL, "cache.a", 0u, 0u);
    char              deep[CF_KEY_MAX];
    cf_iter           it;
    size_t            n = 0;

    check(c != NULL, g_err.message);
    if (c != NULL) {
        value(c, "cache.a.size", "9");
        value(c, "cache.a.t.x", "y");
        check(cf_get_int(c, "cache.a.l.count", 0) == 2, "an array's length");
        check(cf_get_int(c, "cache.a.l.1", 0) == 2, "and its elements");
        check(cf_iter_keys(&it, c, NULL), "a walk");
        while (cf_iter_next(&it)) {
            check(strncmp(it.key, "cache.a.", 8) == 0, it.key);
            ++n;
        }
        check(n == 5u, "and nothing is anywhere else");
    }
    cf_config_free(c);

    refused(made("cf_part.json", doc, NULL, "Cache", 0u, 0u), CF_E_KEY,
            "'Cache' is not a valid key");
    refused(made("cf_part.json", doc, NULL, "", 0u, 0u), CF_E_KEY,
            "'' is not a valid key");
    memset(deep, 'k', sizeof deep);
    deep[sizeof deep - 3u] = '\0';
    c                      = made("cf_part.json", doc, NULL, deep, 0u, 0u);
    check(c == NULL, "a key that is too long there");
    cf_config_free(c);
    c = made("cf_part.json", "{\"A b\": 1, \"T\": {\"x\": 2}}", NULL, "k",
             CF_FOLD_NAMES, 0u);
    check(c != NULL && cf_get_int(c, "k.a_b", 0) == 1 && cf_get_int(c, "k.t.x", 0) == 2,
          "names are folded under it");
    cf_config_free(c);
}
#endif

#if CF_WITH_INCLUDE
/* The part tool.my-app of `text` has x = "one", s.y = "two" and no other key. */
static void only(const char* file, const char* text, unsigned flags) {
    cf_config* c = made(file, text, "tool.my-app", "p", flags, 0u);
    cf_iter    it;
    size_t     n = 0;

    check(c != NULL, g_err.message);
    if (c == NULL) {
        return;
    }
    check_text(cf_get_text(c, "p.x", "(none)"), "one", text);
    check_text(cf_get_text(c, "p.s.y", "(none)"), "two", text);
    check(cf_iter_keys(&it, c, NULL), "a walk");
    while (cf_iter_next(&it)) {
        ++n;
    }
    check(n == 2u, text);
    cf_config_free(c);
}

static void test_formats(void) {
#if CF_WITH_JSON
    static const char json[] =
        "{\"Up\": [{\"tool\": 1}], \"tool\": {\"a\": {\"b\": 1}, "
        "\"my-app\": {\"x\": \"one\", \"s\": {\"y\": \"two\"}}}}";
#endif
#if CF_WITH_TOML
    static const char toml[] = "Top = 1\n[tool]\nmy = 3\n[tool.my-app]\nx = \"one\"\n"
                               "[tool.Black]\nNo_Key = [1, {A = 2}]\n"
                               "[tool.my-app.s]\ny = \"two\"\n"
                               "[tool.my-app2]\nz = 1\n[[tool.Many]]\nx = 1\n";
    only("cf_part.toml", toml, 0u);
    only("cf_part.toml", toml, CF_STREAM);
    only("cf_part.toml",
         "tool.my-app = {x = \"one\", s.y = \"two\"}\n[other.tool]\nq = 1\n", 0u);
#endif
#if CF_WITH_JSON
    only("cf_part.json", json, 0u);
    only("cf_part.json", json, CF_STREAM);
    only("cf_part.json", "{\"tool.my-app\": {\"x\": \"one\", \"s.y\": \"two\"}}", 0u);
    only("cf_part.json",
         "{\"tool\": {\"my-app.x\": \"one\", \"my-app.s\": {\"y\": \"two\"}}}", 0u);
#endif
#if CF_WITH_YAML
    only("cf_part.yaml",
         "On: 1\ntool:\n  my-app:\n    x: \"one\"\n    s: {y: \"two\"}\n", 0u);
#endif
#if CF_WITH_INI
    only("cf_part.ini",
         "Q = 1\n[tool.my-app]\nx = one\n[tool.my-app.s]\ny = two\n[tool]\n", 0u);
#endif
#if CF_WITH_PROPERTIES
    only("cf_part.properties",
         "tool.my-app.x=one\ntool.my-app.s.y=two\ntool.my-apps=3\n", 0u);
#endif
}

#if CF_WITH_JSON
/* A null where the table is to be, or one on the way to it, is an empty one. */
static void test_null(void) {
    static const char* const docs[] = {"{\"a\": null, \"x\": 1}",
                                       "{\"a\": {\"b\": null}}", "{\"a\": {}}"};
    size_t                   i;

    for (i = 0; i < (sizeof docs / sizeof docs[0]); ++i) {
        cf_config* c = made("cf_part.json", docs[i], "a.b", NULL, 0u, 0u);
        cf_iter    it;

        check(c != NULL, g_err.message);
        check(cf_iter_keys(&it, c, NULL) && !cf_iter_next(&it), docs[i]);
        cf_config_free(c);
    }
}

static void test_refused(void) {
    static const char* const bad[] = {"", ".", "a.", ".a", "a..b"};
    static const char        doc[] = "{\n\"a\": 1,\n\"b\": [1],\n\"c\": {\"d\": 1}}";
    char                     deep[2 * CF_MAX_DEPTH + 4];
    size_t                   i;
    cf_config*               c;

    for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        refused(made("cf_part.json", doc, bad[i], NULL, 0u, 0u), CF_E_DEFINITION,
                "is not the names of tables");
    }
    for (i = 0; i <= (size_t)CF_MAX_DEPTH; ++i) {
        deep[2u * i]      = 'a';
        deep[2u * i + 1u] = '.';
    }
    deep[2u * i - 1u] = '\0';
    refused(made("cf_part.json", doc, deep, NULL, 0u, 0u), CF_E_DEFINITION,
            "is not the names of tables");
    deep[2u * i - 3u] = '\0';
    c                 = made("cf_part.json", doc, deep, NULL, 0u, 0u);
    refused(c, CF_E_SOURCE, "is not a table");
    c = made("cf_part.json", "{\"b\": 1}", deep, NULL, 0u, 0u);
    check(c != NULL, "as many names as may be");
    cf_config_free(c);

    refused(made("cf_part.json", doc, "a", NULL, 0u, 0u), CF_E_SOURCE,
            "'a' is to be read from it, and is not a table");
    check(g_err.where.line == 2, "with the line of the value");
    refused(made("cf_part.json", doc, "a.b", NULL, 0u, 0u), CF_E_SOURCE,
            "is not a table");
    refused(made("cf_part.json", doc, "b", NULL, 0u, 0u), CF_E_SOURCE,
            "is not a table");
    c = made("cf_part.json", doc, "c.e", NULL, 0u, 0u);
    check(c != NULL && !cf_has(c, "d"), "a file without the part has no keys");
    cf_config_free(c);
    c = made("cf_part.json", "{\"b\": 1, ", "c", NULL, 0u, 0u);
    check(c == NULL, "a file that cannot be read is refused all the same");
    cf_config_free(c);
    c = made("cf_part.json", "{\"c\": {\"A\": 1}}", "c", NULL, 0u, 0u);
    check(c == NULL && g_err.code == CF_E_SOURCE, "and a name in the part is a key");
    cf_config_free(c);
}

static void test_include(void) {
    cf_config* c;

    check(spill("cf_part_base.json", "{\"x\": 1, \"y\": 1, \"m\": {\"z\": 5}}"),
          "a base");
    c = made("cf_part.json",
             "{\"$include\": \"none.json\", \"me\": {\"$include\": "
             "\"cf_part_base.json\", \"y\": 2}}",
             "me", "p", 0u, CF_EXT_INCLUDE);
    check(c != NULL, g_err.message);
    if (c != NULL) {
        check(cf_get_int(c, "p.x", 0) == 1 && cf_get_int(c, "p.y", 0) == 2 &&
                  cf_get_int(c, "p.m.z", 0) == 5,
              "the part's include, and none but its");
    }
    cf_config_free(c);
}
#endif
#else
static void test_without(void) {
    refused(made("cf_part.json", "{}", "a", NULL, 0u, 0u), CF_E_CAPABILITY,
            "CF_WITH_INCLUDE");
}
#endif

#if CF_WITH_WRITEBACK && CF_WITH_JSON
static void test_writable(void) {
    cf_file_source_options o;
    cf_builder*            b = cf_build(NULL);
    cf_config*             c;

    cf_file_source_options_init(&o);
    o.under    = "a";
    o.writable = CF_TRUE;
    (void)cf_builder_file_with(b, "file", CF_RANK_USER_FILE, "cf_part.json", &o);
    c = cf_builder_create(b, &g_err);
    refused(c, CF_E_CAPABILITY, "an overrides file is read whole");
}
#endif

int main(void) {
    /* Used by the formats that are in. */
    (void)value;
    (void)refused;
#if CF_WITH_INCLUDE
    (void)only;
#endif
#if CF_WITH_JSON
    test_under();
#endif
#if CF_WITH_INCLUDE
    test_formats();
#if CF_WITH_JSON
    test_refused();
    test_null();
    test_include();
#endif
#else
    test_without();
#endif
#if CF_WITH_WRITEBACK && CF_WITH_JSON
    test_writable();
#endif
    return cf_test_done();
}
