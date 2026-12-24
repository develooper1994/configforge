/* test_explain.c - the feature the library exists for. */
#include "configforge/cf_explain.h"
#include "configforge/configforge.h"
#include <stdio.h>
#include <string.h>

#include "cf_test.h"

/* cf_where: the place of the value that won, for a program's own refusal. */
static void test_where(void) {
    static char  a0[]   = "myapp";
    static char  a1[]   = "--c=3";
    static char* argv[] = {a0, a1, NULL};
    cf_error     err    = CF_ERROR_INIT;
    cf_builder*  b      = cf_build(NULL);
    cf_config*   c;

    if (cf_has_feature("ini")) {
        cf_builder_document(b, "a.ini", CF_RANK_USER_FILE, "a = 1\nc = 1\n", 12, "ini",
                            0);
    }
    cf_builder_cli(b, "cli", CF_RANK_CLI, 2, argv);
    cf_builder_int(b, "d", 4, 0, 0, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "a configuration of three sources");
    check_text(cf_where(c, "c"), "argv[1]", "an option is its place");
    check_text(cf_where(c, "d"), "default", "a source without places is named");
    if (cf_has_feature("ini")) {
        check_text(cf_where(c, "a"), "a.ini:1:1", "a file's line");
    }
    check(cf_where(c, "nosuch") == NULL && cf_where(c, NULL) == NULL &&
              cf_where(NULL, "a") == NULL,
          "nothing is nowhere");
    cf_config_free(c);
}

int main(void) {
    static cf_pair defaults[] = {{"server.port", "8080"}, {"server.host", "0.0.0.0"}};
    static char    e0[]       = "MYAPP_SERVER__PORT=9090";
    static char    a0[]       = "myapp";
    static char*   env[]      = {e0, NULL};
    static char*   argv[]     = {a0, NULL};

    cf_arena*        ar = cf_arena_new(NULL, 0);
    cf_source        def, e, c;
    const cf_source* list[3];
    cf_source_view   sv;
    cf_keyspace      ks;
    static char      buf[2048];
    size_t           n;

    cf_ks_init(&ks, ar, 8);
    cf_source_cli(&c, "cli", CF_RANK_CLI, 1, argv);
    cf_source_env(&e, "env", CF_RANK_ENV, "MYAPP_", env);
    cf_source_memory(&def, "default", CF_RANK_DEFAULT, defaults, 2);
    cf_source_load(&c, &ks);
    cf_source_load(&e, &ks);
    cf_source_load(&def, &ks);
    cf_ks_resolve(&ks);
    cf_ks_infer_untyped(&ks);

    list[0]  = &c;
    list[1]  = &e;
    list[2]  = &def;
    sv.items = list;
    sv.count = 3;

    n = cf_ks_explain(&ks, &sv, "server.port", 11, buf, sizeof buf);
    check(n > 0, "explain produces output");
    printf("%s", buf);

    has(buf, "server.port = 9090", "shows the resolved value");
    has(buf, "(int)", "shows the type");
    has(buf, "env", "names the winning source");
    has(buf, "selected", "marks the winner");
    has(buf, "MYAPP_SERVER__PORT", "shows where to change it");
    has(buf, "8080", "keeps the losing candidate");
    has(buf, "shadowed", "says why it lost");

    /* Sizing by calling with no buffer must agree with the real run. */
    check(cf_ks_explain(&ks, &sv, "server.port", 11, NULL, 0) == n,
          "length is reported without a buffer");

    check(cf_ks_explain(&ks, &sv, "no.such.key", 11, buf, sizeof buf) == 0,
          "absent key explains nothing");

    /* Truncation must terminate rather than run over. */
    {
        char   small[16];
        size_t big = cf_ks_explain(&ks, &sv, "server.port", 11, small, sizeof small);
        check(big == n, "truncated call still reports full length");
        check(small[sizeof small - 1] == '\0', "truncated output terminates");
    }

    n = cf_ks_inspect(&ks, &sv, buf, sizeof buf);
    check(n > 0, "inspect produces output");
    has(buf, "server.host", "inspect covers every key");
    /* The cli source is configured and supplied nothing. That is
       usually benign - a command line with no options - but it is also
       what a misspelled prefix looks like, so it gets a quiet line. */
    has(buf, "source 'cli' supplied nothing", "empty source is reported");

    /* The dangerous case is different and must not be conflated with
       it: a source that supplied values and won none of them means
       someone is editing something that has no effect. */
    {
        static cf_pair   dead_pairs[] = {{"server.port", "1"}, {"server.host", "x"}};
        cf_arena*        a2           = cf_arena_new(NULL, 0);
        cf_keyspace      k2;
        cf_source        hi, lo;
        const cf_source* l2[2];
        cf_source_view   v2;
        static char      b2[2048];

        cf_ks_init(&k2, a2, 8);
        cf_source_memory(&hi, "override", 0, defaults, 2);
        cf_source_memory(&lo, "user-file", 20, dead_pairs, 2);
        cf_source_load(&hi, &k2);
        cf_source_load(&lo, &k2);
        cf_ks_resolve(&k2);
        cf_ks_infer_untyped(&k2);

        l2[0]    = &hi;
        l2[1]    = &lo;
        v2.items = l2;
        v2.count = 2;
        cf_ks_inspect(&k2, &v2, b2, sizeof b2);

        has(b2, "user-file", "shadowed source named");
        has(b2, "supplied 2 values and won none", "shadowed source reported");
        has(b2, "every one is shadowed", "and why it matters");
        cf_arena_free(a2);
    }

    /* A source name and a value as wide as their columns still leave a
       space before the next: "features.inifalse" was nobody's column. */
    {
        static cf_pair   wide[] = {{"flag", "abcdefghijklmnopqrstuv"}};
        cf_arena*        a3     = cf_arena_new(NULL, 0);
        cf_keyspace      k3;
        cf_source        s3;
        const cf_source* l3[1];
        cf_source_view   v3;
        static char      b3[1024];

        cf_ks_init(&k3, a3, 4);
        cf_source_memory(&s3, "features.ini", 20, wide, 1);
        cf_source_load(&s3, &k3);
        cf_ks_resolve(&k3);
        l3[0]    = &s3;
        v3.items = l3;
        v3.count = 1;
        cf_ks_explain(&k3, &v3, "flag", 4, b3, sizeof b3);
        has(b3, "  features.ini \"",
            "a name as wide as its column is followed by a space");
        has(b3, "uv\" selected", "and so is a value as wide as its column");
        cf_arena_free(a3);
    }

    cf_arena_free(ar);
    test_where();
    return cf_test_done();
}
