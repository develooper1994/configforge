/*
 * test_baked.c - the baked reader over tables written by hand (Y-27, D-208);
 * tests/gen_build reads the ones `gen build` writes.
 */

#include <configforge/cf_baked.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

static const cf_baked_entry entries[] = {
    CF_BAKED_ENTRY("debug", CF_BAKED_BOOL, 1, 0.0, "true", 0u, CF_FALSE, "env",
                   "APP_DEBUG"),
    CF_BAKED_ENTRY("name", CF_BAKED_TEXT, 0, 0.0, "a\000b", 3u, CF_FALSE, "user-file",
                   "a.toml:1:8"),
    CF_BAKED_ENTRY("port", CF_BAKED_INT, 9000, 0.0, "9000", 0u, CF_FALSE, "user-file",
                   "a.toml:2:8"),
    CF_BAKED_ENTRY("ratio", CF_BAKED_REAL, 0, 0.5, "0.5", 0u, CF_FALSE,
                   "a-long-source-name", NULL),
    CF_BAKED_ENTRY("tags.count", CF_BAKED_INT, 0, 0.0, "0", 0u, CF_FALSE, "sys-file",
                   NULL)};

static const cf_baked config = {sizeof(cf_baked), CF_BAKED_VERSION, 5u, entries};

static void test_find(void) {
    static const char* const missing[] = {"", "a", "debugs", "nam", "zzz", "tags"};
    cf_baked                 other     = config;
    size_t                   i;

    for (i = 0; i < 5u; ++i) {
        check(cf_baked_find(&config, entries[i].key) == &entries[i], entries[i].key);
    }
    for (i = 0; i < sizeof missing / sizeof missing[0]; ++i) {
        check(cf_baked_find(&config, missing[i]) == NULL, "a key that is not there");
    }
    check(cf_baked_find(NULL, "port") == NULL, "no configuration");
    check(cf_baked_find(&config, NULL) == NULL, "no key");
    other.version = CF_BAKED_VERSION + 1u;
    check(cf_baked_find(&other, "port") == NULL, "another version's tables");
    other.version = CF_BAKED_VERSION;
    other.size    = 0;
    check(cf_baked_find(&other, "port") == NULL, "another layout's tables");
    other       = config;
    other.count = 0;
    check(cf_baked_find(&other, "port") == NULL, "an empty configuration");
}

static void test_get(void) {
    cf_i64      i = 7;
    cf_bool     b = CF_FALSE;
    const char* s = NULL;

    check(cf_baked_get_int(&config, "port", &i) && i == 9000, "an integer");
    check(cf_baked_get_bool(&config, "debug", &b) && b, "a boolean");
    check(cf_baked_get_text(&config, "name", &s) && memcmp(s, "a\000b", 4) == 0,
          "a text");
    check(!cf_baked_get_int(&config, "debug", &i) && i == 9000,
          "another type is no integer, and nothing is written");
    check(!cf_baked_get_bool(&config, "port", &b), "nor a boolean");
    check(!cf_baked_get_text(&config, "port", &s), "nor a text");
    check(!cf_baked_get_int(&config, "no", &i), "a key that is not there");
    check(!cf_baked_get_int(&config, "port", NULL), "nowhere to write");
#if CF_WITH_REAL
    {
        double d = 0.0;

        check(cf_baked_get_real(&config, "ratio", &d) && d > 0.4 && d < 0.6, "a real");
        check(!cf_baked_get_real(&config, "port", &d), "an integer is no real");
    }
#endif
}

static void test_explain(void) {
    static const char want[] =
        "port = 9000  (int)\n"
        "  user-file   9000                  selected   a.toml:2:8 (baked at build "
        "time)\n";
    char   buf[256];
    char   small[8];
    size_t n = cf_baked_explain(&config, "port", NULL, 0);

    check(n == sizeof want - 1u, "explain measures");
    check(cf_baked_explain(&config, "port", buf, sizeof buf) == n &&
              strcmp(buf, want) == 0,
          "explain writes what it measured");
    check(cf_baked_explain(&config, "port", small, sizeof small) == n &&
              strcmp(small, "port = ") == 0,
          "a small buffer has what fits");
    check(cf_baked_explain(&config, "no", buf, sizeof buf) == 0 && buf[0] == '\0',
          "no key, no text");
    (void)cf_baked_explain(&config, "ratio", buf, sizeof buf);
    check(strstr(buf, "a-long-source-name 0.5 ") != NULL &&
              strstr(buf, "selected (baked") != NULL,
          "a wide source, and a value with no place");
}

/* As cf_explain shows it; the getters still give it. */
static void test_secret(void) {
    static const cf_baked_entry hidden[] = {
        CF_BAKED_ENTRY("pin", CF_BAKED_INT, 4321, 0.0, "4321", 0u, CF_TRUE, "env",
                       NULL),
        CF_BAKED_ENTRY("token", CF_BAKED_TEXT, 0, 0.0, "abcdefghijkl", 12u, CF_TRUE,
                       "env", "APP_TOKEN")};
    cf_baked    b = config;
    char        buf[256];
    const char* s = NULL;

    b.count   = 2u;
    b.entries = hidden;
    (void)cf_baked_explain(&b, "pin", buf, sizeof buf);
    check(strstr(buf, "4321") == NULL &&
              strstr(buf, "pin = <sensitive>  (int)\n") == buf,
          "a sensitive number is not shown");
    (void)cf_baked_explain(&b, "token", buf, sizeof buf);
    check(strstr(buf, "abc") == NULL &&
              strstr(buf, "token = <sensitive, 12 bytes>  (text)\n") == buf,
          "nor a text, only its length");
    check(cf_baked_get_text(&b, "token", &s) && strcmp(s, "abcdefghijkl") == 0,
          "the program reads it");
}

int main(void) {
    test_find();
    test_get();
    test_explain();
    test_secret();
    return cf_test_done();
}
