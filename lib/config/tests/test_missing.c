/*
 * test_missing.c - what is not there: a source or a key that nobody gives, how loud
 * that is, and a program that answers for it (D-332).
 */
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

/* A check named by its line. */
#define NAMED(n) "line " #n
#define LINE(n) NAMED(n)
#define WHERE LINE(__LINE__)

typedef struct heard {
    int          count;
    cf_log_level level;
    char         event[32];
    char         message[256];
} heard;

static void hear(void* user, const cf_log_event* e) {
    heard* const h = (heard*)user;

    if (strncmp(e->event, "missing-", 8) == 0) {
        ++h->count;
        h->level = e->level;
        (void)cf_fmt(h->event, sizeof h->event, "%s", e->event);
        (void)cf_fmt(h->message, sizeof h->message, "%s", e->message);
    }
}

static cf_bool define(cf_builder* b, const char* key, unsigned flags) {
    cf_def d;

    cf_def_init(&d, CF_TYPE_TEXT, key);
    d.flags = flags;
    return cf_builder_define(b, &d);
}

static cf_builder* start(heard* h) {
    cf_builder* const b = cf_build(NULL);

    (void)memset(h, 0, sizeof *h);
    cf_builder_log(b, hear, h, CF_LOG_DEBUG);
    check(cf_builder_int(b, "server.port", 8080, 1, 65535, 0), WHERE);
    check(define(b, "server.host", 0), WHERE);
    return b;
}

static const cf_pair port[]  = {{"server.port", "9000"}};
static const cf_pair given[] = {{"db.password", "given"}};

#if CF_WITH_JSON
static cf_bool appear(const cf_source* source, cf_keyspace* keys) {
    FILE* file = fopen((const char*)source->ref, "wb");
    int   written;

    (void)keys;
    if (file == NULL) {
        return CF_FALSE;
    }
    written = fputs("{}", file);
    return (fclose(file) == 0 && written >= 0) ? CF_TRUE : CF_FALSE;
}

static void test_source_appears_late(void) {
    static const cf_source_vtable vt = {
        sizeof(cf_source_vtable), "test", appear, NULL, NULL, NULL, NULL};
    static const char path[] = "test_missing_late.json";
    heard             h;
    cf_error          err = CF_ERROR_INIT;
    cf_builder*       b   = start(&h);
    cf_source         source;
    cf_config*        c;

    (void)remove(path);
    (void)memset(&source, 0, sizeof source);
    source.vt   = &vt;
    source.name = "appear";
    source.rank = CF_RANK_USER_FILE + 1;
    source.ref  = path;
    check(cf_builder_file(b, "site", CF_RANK_USER_FILE, path, "json", CF_OPTIONAL),
          WHERE);
    check(cf_builder_missing(b, "site", CF_LOG_ERROR), WHERE);
    check(cf_builder_source(b, &source), WHERE);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_SOURCE, WHERE);
    cf_config_free(c);
    cf_error_clear(&err);
    (void)remove(path);
}

static void test_source(void) {
    heard       h;
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = start(&h);
    cf_config*  c;

    /* Nothing asked for: as before. */
    check(cf_builder_file(b, "site", CF_RANK_USER_FILE, "absent.json", "json",
                          CF_OPTIONAL),
          WHERE);
    c = cf_builder_create(b, &err);
    check(c != NULL && h.count == 0, WHERE);
    cf_config_free(c);

    b = start(&h);
    check(cf_builder_file(b, "site", CF_RANK_USER_FILE, "absent.json", "json",
                          CF_OPTIONAL),
          WHERE);
    check(cf_builder_missing(b, "site", CF_LOG_WARN), WHERE);
    c = cf_builder_create(b, &err);
    check(c != NULL && h.count == 1 && h.level == CF_LOG_WARN, WHERE);
    check_text(h.event, "missing-source", WHERE);
    check_text(h.message, "'absent.json' is not there", WHERE);
    cf_config_free(c);

    b = start(&h);
    check(cf_builder_file(b, "site", CF_RANK_USER_FILE, "absent.json", "json",
                          CF_OPTIONAL),
          WHERE);
    check(cf_builder_missing(b, "absent.json", CF_LOG_ERROR), WHERE);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_SOURCE, WHERE);
    check(strstr(err.message, "absent.json") != NULL, WHERE);
    cf_error_clear(&err);

    /* The level of everything never softens a file that must be there. */
    b = start(&h);
    check(cf_builder_file(b, "site", CF_RANK_USER_FILE, "absent.json", "json", 0),
          WHERE);
    check(cf_builder_missing(b, NULL, CF_MISSING_SILENT), WHERE);
    c = cf_builder_create(b, &err);
    check(c == NULL, WHERE);
    cf_error_clear(&err);
}
#endif

static void test_value(void) {
    heard       h;
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = start(&h);
    cf_config*  c;

    check(cf_builder_missing(b, "server.port", CF_LOG_INFO), WHERE);
    c = cf_builder_create(b, &err);
    check(c != NULL && h.count == 1 && h.level == CF_LOG_INFO, WHERE);
    check_text(h.event, "missing-value", WHERE);
    check_text(h.message, "'server.port' is given by no source; its default is used",
               WHERE);
    cf_config_free(c);

    /* Everything: a key with a default is none of it, unless it is named. */
    b = start(&h);
    check(cf_builder_missing(b, NULL, CF_LOG_WARN), WHERE);
    c = cf_builder_create(b, &err);
    check(c != NULL && h.count == 1, WHERE);
    check_text(h.message, "'server.host' has no value", WHERE);
    cf_config_free(c);

    /* What is named wins over everything, whichever is said first. */
    b = start(&h);
    check(cf_builder_missing(b, "server.host", CF_MISSING_SILENT), WHERE);
    check(cf_builder_missing(b, NULL, CF_LOG_WARN), WHERE);
    c = cf_builder_create(b, &err);
    check(c != NULL && h.count == 0, WHERE);
    cf_config_free(c);

    b = start(&h);
    check(cf_builder_missing(b, "server.port", CF_LOG_ERROR), WHERE);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_REQUIRED, WHERE);
    check_text(err.message, "'server.port' is given by no source", WHERE);
    cf_error_clear(&err);

    /* Given: nothing is said. */
    b = start(&h);
    check(cf_builder_memory(b, "mem", CF_RANK_USER_FILE, port, 1u), WHERE);
    check(cf_builder_missing(b, "server.port", CF_LOG_ERROR), WHERE);
    c = cf_builder_create(b, &err);
    check(c != NULL && h.count == 0, WHERE);
    cf_config_free(c);

    /* A name that is nothing is a mistake of the program. */
    b = start(&h);
    check(cf_builder_missing(b, "server.prot", CF_LOG_WARN), WHERE);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_KEY, WHERE);
    check(strstr(err.message, "server.prot") != NULL, WHERE);
    cf_error_clear(&err);

    check(!cf_builder_missing(NULL, NULL, CF_LOG_WARN), WHERE);
}

static cf_bool answer(void* user, const char* key, char* buf, size_t cap) {
    int* const asked = (int*)user;

    ++*asked;
    if (strcmp(key, "db.password") != 0) {
        return CF_FALSE;
    }
    (void)cf_fmt(buf, cap, "hunter2");
    return CF_TRUE;
}

static void test_ask(void) {
    cf_error    err = CF_ERROR_INIT;
    char        why[512];
    int         asked = 0;
    cf_builder* b     = cf_build(NULL);
    cf_config*  c;

    check(define(b, "db.password", CF_REQUIRED), WHERE);
    check(cf_builder_int(b, "server.port", 8080, 1, 65535, 0), WHERE);
    check(cf_builder_ask(b, answer, &asked), WHERE);
    c = cf_builder_create(b, &err);
    check(c != NULL && asked == 1, WHERE); /* a key with a default is not asked for */
    check_text(cf_get_text(c, "db.password", ""), "hunter2", WHERE);
    (void)cf_explain(c, "db.password", why, sizeof why);
    check(strstr(why, "asked") != NULL && strstr(why, "hunter2") == NULL, WHERE);
    cf_config_free(c);

    /* Given by a source: not asked. */
    asked = 0;
    b     = cf_build(NULL);
    check(define(b, "db.password", CF_REQUIRED), WHERE);
    check(cf_builder_int(b, "server.port", 8080, 1, 65535, 0), WHERE);
    check(cf_builder_ask(b, answer, &asked), WHERE);
    check(cf_builder_memory(b, "mem", CF_RANK_USER_FILE, given, 1u), WHERE);
    c = cf_builder_create(b, &err);
    check(c != NULL && asked == 0, WHERE);
    check_text(cf_get_text(c, "db.password", ""), "given", WHERE);
    cf_config_free(c);

    /* No answer: required as ever. */
    b = cf_build(NULL);
    check(define(b, "db.user", CF_REQUIRED), WHERE);
    check(cf_builder_ask(b, answer, &asked), WHERE);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_REQUIRED, WHERE);
    cf_error_clear(&err);
    check(!cf_builder_ask(NULL, answer, NULL), WHERE);
}

static void test_explain(void) {
    heard            h;
    cf_error         err = CF_ERROR_INIT;
    char             why[256];
    cf_config* const c = cf_builder_create(start(&h), &err);

    check(c != NULL, WHERE);
    (void)cf_explain(c, "server.prot", why, sizeof why);
    check_text(why,
               "server.prot: not defined and not given (did you mean "
               "'server.port'?)\n",
               WHERE);
    (void)cf_explain(c, "elephant", why, sizeof why);
    check_text(why, "elephant: not defined and not given\n", WHERE);
    (void)cf_explain(c, "server.host", why, sizeof why);
    check_text(why, "server.host: defined, and no source gives it a value\n", WHERE);
    cf_config_free(c);
}

int main(void) {
#if CF_WITH_JSON
    /* The files that are not there are named as JSON. */
    test_source();
    test_source_appears_late();
#endif
    test_value();
    test_ask();
    test_explain();
    return cf_test_done();
}
