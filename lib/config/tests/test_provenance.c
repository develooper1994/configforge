/*
 * test_provenance.c - the report of a resolution that is not the library's own
 * (D-345), with what a program has: no internal function. C89.
 */

/* The tests' directory defines CF_INTERNAL_API as 1; a program does not. */
#undef CF_INTERNAL_API
#define CF_INTERNAL_API 0

#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if CF_WITH_REPORT
#include "cf_oom.h" /* only the report is tried without memory */
#endif
#include "cf_test.h"

static void test_refusals(void) {
    cf_provenance* p = cf_provenance_new(NULL);
    cf_report_info i = CF_REPORT_INFO_INIT;
    cf_value       v;
    char           buf[4] = "xx";

    cf_value_int(&v, 1);
    check(p != NULL, "a record");
    check(!cf_provenance_source(NULL, "a", "file", 1), "no record takes no source");
    check(!cf_provenance_source(p, NULL, "file", 1), "a source has a name");
    check(!cf_provenance_source(p, "a", NULL, 1), "and a kind");
    check(cf_provenance_source(p, "a", "file", 1), "and then it is one");
    check(!cf_provenance_source(p, "b", "file", 1), "of a rank of its own");
    check(!cf_provenance_add(NULL, 1, "k", 1, &v, CF_FALSE, NULL), "nor a value");
    check(!cf_provenance_add(p, 1, NULL, 0, &v, CF_FALSE, NULL), "a value has a key");
    check(!cf_provenance_add(p, 1, "a..b", 4, &v, CF_FALSE, NULL), "that is one");
    check(!cf_provenance_add(p, 1, "k", 1, NULL, CF_FALSE, NULL), "and is there");
    check(!cf_provenance_secret(NULL, NULL, 0), "nor a secret");
    check(!cf_provenance_secret(p, "a..b", 4), "a secret's key is one too");
    check(cf_provenance_report(NULL, &i, buf, sizeof buf) == 0u && buf[0] == '\0',
          "no record has no report");
    check(cf_provenance_add(p, 2, "k", 1, &v, CF_FALSE, NULL), "a value first");
    check(cf_provenance_report(p, &i, NULL, 0) == 0u, "whose source was never given");
    cf_provenance_free(p);
    cf_provenance_free(NULL);
}

#if CF_WITH_REPORT
/* The report of two sources, the lower of rank 0 given last. */
static cf_provenance* recorded(const cf_allocator* a) {
    cf_provenance* p = cf_provenance_new(a);
    cf_value       v;
    cf_bool        ok;

    if (p == NULL) {
        return NULL;
    }
    cf_value_text(&v, "8080", 4);
    ok = cf_provenance_add(p, 10, "server.port", 11, &v, CF_TRUE, "base.ini:3");
    cf_value_int(&v, 9000);
    ok = ok && cf_provenance_add(p, 0, "server.port", 11, &v, CF_FALSE, NULL);
    cf_value_text(&v, "hunter2", 7);
    ok = ok && cf_provenance_add(p, 10, "db.password", 11, &v, CF_FALSE, "base.ini:9");
    ok = ok && cf_provenance_secret(p, "db.password", 11) &&
         cf_provenance_secret(p, "db.password", 11);
    ok = ok && cf_provenance_source(p, "base.ini", "file", 10) &&
         cf_provenance_source(p, "flags", "cli", 0);
    if (!ok) {
        cf_provenance_free(p);
        return NULL;
    }
    return p;
}

static char* written(cf_provenance* p, const cf_report_info* i) {
    const size_t n   = cf_provenance_report(p, i, NULL, 0);
    char*        out = (char*)malloc(n + 1u);

    check(out != NULL && n != 0u, "a report has a length");
    if (out != NULL) {
        check(cf_provenance_report(p, i, out, n + 1u) == n && strlen(out) == n,
              "and is written again as long");
    }
    return out;
}

static void test_report(void) {
    cf_provenance* p   = recorded(NULL);
    cf_report_info i   = CF_REPORT_INFO_INIT;
    cf_error       err = CF_ERROR_INIT;
    cf_builder*    b;
    cf_config*     c;
    cf_value       v;
    FILE*          f;
    char*          out;

    i.application = "other";
    out           = written(p, &i);
    if (out == NULL) {
        cf_provenance_free(p);
        return;
    }
    check(strstr(out, "hunter2") == NULL, "a blind report has no secret");
    has(out, "\"application\": { \"name\": \"other\"", "it says whose it is");
    has(out, "base.ini:3", "where a value came from");
    check(strstr(out, "\"base.ini\"") < strstr(out, "\"flags\""),
          "and the sources in the order that they were given");
    free(out);

    cf_value_int(&v, 1);
    check(!cf_provenance_add(p, 0, "late", 4, &v, CF_FALSE, NULL) &&
              !cf_provenance_source(p, "late", "file", 5) &&
              !cf_provenance_secret(p, NULL, 0),
          "a record that was reported takes nothing more");
    cf_provenance_free(p);

    /* The library reads it back: what won is what ranks first. */
    p      = recorded(NULL);
    i.mode = CF_REPORT_FULL;
    out    = written(p, &i);
    cf_provenance_free(p);
    f = fopen("cf_prov.json", "wb");
    if (out == NULL || f == NULL) {
        check(0, "the report is kept in a file");
        if (f != NULL) {
            (void)fclose(f);
        }
        free(out);
        return;
    }
    (void)fputs(out, f);
    (void)fclose(f);
    free(out);
    b = cf_build(NULL);
    check(b != NULL && cf_builder_replay(b, "report", 0, "cf_prov.json", 0u),
          "a report is replayed");
    c = cf_builder_create(b, &err);
    check(c != NULL, err.message);
    if (c != NULL) {
        check(cf_get_int(c, "server.port", 0) == 9000, "with the value that won");
        check(strcmp(cf_get_text(c, "db.password", ""), "hunter2") == 0,
              "and the other");
        cf_config_free(c);
    }
    (void)remove("cf_prov.json");
    cf_error_clear(&err);
}

static void test_all_secret(void) {
    cf_provenance* p = recorded(NULL);
    cf_report_info i = CF_REPORT_INFO_INIT;
    char*          out;

    check(cf_provenance_secret(p, NULL, 0), "every key is a secret");
    out = written(p, &i);
    if (out != NULL) {
        check(strstr(out, "9000") == NULL && strstr(out, "8080") == NULL,
              "so none of the values is there");
        free(out);
    }
    cf_provenance_free(p);
}

static int try_record(void* user, const cf_allocator* a, cf_u64* digest,
                      cf_error* err) {
    cf_report_info i = CF_REPORT_INFO_INIT;
    cf_provenance* p = recorded(a);
    size_t         n = 0;

    (void)user;
    if (p != NULL) {
        n = cf_provenance_report(p, &i, NULL, 0);
        cf_provenance_free(p);
    }
    *digest = (cf_u64)n;
    if (n == 0u) {
        cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for a record");
        return CF_OOM_FAILED;
    }
    return CF_OOM_DONE;
}

static void test_no_room(void) {
    (void)cf_oom_sweep("a record and its report", try_record, NULL);
}
#else
static void test_report(void) {
    cf_provenance* p = cf_provenance_new(NULL);
    cf_report_info i = CF_REPORT_INFO_INIT;

    check(cf_provenance_report(p, &i, NULL, 0) == 0u,
          "a build without reports has none");
    cf_provenance_free(p);
}
static void test_all_secret(void) {
}
static void test_no_room(void) {
}
#endif

int main(void) {
    test_refusals();
    test_report();
    test_all_secret();
    test_no_room();
    return cf_test_done();
}
