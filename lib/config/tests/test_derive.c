/*
 * test_derive.c - changing a value without mutating a snapshot.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

static char  a0[]     = "prog";
static char  a1[]     = "--server.port=8080";
static char* g_argv[] = {a0, a1, NULL};
static char  e0[]     = "MYAPP_SERVER__HOST=10.0.0.1";
static char* g_env[]  = {e0, NULL};

static cf_config* build(cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_cli(b, "cli", CF_RANK_CLI, 2, g_argv);
    cf_builder_env(b, "env", CF_RANK_ENV, "MYAPP_", g_env);
    cf_builder_int(b, "server.port", 1234, 1, 65535, 0);
    cf_builder_text(b, "server.host", "0.0.0.0", 0);
    cf_builder_text(b, "log.level", "info", 0);
    return cf_builder_create(b, err);
}

static void test_derive(void) {
    static const cf_pair change[] = {{"server.port", "9000"}};
    cf_error             err      = CF_ERROR_INIT;
    cf_config*           base     = build(&err);
    cf_config*           next;
    static char          buf[4096];

    check(base != NULL, "builds");
    if (base == NULL) {
        printf("  %s\n", err.message);
        return;
    }

    next = cf_derive(base, "runtime", change, 1, &err);
    check(next != NULL, "derives");
    if (next == NULL) {
        printf("  %s\n", err.message);
        cf_config_free(base);
        return;
    }

    check(cf_get_int(next, "server.port", 0) == 9000, "the new value");
    /* The original is unchanged, which is the whole reason a snapshot is
       immutable: a reader holding it does not have it move underneath
       them. */
    check(cf_get_int(base, "server.port", 0) == 8080, "and the old one is");
    check(cf_digest(base) != cf_digest(next), "two different configurations");

    /* Everything nobody touched came across, at the rank it had. */
    check(strcmp(cf_get_text(next, "server.host", ""), "10.0.0.1") == 0,
          "the environment's value survived");
    check(strcmp(cf_get_text(next, "log.level", ""), "info") == 0,
          "and so did the default");
    check(cf_count(next) == cf_count(base), "same keys, no more and no fewer");

    /* Provenance survives, which is the question people ask right after
       changing a setting: what was it before, and where did that come
       from. */
    cf_explain(next, "server.port", buf, sizeof buf);
    has(buf, "runtime", "the new value names its source");
    has(buf, "9000", "and its value");
    has(buf, "8080", "the displaced value is still in the chain");
    has(buf, "argv[1]", "with where it originally came from");
    has(buf, "shadowed", "marked as having lost");

    /* Independent: freeing one does not disturb the other. */
    cf_config_free(base);
    check(cf_get_int(next, "server.port", 0) == 9000,
          "the derived configuration outlives the one it came from");
    cf_explain(next, "server.host", buf, sizeof buf);
    has(buf, "10.0.0.1", "including its inherited text");
    cf_config_free(next);
}

/* Deriving keeps the contract, or it would accept what the original
   refused. */
static void test_contract_travels(void) {
    static const cf_pair bad[]     = {{"server.port", "99999"}};
    static const cf_pair unknown[] = {{"nonesuch.key", "1"}};
    cf_error             err       = CF_ERROR_INIT;
    cf_config*           base      = build(&err);
    cf_config*           next;

    if (base == NULL) {
        check(0, "builds");
        return;
    }
    next = cf_derive(base, "runtime", bad, 1, &err);
    check(next == NULL, "a value outside the range is refused");
    check(err.code == CF_E_VALIDATE, "as a validation error");
    has(err.message, "65535", "naming the bound");

    /* The unknown-key policy travels too. The base ignores them, so the
       derived one must, or the same program would behave differently
       after a setting changed. */
    next = cf_derive(base, "runtime", unknown, 1, &err);
    check(next != NULL, "an unknown key follows the inherited policy");
    if (next != NULL) {
        cf_config_free(next);
    }
    cf_config_free(base);
}

static void test_derive_chain(void) {
    static const cf_pair one[] = {{"server.port", "9000"}};
    static const cf_pair two[] = {{"server.port", "9001"}};
    cf_error             err   = CF_ERROR_INIT;
    cf_config*           a     = build(&err);
    cf_config*           b;
    cf_config*           c;
    static char          buf[4096];

    if (a == NULL) {
        check(0, "builds");
        return;
    }
    b = cf_derive(a, "first", one, 1, &err);
    c = (b != NULL) ? cf_derive(b, "second", two, 1, &err) : NULL;
    check(c != NULL, "deriving from a derived configuration");
    if (c == NULL) {
        cf_config_free(a);
        return;
    }
    check(cf_get_int(c, "server.port", 0) == 9001, "the latest value wins");

    /* The chain grows rather than collapsing: three answers to "where
       did this come from" are better than one. */
    cf_explain(c, "server.port", buf, sizeof buf);
    has(buf, "9001", "the newest");
    has(buf, "9000", "the one before it");
    has(buf, "8080", "and the one the command line gave");

    cf_config_free(a);
    cf_config_free(b);
    cf_config_free(c);
}

/* A configuration built in a caller's buffer has no allocator to
   borrow, and falling back to malloc is the one thing a target with no
   heap cannot survive. */
static void test_fixed_arena(void) {
    static const cf_pair change[] = {{"server.port", "9000"}};
    static char          buf1[1 << 16];
    static char          buf2[1 << 16];
    cf_arena*            ar  = cf_arena_fixed(buf1, sizeof buf1);
    cf_builder*          b   = cf_build_in(ar);
    cf_error             err = CF_ERROR_INIT;
    cf_config*           base;
    cf_config*           next;

    cf_builder_cli(b, "cli", CF_RANK_CLI, 2, g_argv);
    cf_builder_int(b, "server.port", 1234, 1, 65535, 0);
    base = cf_builder_create(b, &err);
    if (base == NULL) {
        check(0, "builds in a fixed arena");
        return;
    }

    check(cf_derive(base, "runtime", change, 1, &err) == NULL,
          "deriving without an arena is refused");
    check(err.code == CF_E_CAPABILITY, "as a capability limit");
    has(err.message, "cf_derive_in", "pointing at the call that works");

    next = cf_derive_in(base, cf_arena_fixed(buf2, sizeof buf2), "runtime", change, 1,
                        &err);
    check(next != NULL, "and deriving into one works");
    if (next != NULL) {
        check(cf_get_int(next, "server.port", 0) == 9000, "with the new value");
        cf_config_free(next);
    }
    cf_config_free(base);
}

static size_t occurrences(const char* hay, const char* needle) {
    size_t      n = 0;
    const char* p = hay;
    while ((p = strstr(p, needle)) != NULL) {
        ++n;
        p += strlen(needle);
    }
    return n;
}

/* A derived configuration explains itself as the original did. It used
   to know only "inherited" and the new source: explain() said "?" for
   the command line, listed the default twice, and a key whose policy
   names the environment lost its value, because no source called "env"
   was left to have supplied it. Found by examples/c/runtime.c. */
static void test_names_survive(void) {
    static const char* const only_env[] = {"env", NULL};
    static const cf_pair     first[]    = {{"server.port", "9000"}};
    static const cf_pair     second[]   = {{"server.port", "9100"}};
    static char              buf[4096];
    cf_error                 err = CF_ERROR_INIT;
    cf_builder*              b   = cf_build(NULL);
    cf_config*               base;
    cf_config*               once;
    cf_config*               twice;
    cf_def                   d;

    cf_builder_cli(b, "cli", CF_RANK_CLI, 2, g_argv);
    cf_builder_env(b, "env", CF_RANK_ENV, "MYAPP_", g_env);
    cf_builder_int(b, "server.port", 1234, 1, 65535, 0);
    cf_def_init(&d, CF_TYPE_TEXT, "server.host");
    d.policy = only_env;
    cf_builder_define(b, &d);
    cf_builder_text(b, "log.level", "info", 0);
    base = cf_builder_create(b, &err);
    check(base != NULL, "a base with a policy builds");
    if (base == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    once  = cf_derive(base, "admin", first, 1, &err);
    twice = (once != NULL) ? cf_derive(once, "admin", second, 1, &err) : NULL;
    check(twice != NULL, "derives twice");
    if (twice == NULL) {
        printf("  %s\n", err.message);
        cf_config_free(once);
        cf_config_free(base);
        return;
    }

    cf_explain(twice, "server.port", buf, sizeof buf);
    check(strstr(buf, "  ?") == NULL, "every candidate names its source");
    has(buf, "  cli ", "the command line is still the command line");
    check(occurrences(buf, "  default ") == 1, "the default appears once");
    check(cf_get_int(twice, "server.port", 0) == 9100, "the later change wins");

    check(strcmp(cf_get_text(twice, "server.host", ""), "10.0.0.1") == 0,
          "a key the environment may set keeps the environment's value");

    cf_explain(twice, "log.level", buf, sizeof buf);
    check(occurrences(buf, "admin") == 1, "a source derived from twice is listed once");

    cf_config_free(twice);
    cf_config_free(once);
    cf_config_free(base);
}

/* The change's source name is the derived configuration's to keep: a
   caller naming it from a buffer it then reuses - a request handler, a
   Rust String - must not leave every explain() pointing at whatever the
   buffer holds next. */
static void test_name_is_copied(void) {
    static const cf_pair pairs[] = {{"server.port", "9000"}};
    static char          buf[2048];
    char                 who[32];
    cf_error             err = CF_ERROR_INIT;
    cf_builder*          b   = cf_build(NULL);
    cf_config*           base;
    cf_config*           d;

    cf_builder_int(b, "server.port", 1234, 1, 65535, 0);
    base = cf_builder_create(b, &err);
    if (base == NULL) {
        check(0, "the base builds");
        return;
    }
    strcpy(who, "operator");
    d = cf_derive(base, who, pairs, 1, &err);
    strcpy(who, "XXXXXXXX");
    check(d != NULL, "derives");
    if (d != NULL) {
        cf_explain(d, "server.port", buf, sizeof buf);
        has(buf, "  operator ", "the source keeps the name it was given");
        check(strstr(buf, "XXXX") == NULL, "not whatever the buffer holds now");
    }
    cf_config_free(d);
    cf_config_free(base);
}

/* Two sources may share a rank. A derived configuration, its report and a
   diff still name the one each value came from, a policy still asks that
   one, and a change added twice keeps its own name. */
static void test_same_rank_sources(void) {
    static const char* const only_site[] = {"site", NULL};
    static const cf_pair     base_kv[]   = {{"a.name", "n"}};
    static const cf_pair     site_kv[]   = {{"a.host", "h"}, {"a.zone", "z"}};
    static const cf_pair     first[]     = {{"a.port", "1"}};
    static const cf_pair     second[]    = {{"a.host", "h2"}};
    static char              buf[8192];
    cf_error                 err = CF_ERROR_INIT;
    cf_builder*              b   = cf_build(NULL);
    cf_config*               base;
    cf_config*               once;
    cf_config*               twice;
    cf_config*               without;
    cf_def                   d;

    cf_builder_memory(b, "base", CF_RANK_USER_FILE, base_kv, 1);
    cf_builder_memory(b, "site", CF_RANK_USER_FILE, site_kv, 2);
    cf_def_init(&d, CF_TYPE_TEXT, "a.zone");
    d.policy = only_site;
    cf_builder_define(b, &d);
    base = cf_builder_create(b, &err);
    if (base == NULL) {
        check(0, "the shared-rank base builds");
        return;
    }
    once  = cf_derive(base, "set", first, 1, &err);
    twice = (once != NULL) ? cf_derive(once, "set", second, 1, &err) : NULL;
    check(twice != NULL, "derives twice from a shared rank");
    if (twice != NULL) {
        cf_explain(twice, "a.zone", buf, sizeof buf);
        has(buf, "site        \"z\"                   selected",
            "an inherited value keeps its source");
        check(strcmp(cf_get_text(twice, "a.zone", "?"), "z") == 0,
              "and the policy naming that source still admits it");
        cf_explain(twice, "a.port", buf, sizeof buf);
        has(buf, "set         1                     selected",
            "an earlier change is the change's own");
        cf_inspect(twice, buf, sizeof buf);
        lacks(buf, "note: source 'base'", "base is not called empty");
#if CF_WITH_REPORT
        cf_report(twice, NULL, buf, sizeof buf);
        has(buf, "{ \"source\": \"site\", \"present\": true, \"value\": \"z\"",
            "the report names the source of an inherited value");
#endif
        cf_diff_text(base, twice, buf, sizeof buf);
        has(buf, "(set", "a diff names the change");
    }
    b = cf_build(NULL);
    cf_builder_memory(b, "base", CF_RANK_USER_FILE, base_kv, 1);
    without = cf_builder_create(b, &err);
    if (without != NULL) {
        cf_diff_text(without, base, buf, sizeof buf);
        has(buf, "a.host: added, \"h\" (site",
            "a diff names the source, not the first of its rank");
    }
    cf_config_free(without);
    cf_config_free(twice);
    cf_config_free(once);
    cf_config_free(base);
}

int main(void) {
    test_derive();
    test_names_survive();
    test_name_is_copied();
    test_same_rank_sources();
    test_contract_travels();
    test_derive_chain();
    test_fixed_arena();

    return cf_test_done();
}
