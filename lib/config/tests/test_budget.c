/*
 * test_budget.c - what one document may make of the key space is bounded in
 * the flattener, for every format at once (D-82): at most
 * CF_DECODE_FACTOR times its size and CF_DECODE_FLOOR more, or it is
 * refused by a limit that names itself.
 */

#include <configforge/cf_platform.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#include "configforge/cf_flatten.h"

static void test_formula(void) {
    check(cf_decode_budget(0) == CF_DECODE_FLOOR,
          "an empty document may make the floor");
    check(cf_decode_budget(1000) == (size_t)1000 * CF_DECODE_FACTOR + CF_DECODE_FLOOR,
          "a document may make the factor times itself, and the floor");
    check(cf_decode_budget((size_t)-1) == (size_t)-1,
          "the bound saturates, it does not wrap");
}

/* `text` through `name`'s codec into a fresh key space, with `budget` bytes
   when it is not 0 and its own bound when it is. */
static cf_bool decode(const char* name, const char* text, size_t budget, cf_error* err,
                      cf_bool* over) {
    const cf_codec* codec = cf_codec_by_name(name);
    cf_arena*       ar    = cf_arena_new(NULL, 0);
    cf_keyspace     ks;
    cf_flatten      fl;
    cf_blob         blob;
    cf_bool         ok;

    check(codec != NULL && ar != NULL, "a codec and an arena");
    check(cf_ks_init(&ks, ar, 32) && cf_flatten_init(&fl, &ks, 0), "a flattener");
    cf_blob_mem(&blob, text, strlen(text), "doc");
    if (budget != 0) {
        cf_flatten_budget(&fl, budget);
    }
    ok    = cf_flatten_decode(&fl, codec, &blob, "doc", err);
    *over = fl.over_budget;
    cf_arena_free(ar);
    return ok;
}

static void one(const char* name, const char* text) {
    char     msg[96];
    cf_error err  = CF_ERROR_INIT;
    cf_error ok   = CF_ERROR_INIT;
    cf_bool  over = CF_FALSE;

    if (cf_codec_by_name(name) == NULL) {
        return;
    }
    sprintf(msg, "%s: a small budget refuses the document", name);
    check(!decode(name, text, 256, &err, &over), msg);
    sprintf(msg, "%s: with the source's code", name);
    check(err.code == CF_E_SOURCE, msg);
    check(err.reason == CF_REASON_BUDGET, "the refusal's reason is budget");
    sprintf(msg, "%s: and the limit by name", name);
    has(err.message, "a document may make", msg);
    sprintf(msg, "%s: the flattener says it was the budget", name);
    check(over, msg);

    over = CF_FALSE;
    sprintf(msg, "%s: under its own bound the document is read", name);
    check(decode(name, text, 0, &ok, &over), msg);
    sprintf(msg, "%s: and the budget did not refuse it", name);
    check(!over, msg);
}

static void test_every_format(void) {
    one("json", "{\"a\":{\"k0\":1,\"k1\":2,\"k2\":3,\"k3\":4,\"k4\":5,\"k5\":6}}");
    one("json5", "{a:{k0:1,k1:2,k2:3,k3:4,k4:5,k5:6}}");
    one("toml", "[a]\nk0=1\nk1=2\nk2=3\nk3=4\nk4=5\nk5=6\n");
    one("ini", "[a]\nk0=1\nk1=2\nk2=3\nk3=4\nk4=5\nk5=6\n");
    one("properties", "a.k0=1\na.k1=2\na.k2=3\na.k3=4\na.k4=5\na.k5=6\n");
    one("yaml", "a:\n  k0: 1\n  k1: 2\n  k2: 3\n  k3: 4\n  k4: 5\n  k5: 6\n");
    one("xml", "<a><k0>1</k0><k1>2</k1><k2>3</k2><k3>4</k3><k4>5</k4><k5>6</k5></a>");
}

#if CF_WITH_YAML
/* A block of 2000 keys, and thirty aliases of it: 60,000 keys from 19 KB,
   which YAML's own alias limits allow and the budget does not. */
static void test_aliases(void) {
    static char buf[64 * 1024];
    size_t      n = 0;
    int         i;
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    n += (size_t)sprintf(buf + n, "base: &b\n");
    for (i = 0; i < 2000; ++i) {
        n += (size_t)sprintf(buf + n, "  k%d: 1\n", i);
    }
    for (i = 0; i < 30; ++i) {
        n += (size_t)sprintf(buf + n, "c%d: *b\n", i);
    }
    check(cf_builder_document(b, "doc", CF_RANK_USER_FILE, buf, n, "yaml", 0),
          "the document is added");
    c = cf_builder_create(b, &err);
    check(c == NULL, "aliases that make a multiple of the document are refused");
    has(err.message, "a document may make", "by the budget's name");
    cf_config_free(c);
}
#endif

#if CF_WITH_JSON
static cf_config* app_document(size_t depth, size_t budget, cf_error* err) {
    static const char doc[] = "{\"group\":{\"nested\":[{\"value\":1}]}}";
    cf_builder*       b     = cf_build(NULL);
    check(b != NULL && cf_builder_document_limits(b, depth, budget),
          "set document limits on one builder");
    check(cf_builder_document(b, "settings.json", CF_RANK_USER_FILE, doc,
                              sizeof doc - 1, "json", 0),
          "add a regular nested document");
    return cf_builder_create(b, err);
}

static void test_app_limits(void) {
    cf_error          err = CF_ERROR_INIT;
    cf_config*        c;
    cf_builder*       b;
    static const char two_levels[] = "{\"group\":{\"value\":1}}";

    c = app_document(3, 0, &err);
    check(c == NULL && err.code == CF_E_SOURCE && err.reason == CF_REASON_BUDGET,
          "depth 3 refuses a four-level document");
    has(err.message, "depth limit of 3", "reports the application depth");
    cf_config_free(c);
    cf_error_clear(&err);

    c = app_document(4, 0, &err);
    check(c != NULL, "depth 4 accepts the same document");
    cf_config_free(c);

    c = app_document(0, 64, &err);
    check(c == NULL && err.code == CF_E_SOURCE && err.reason == CF_REASON_BUDGET,
          "a tighter byte budget refuses the document");
    has(err.message, "document budget of 64 bytes", "reports the application budget");
    cf_config_free(c);
    cf_error_clear(&err);

    c = app_document(0, 0, &err);
    check(c != NULL, "an independent builder keeps the default");
    cf_config_free(c);
    check(!cf_builder_document_limits(NULL, 0, 0), "no builder is refused");
    b = cf_build(NULL);
    check(b != NULL && cf_builder_document_limits(b, 1, 64),
          "set a low cap before replacing it");
    check(!cf_builder_document_limits(b, (size_t)CF_DEPTH_CEILING + 1u, 0),
          "the API cannot go past the depth ceiling");
    check(cf_builder_document(b, "settings.json", CF_RANK_USER_FILE, two_levels,
                              sizeof two_levels - 1, "json", 0),
          "register a two-level document");
    c = cf_builder_create(b, &err);
    check(c == NULL && err.reason == CF_REASON_BUDGET,
          "an invalid update leaves the earlier cap in place");
    cf_config_free(c);
    cf_error_clear(&err);

    b = cf_build(NULL);
    check(b != NULL && cf_builder_document_limits(b, 1, 64) &&
              cf_builder_document_limits(b, 0, 0),
          "zero restores both defaults before create");
    check(cf_builder_document(b, "settings.json", CF_RANK_USER_FILE, two_levels,
                              sizeof two_levels - 1, "json", 0),
          "register a document after reset");
    c = cf_builder_create(b, &err);
    check(c != NULL, "a document can be read after reset");
    cf_config_free(c);
#if CF_WITH_EMIT
    /* What is written: the readers' number, or one of its own (D-330). */
    {
        static const struct {
            size_t  read;
            size_t  write;
            cf_bool ok;
        } rows[] = {{0, 0, CF_TRUE}, {2, 0, CF_FALSE}, {3, 0, CF_TRUE},
                    {2, 3, CF_TRUE}, {3, 2, CF_FALSE}, {0, 2, CF_FALSE}};
        static const cf_pair deep[] = {{"a.b.c", "1"}, {NULL, NULL}};
        static char          out[256];
        size_t               i;

        for (i = 0; i < (sizeof rows / sizeof rows[0]); ++i) {
            b = cf_build(NULL);
            cf_builder_memory(b, "mem", CF_RANK_USER_FILE, deep, 1);
            check(cf_builder_document_limits(b, rows[i].read, 0) &&
                      cf_builder_document_write_depth(b, rows[i].write),
                  "both are taken");
            c = cf_builder_create(b, &err);
            check(c != NULL && ((cf_emit(c, "json", CF_EMIT_ALL, 0, out, sizeof out,
                                         &err) != 0u) == rows[i].ok),
                  "written, or refused, by the number for it");
            cf_config_free(c);
            cf_error_clear(&err);
        }
        b = cf_build(NULL);
        check(!cf_builder_document_write_depth(b, (size_t)CF_DEPTH_CEILING + 1u) &&
                  !cf_builder_document_write_depth(NULL, 0),
              "nor past the ceiling for a writer");
        cf_config_free(cf_builder_create(b, &err));
    }
#endif
}
#endif

#define DEEP_LEVELS 100u
#if CF_WITH_JSON && CF_WITH_EMIT && CF_DEPTH_CEILING >= DEEP_LEVELS
#define DEEP_OUT 65536u

/* "a" nested `levels` deep around b: its JSON text and its key. */
static void deep_names(char* doc, char* key, size_t levels) {
    size_t n = 0;
    size_t k = 0;
    size_t i;

    doc[n++] = '{';
    for (i = 1; i < levels; ++i) {
        n += (size_t)sprintf(doc + n, "\"a\":{");
        k += (size_t)sprintf(key + k, "a.");
    }
    n += (size_t)sprintf(doc + n, "\"b\":\"x\"");
    (void)sprintf(key + k, "b");
    for (i = 0; i < levels; ++i) {
        doc[n++] = '}';
    }
    doc[n] = '\0';
}

/* A configuration of `levels` levels with the limit raised (D-331): loaded,
   emitted, saved to an overrides file and read again. Where the build fixes its
   limits, the build's number is all there is. */
static void test_deep_config(void) {
    static const char* const formats[] = {"json"
#if CF_WITH_YAML
                                          ,
                                          "yaml"
#endif
#if CF_WITH_TOML
                                          ,
                                          "toml"
#endif
    };
    static char doc[2048];
    static char out[DEEP_OUT];
    static char key[CF_KEY_MAX];
    static char why[128];
    const char* path = "test_budget_deep.json";
    cf_error    err  = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  c;
    size_t      i;

    deep_names(doc, key, DEEP_LEVELS);
    (void)remove(path);
    b = cf_build(NULL);
    cf_builder_document(b, "deep.json", CF_RANK_USER_FILE - 1, doc, strlen(doc), "json",
                        0);
    check(cf_builder_document_limits(b, DEEP_LEVELS - 1u, 0), "one level short");
    c = cf_builder_create(b, &err);
    check((c == NULL) && (err.reason == CF_REASON_BUDGET),
          "a document a level past the number asked is refused");
    cf_config_free(c);
    cf_error_clear(&err);

    b = cf_build(NULL);
    cf_builder_document(b, "deep.json", CF_RANK_USER_FILE - 1, doc, strlen(doc), "json",
                        0);
    check(cf_builder_document_limits(b, DEEP_LEVELS, 0) &&
              cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path) &&
              cf_builder_writable(b, "user"),
          "raise the limit and take an overrides file");
    c = cf_builder_create(b, &err);
    check(c != NULL, "the deep document loads");
    if (c == NULL) {
        printf("  %s\n", err.message);
        cf_error_clear(&err);
        return;
    }
    check(strcmp(cf_get_text(c, key, ""), "x") == 0, "its value is there");
    for (i = 0; i < (sizeof formats / sizeof formats[0]); ++i) {
        const size_t n = cf_emit(c, formats[i], CF_EMIT_ALL, 0, out, sizeof out, &err);

        (void)sprintf(why, "emitted as %s", formats[i]);
        check((n != 0u) && (n < sizeof out), why);
        if (n == 0u) {
            printf("  %s: %s\n", formats[i], err.message);
            cf_error_clear(&err);
        }
    }
    if (cf_platform_write_steps() == 0) {
        cf_config_free(c); /* a platform with no files (none) saves nothing */
        return;
    }
    {
        cf_write_item item;

        (void)memset(&item, 0, sizeof item);
        item.key = key;
        item.op  = CF_WRITE_SET;
        cf_value_text(&item.value, "y", 1u);
        check(cf_write(c, "user", &item, 1, "test", &err), "the deep key is saved");
        if (err.code != CF_OK) {
            printf("  %s\n", err.message);
            cf_error_clear(&err);
        }
    }
    cf_config_free(c);

    b = cf_build(NULL);
    check(cf_builder_document_limits(b, DEEP_LEVELS, 0) &&
              cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path),
          "read the saved file");
    c = cf_builder_create(b, &err);
    check((c != NULL) && (strcmp(cf_get_text(c, key, ""), "y") == 0),
          "the saved value comes back");
    cf_config_free(c);
    cf_error_clear(&err);
    (void)remove(path);
}
#endif

int main(void) {
    test_formula();
    test_every_format();
#if CF_WITH_JSON
    test_app_limits();
#if CF_WITH_EMIT && CF_DEPTH_CEILING >= DEEP_LEVELS
    test_deep_config();
#endif
#endif
#if CF_WITH_YAML
    test_aliases();
#endif
    return cf_test_done();
}
