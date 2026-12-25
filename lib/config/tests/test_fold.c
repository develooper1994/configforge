/*
 * test_fold.c - CF_FOLD_NAMES (C-51, D-271): a file whose names are no keys, read
 * by one rule in every format, and two names that are one key refused with the
 * place of each. C89.
 */

#include "configforge/configforge.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_source.h"

#include "cf_test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FOLD ((unsigned)CF_FOLD_NAMES)

static cf_error g_err = CF_ERROR_INIT;

#if CF_WITH_JSON || CF_WITH_TOML || CF_WITH_INI || CF_WITH_YAML ||                     \
    CF_WITH_PROPERTIES || CF_WITH_XML
static cf_config* read_as(const char* format, const char* text, unsigned flags) {
    cf_builder* b = cf_build(NULL);

    cf_error_clear(&g_err);
    (void)cf_builder_document(b, "doc", CF_RANK_USER_FILE, text, strlen(text), format,
                              flags);
    return cf_builder_create(b, &g_err);
}

/* `key` is `want` in a document that is refused without the flag. */
static void folds(const char* format, const char* text, const char* key,
                  const char* want) {
    cf_config* c = read_as(format, text, 0u);

    check(c == NULL, "refused as it was, without the flag");
    cf_config_free(c);
    c = read_as(format, text, FOLD);
    check(c != NULL, g_err.message);
    if (c != NULL) {
        check(cf_has(c, key), key);
        check_text(cf_get_text(c, key, "(none)"), want, key);
    }
    cf_config_free(c);
}

#endif

#if CF_WITH_JSON || CF_WITH_TOML || CF_WITH_INI
/* Two names are one key: which key, and both places. */
static void clash(const char* format, const char* text, const char* key,
                  const char* one, const char* two) {
    cf_config* c = read_as(format, text, FOLD);

    check(c == NULL && g_err.code == CF_E_KEY, text);
    check_text(g_err.key, key, "the key they are");
    has(g_err.message, one, "one, and where");
    has(g_err.message, two, "and the other");
    cf_config_free(c);
}

#endif

#if CF_WITH_JSON || CF_WITH_TOML
static void reads(const char* format, const char* text, const char* key) {
    cf_config* c = read_as(format, text, FOLD);

    check(c != NULL, g_err.message);
    check(cf_has(c, key), key);
    cf_config_free(c);
}

#endif

static void test_rule(void) {
#if CF_WITH_JSON
    folds("json", "{\"Label\": \"a\"}", "label", "a");
    folds("json", "{\"creation date\": \"a\"}", "creation_date", "a");
    folds("json", "{\"a (b) \xC3\xA7/d\": \"a\"}", "a_b_d", "a");
    folds("json", "{\"ServerPort\": \"a\"}", "serverport", "a");
    folds("json", "{\"$schema\": \"a\"}", "_schema", "a");
    folds("json", "{\"A.B c\": \"a\"}", "a.b_c", "a");
    folds("json", "{\"Up\": [{\"Host\": \"x\"}, {\"Host\": \"y\"}]}", "up.1.host", "y");
    folds("json", "{\"T\": {\"U\": {\"V\": \"z\"}}, \"T2\": {}}", "t.u.v", "z");
    /* A name that is no key by the rule either. */
    check(read_as("json", "{\"\": 1}", FOLD) == NULL, "an empty name");
    check(read_as("json", "{\"A..b\": 1}", FOLD) == NULL, "an empty segment");
    check(read_as("json", "{\".A\": 1}", FOLD) == NULL, "a dot in front");
#endif
}

static void test_formats(void) {
#if CF_WITH_TOML
    folds("toml", "[Sec]\n\"X Y\" = \"a\"\n", "sec.x_y", "a");
    folds("toml", "Dot.Ted = \"a\"\n", "dot.ted", "a");
    folds("toml", "[[Up]]\nN = \"a\"\n[[Up]]\nN = \"b\"\n", "up.1.n", "b");
    reads("toml", "[A]\nx = 1\n[B]\ny = 1\n[A.C]\nz = 1\n", "a.c.z");
#endif
#if CF_WITH_INI
    folds("ini", "[My Section.Sub]\nThe Key = a\n", "my_section.sub.the_key", "a");
    folds("ini", "[S]\nPath[] = a\nPath[] = b\n", "s.path.1", "b");
#endif
#if CF_WITH_YAML
    folds("yaml", "Creation Date: a\nB:\n  - C D: b\n", "b.0.c_d", "b");
#endif
#if CF_WITH_PROPERTIES
    folds("properties", "App.Name = a\n", "app.name", "a");
#endif
#if CF_WITH_XML
    folds("xml", "<R><MaxSize>a</MaxSize></R>", "maxsize", "a");
#endif
}

static void test_clashes(void) {
#if CF_WITH_JSON
    clash("json", "{\"Label\": 1,\n \"label\": 2}", "label", "'Label'", "'label'");
    has(g_err.message, "doc:1:", "the first's place");
    has(g_err.message, "doc:2:", "the second's");
    clash("json", "{\"a\": {\"x y\": 1,\n \"x_y\": 2}}", "a.x_y", "'x y'", "'x_y'");
    /* Tables: the place is that of the first value in each. */
    clash("json", "{\"T\": {\"a\": 1},\n \"t\": {\"b\": 2}}", "t", "'T'", "'t'");
    has(g_err.message, "doc:1:", "the first's value");
    has(g_err.message, "doc:2:", "the second's");
    clash("json", "{\"T\": {}, \"t\": {}}", "t", "'T'", "'t'");
    clash("json", "{\"T\": [], \"t\": 1}", "t", "'T'", "'t'");
    clash("json", "{\"A.b\": 1, \"a\": {\"c\": 2}}", "a", "'A'", "'a'");
    clash("json", "{\"u\": [{\"N\": 1, \"n\": 2}]}", "u.0.n", "'N'", "'n'");
    /* What is no clash: a name again, and the same in two tables. */
    reads("json", "{\"L\": 1, \"L\": 2}", "l");
    reads("json", "{\"a.b\": 1, \"a\": {\"b\": 2}}", "a.b");
    reads("json", "{\"p\": {\"L\": 1}, \"q\": {\"l\": 2}}", "q.l");
    reads("json", "{\"u\": [{\"N\": 1}, {\"n\": 2}]}", "u.1.n");
#endif
#if CF_WITH_TOML
    clash("toml", "[S]\na = 1\n[s]\nb = 1\n", "s", "'S'", "'s'");
    clash("toml", "[s]\nA = 1\n[S]\nb = 1\n", "s", "'S'", "'s'");
#endif
#if CF_WITH_INI
    clash("ini", "[s]\nA = 1\na = 1\n", "s.a", "doc:2", "doc:3");
#endif
}

#if CF_WITH_JSON
/* What a source asks for is that source's: another's names are refused, and one
   above it wins as it did. */
static void test_sources(void) {
    static const char low[]  = "{\"Port\": 1, \"Name\": \"n\"}";
    static const char high[] = "{\"port\": 2}";
    cf_builder*       b      = cf_build(NULL);
    cf_config*        c;

    cf_error_clear(&g_err);
    cf_builder_int(b, "port", 0, 0, 1, 0);
    cf_builder_document(b, "low", CF_RANK_USER_FILE, low, sizeof low - 1u, "json",
                        FOLD);
    c = cf_builder_create(b, &g_err);
    check(c != NULL, g_err.message);
    cf_config_free(c);
    b = cf_build(NULL);
    cf_error_clear(&g_err);
    cf_builder_int(b, "port", 0, 0, 5, 0);
    cf_builder_document(b, "low", CF_RANK_USER_FILE, low, sizeof low - 1u, "json",
                        FOLD);
    cf_builder_document(b, "high", CF_RANK_ENV, high, sizeof high - 1u, "json", 0u);
    c = cf_builder_create(b, &g_err);
    check(c != NULL, g_err.message);
    check(cf_get_int(c, "port", 0) == 2, "the source above wins");
    has(cf_where(c, "name"), "low:1:", "a place is the file's");
    cf_config_free(c);
}

/* Memory that runs out at any allocation is a refusal that says so. */
typedef struct quota {
    long left;
} quota;

static void* quota_alloc(void* ctx, size_t n) {
    quota* q = (quota*)ctx;

    if (q->left <= 0) {
        return NULL;
    }
    --q->left;
    return malloc(n);
}

static void quota_release(void* ctx, void* p) {
    (void)ctx;
    free(p);
}

/* The document is read when enough allocations are granted, and until then each
   refusal is one of memory. */
static void sweep(const char* text, size_t n, unsigned flags, const char* key) {
    cf_allocator a;
    quota        q;
    cf_bool      done = CF_FALSE;
    long         k;

    a.alloc   = quota_alloc;
    a.release = quota_release;
    a.ctx     = &q;
    for (k = 0; !done && k < 2000; ++k) {
        cf_builder* b;
        cf_config*  c;

        q.left = k;
        cf_error_clear(&g_err);
        b = cf_build(&a);
        (void)cf_builder_document(b, "doc", CF_RANK_USER_FILE, text, n, "json", flags);
        c = cf_builder_create(b, &g_err);
        if (c != NULL) {
            check(cf_get_int(c, key, 0) == 199, "read at last");
            done = CF_TRUE;
        } else if (g_err.code != CF_E_MEMORY) {
            check(CF_FALSE, g_err.message);
            done = CF_TRUE;
        }
        q.left = 1000000;
        cf_config_free(c);
    }
    check(done && k > 3, "the sweep reached an end");
}

static void test_memory(void) {
    static char text[8192];
    size_t      n = 0u;
    int         i;
    int         most;

    n += cf_fmt(&text[n], sizeof text - n, "{\"The Table\": {");
    for (i = 0; i < 200; ++i) {
        n += cf_fmt(&text[n], sizeof text - n, "\"Name %d\": %d,\n", i, i);
    }
    n += cf_fmt(&text[n], sizeof text - n, "\"Z\": {}}}");
    sweep(text, n, FOLD, "the_table.name_199");
    /* The length of an array is put there when it ends, and may be what there is
       no room for. */
    for (most = 16; most <= 128; most += 16) {
        n = cf_fmt(text, sizeof text, "{\"a\":[");
        for (i = 1; i < most; ++i) {
            n += cf_fmt(&text[n], sizeof text - n, "1,");
        }
        n += cf_fmt(&text[n], sizeof text - n, "199]}");
        (void)cf_fmt(&text[n + 1u], sizeof text - n - 1u, "a.%d", most - 1);
        sweep(text, n, 0u, &text[n + 1u]);
    }
}

/* A file is read with the flag when it is read without it. */
static void test_deep_names(void) {
    static char text[1500u * (CF_KEY_MAX + 32u)];
    size_t      n = 0u;
    int         i;
    int         k;
    cf_builder* b = cf_build(NULL);
    cf_config*  c;

    n += cf_fmt(&text[n], sizeof text - n, "{");
    for (i = 0; i < 1500; ++i) {
        n += cf_fmt(&text[n], sizeof text - n, "%s\"", (i != 0) ? "," : "");
        for (k = 0; k < (CF_KEY_MAX / 2) - 28; ++k) {
            n += cf_fmt(&text[n], sizeof text - n, "a.");
        }
        n += cf_fmt(&text[n], sizeof text - n, "b%d\":%d", i, i);
    }
    n += cf_fmt(&text[n], sizeof text - n, "}");
    cf_error_clear(&g_err);
    (void)cf_builder_document(b, "doc", CF_RANK_USER_FILE, text, n, "json", FOLD);
    c = cf_builder_create(b, &g_err);
    check(c != NULL, g_err.message);
    cf_config_free(c);
}

#if CF_WITH_YAML
static void test_merge_key(void) {
    static const char text[] = "x:\n  <<: {A: 1}\n  B: 2\n";
    cf_builder*       b      = cf_build(NULL);

    cf_error_clear(&g_err);
    (void)cf_builder_document(b, "doc", CF_RANK_USER_FILE, text, sizeof text - 1u,
                              "yaml", FOLD);
    check(cf_builder_create(b, &g_err) == NULL, "a merge is not a key '_'");
    has(g_err.message, "not a valid key", "but refused, as without the flag");
    cf_error_clear(&g_err);
}
#endif

#if !(defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE)
static void test_files(void) {
    static const char good[] = "{\"The Name\": {\"A\": 1}}";
    static const char bad[]  = "{\"A\": 1,\n\"a\": 2}";
    unsigned          stream;

    for (stream = 0u; stream < 2u; ++stream) {
        const unsigned flags = FOLD | ((stream != 0u) ? (unsigned)CF_STREAM : 0u);
        cf_builder*    b     = cf_build(NULL);
        cf_config*     c;

        spill("cf_fold.json", good);
        cf_error_clear(&g_err);
        (void)cf_builder_file(b, NULL, CF_RANK_USER_FILE, "cf_fold.json", NULL, flags);
        c = cf_builder_create(b, &g_err);
        check(c != NULL && cf_get_int(c, "the_name.a", 0) == 1, g_err.message);
        cf_config_free(c);

        spill("cf_fold.json", bad);
        b = cf_build(NULL);
        (void)cf_builder_file(b, NULL, CF_RANK_USER_FILE, "cf_fold.json", NULL, flags);
        check(cf_builder_create(b, &g_err) == NULL, "a clash in a file");
        has(g_err.message, "cf_fold.json:1:", "one place");
        has(g_err.message, "cf_fold.json:2:", "and the other");
        cf_error_clear(&g_err);
    }
#if CF_WITH_INCLUDE
    {
        /* An included file is a part of the document: one rule for both, and a
           directive is no name. */
        cf_file_source_options o;
        cf_builder*            b = cf_build(NULL);
        cf_config*             c;

        cf_error_clear(&g_err);
        (void)spill("cf_fold.json", "{\"The Db\": {\"$include\": \"cf_fold2.json\"}}");
        (void)spill("cf_fold2.json", "{\"Host Name\": \"h\"}");
        cf_file_source_options_init(&o);
        o.extensions |= CF_EXT_INCLUDE;
        o.flags = FOLD;
        (void)cf_builder_file_with(b, NULL, CF_RANK_USER_FILE, "cf_fold.json", &o);
        c = cf_builder_create(b, &g_err);
        check(c != NULL, g_err.message);
        check_text(cf_get_text(c, "the_db.host_name", "(none)"), "h", "included");
        cf_config_free(c);

        (void)spill("cf_fold2.json", "{\"H\": 1,\n \"h\": 2}");
        b = cf_build(NULL);
        (void)cf_builder_file_with(b, NULL, CF_RANK_USER_FILE, "cf_fold.json", &o);
        check(cf_builder_create(b, &g_err) == NULL, "a clash in an included file");
        has(g_err.message, "cf_fold2.json:1:", "whose place it is");
        cf_error_clear(&g_err);
        (void)remove("cf_fold2.json");
    }
#endif
#if CF_WITH_WRITEBACK
    {
        cf_file_source_options o;
        cf_builder*            b = cf_build(NULL);

        cf_file_source_options_init(&o);
        o.writable = CF_TRUE;
        o.flags    = FOLD;
        (void)cf_builder_file_with(b, NULL, CF_RANK_USER_FILE, "cf_fold.json", &o);
        check(cf_builder_create(b, &g_err) == NULL && g_err.code == CF_E_CAPABILITY,
              "an overrides file keeps its names");
        has(g_err.message, "CF_FOLD_NAMES", "and says why");
        cf_error_clear(&g_err);
    }
#endif
    (void)remove("cf_fold.json");
}
#endif
#endif /* CF_WITH_JSON */

int main(void) {
    test_rule();
    test_formats();
    test_clashes();
#if CF_WITH_JSON
    test_sources();
    test_memory();
    test_deep_names();
#if CF_WITH_YAML
    test_merge_key();
#endif
#if !(defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE)
    test_files();
#endif
#endif
    cf_error_clear(&g_err);
    return cf_test_done();
}
