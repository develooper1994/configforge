/*
 * test_diag.c - cf_builder_errors (Y-28, D-209): every error of a build with
 * its place, none that is only another's echo, and the warnings.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

typedef struct heard {
    int  errors;
    int  warnings;
    char text[4096]; /* "<severity> <key>|<source>|<message>\n" each */
} heard;

static heard    got;
static cf_error err = CF_ERROR_INIT;

static void hear(const cf_error* e, int severity, void* user) {
    heard* h  = (heard*)user;
    size_t at = strlen(h->text);

    if (severity == (int)CF_LOG_ERROR) {
        ++h->errors;
    } else if (severity == (int)CF_LOG_WARN) {
        ++h->warnings;
    }
    (void)cf_fmt(h->text + at, sizeof h->text - at, "%d %s|%s|%s\n", severity, e->key,
                 e->source, e->message);
}

static cf_builder* contract(cf_bool collect, cf_bool handler) {
    cf_builder*      b = cf_build(NULL);
    cf_def           tags;
    cf_error_options o;

    cf_error_options_init(&o);
    check(o.size == sizeof o && !o.collect && o.handler == NULL && o.user == NULL,
          "the options' defaults");
    o.collect = collect;
    if (handler) {
        o.handler = hear;
        o.user    = &got;
    }
    check(cf_builder_errors(b, &o), "the options are taken");
    cf_builder_int(b, "port", 80, 1, 65535, 0);
    cf_builder_int(b, "low", 1, 0, 9, 0);
    cf_builder_int(b, "high", 2, 0, 9, 0);
    cf_builder_text(b, "name", NULL, CF_REQUIRED);
    cf_builder_text(b, "secret", NULL, CF_SENSITIVE);
    cf_builder_int(b, "pin", 0, 0, 9999, CF_SENSITIVE);
    cf_builder_text(b, "a", NULL, 0);
    cf_builder_text(b, "b", NULL, 0);
    cf_builder_text(b, "c", NULL, 0);
    cf_def_init(&tags, CF_TYPE_INT, "tags");
    tags.list_mode = CF_LIST_REPLACE;
    check(cf_builder_define(b, &tags), "a list");
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    memset(&got, 0, sizeof got);
    return b;
}

static cf_config* made(cf_builder* b) {
    cf_error_clear(&err);
    return cf_builder_create(b, &err);
}

static void expect(int errors, int warnings, const char* text, const char* what) {
    cf_bool ok =
        got.errors == errors && got.warnings == warnings && strcmp(got.text, text) == 0;

    check(ok, what);
    if (!ok) {
        printf("  %d errors, %d warnings:\n%s", got.errors, got.warnings, got.text);
    }
}

static const cf_pair bad[] = {
    {"port", "70000"}, {"prt", "1"}, {"pin", "hunter2"}, {"low", "x"}};

static void test_first(void) {
    cf_builder* b = contract(CF_FALSE, CF_TRUE);
    cf_config*  c;

    cf_builder_memory(b, "args", CF_RANK_CLI, bad, 4);
    c = made(b);
    check(c == NULL && err.code == CF_E_VALIDATE, "without collect: refused");
    check(got.errors == 1 && got.warnings == 0 && strstr(got.text, err.message) != NULL,
          "without collect: the handler hears the one that stopped it");

    b = cf_build(NULL);
    cf_builder_int(b, "port", 80, 1, 65535, 0);
    cf_builder_memory(b, "args", CF_RANK_CLI, bad, 1);
    memset(&got, 0, sizeof got);
    c = made(b);
    check(c == NULL && got.errors == 0, "without options: the error only");
}

static void test_every(void) {
    static const cf_pair two[]   = {{"port", "0"}, {"name", "n"}};
    static const cf_pair chain[] = {
        {"name", "n"}, {"a", "${b}"}, {"b", "${c}"}, {"c", "${nothing}"}};
    cf_builder* b = contract(CF_TRUE, CF_TRUE);
    cf_config*  c;

    cf_builder_memory(b, "args", CF_RANK_CLI, bad, 4);
    cf_builder_memory(b, "env", CF_RANK_ENV, two, 2);
    c = made(b);
    check(c == NULL && err.code == CF_E_VALIDATE && strcmp(err.key, "low") == 0,
          "collect: the build fails, with the first");
    check(got.errors == 5 && strstr(got.text, "40 prt|") != NULL &&
              strstr(got.text, "unknown key 'prt'; did you mean 'port'?") != NULL,
          "collect: every key's error, and each source's");
    check(strstr(got.text, "hunter2") == NULL, "collect: no secret");

    /* A required key is missed only when nothing tried to give it. */
    b = contract(CF_TRUE, CF_TRUE);
    cf_builder_memory(b, "args", CF_RANK_CLI, bad, 1);
    c = made(b);
    check(c == NULL && got.errors == 2 &&
              strstr(got.text, "'name' is required and has no value") != NULL,
          "collect: a missing key beside a refused one");

    /* What a reference needs has failed: once, and it is no circle. */
    b = contract(CF_TRUE, CF_TRUE);
    cf_builder_memory(b, "args", CF_RANK_CLI, chain, 4);
    c = made(b);
    check(c == NULL && got.errors == 1 && strstr(got.text, "lead back") == NULL,
          "collect: one error for a chain of references");

    b = contract(CF_TRUE, CF_FALSE);
    cf_builder_memory(b, "args", CF_RANK_CLI, bad, 4);
    c = made(b);
    check(c == NULL && strcmp(err.key, "low") == 0, "collect with no handler");
}

static void test_good(void) {
    static const cf_pair good[] = {{"name", "n"}, {"tags.count", "0"}};
    cf_builder*          b      = contract(CF_TRUE, CF_TRUE);
    cf_config*           c;

    cf_builder_memory(b, "args", CF_RANK_CLI, good, 2);
    c = made(b);
    check(c != NULL, "good: created");
    if (c == NULL) {
        printf("  %s\n", err.message);
    }
    expect(0, 0, "", "good: nothing is said");
    cf_config_free(c);
}

/* References and relations: one error for one fault. */
static void test_no_echo(void) {
    static const cf_pair ring[]  = {{"name", "n"},
                                    {"a", "${b}"},
                                    {"b", "${a}"},
                                    {"c", "x${a}"},
                                    {"secret", "${none}"}};
    static const cf_pair low[]   = {{"name", "n"}, {"low", "5"}, {"high", "3"}};
    static const cf_pair broke[] = {{"name", "n"}, {"low", "5"}, {"high", "33"}};
    static const char*   least[] = {"low"};
    static const char*   needs[] = {"b"};
    cf_builder*          b       = contract(CF_TRUE, CF_TRUE);

    cf_builder_memory(b, "args", CF_RANK_CLI, ring, 5);
    check(made(b) == NULL, "a ring: refused");
    check(got.errors == 2 && strstr(got.text, "40 a|") != NULL &&
              strstr(got.text, "40 secret|") != NULL,
          "a ring is one error, and what reads it none");
    if (got.errors != 2) {
        printf("%s", got.text);
    }

    b = contract(CF_TRUE, CF_TRUE);
    check(cf_builder_relation(b, CF_REL_AT_LEAST, "high", least, 1, NULL, &err) &&
              cf_builder_relation(b, CF_REL_REQUIRES, "low", needs, 1, NULL, &err),
          "two relations");
    cf_builder_memory(b, "args", CF_RANK_CLI, low, 3);
    check(made(b) == NULL, "relations: refused");
    check(got.errors == 2 && strstr(got.text, "must be at least") != NULL &&
              strstr(got.text, "requires 'b'") != NULL,
          "relations: each that is broken");

    b = contract(CF_TRUE, CF_TRUE);
    check(cf_builder_relation(b, CF_REL_AT_LEAST, "high", least, 1, NULL, &err),
          "a relation");
    cf_builder_memory(b, "args", CF_RANK_CLI, broke, 3);
    check(made(b) == NULL && got.errors == 1 && strncmp(got.text, "40 high|", 8) == 0,
          "a relation of a refused key is not asked");
}

static void test_lists(void) {
    static const cf_pair short_[] = {
        {"name", "n"}, {"tags.count", "3"}, {"tags.0", "1"}};
    static const cf_pair wrong[] = {{"name", "n"},
                                    {"tags.count", "2"},
                                    {"tags.0", "1"},
                                    {"tags.1", "x"},
                                    {"port", "0"}};
    cf_builder*          b       = contract(CF_TRUE, CF_TRUE);

    cf_builder_memory(b, "args", CF_RANK_CLI, short_, 3);
    check(made(b) == NULL && got.errors == 1 && strcmp(err.key, "tags") == 0,
          "a list shorter than its count");
    b = contract(CF_TRUE, CF_TRUE);
    cf_builder_memory(b, "args", CF_RANK_CLI, wrong, 5);
    check(made(b) == NULL && got.errors == 2 && strstr(got.text, "40 tags|") != NULL,
          "an element refused is the element's error only");
    if (got.errors != 2) {
        printf("%s", got.text);
    }
}

static void test_warnings(void) {
    static const cf_pair old[]  = {{"name", "n"}, {"was", "1"}};
    static const cf_pair both[] = {{"name", "n"}, {"was", "1"}, {"port", "0"}};
    cf_builder*          b      = contract(CF_TRUE, CF_TRUE);
    cf_config*           c;

    cf_builder_text(b, "was", NULL, CF_DEPRECATED);
    cf_builder_memory(b, "args", CF_RANK_CLI, old, 2);
    c = made(b);
    check(c != NULL, "a deprecated key: created");
    expect(0, 1, "30 was|args|'was' is deprecated\n", "a deprecated key: a warning");
    cf_config_free(c);

    b = contract(CF_TRUE, CF_TRUE);
    cf_builder_text(b, "was", NULL, CF_DEPRECATED);
    cf_builder_memory(b, "args", CF_RANK_CLI, both, 3);
    check(made(b) == NULL && got.errors == 1 && got.warnings == 1,
          "a warning beside an error");
}

static void test_definition(void) {
    cf_builder*      b = contract(CF_TRUE, CF_TRUE);
    cf_error_options o;

    cf_builder_int(b, "port", 1, 1, 2, 0); /* twice */
    check(made(b) == NULL && got.errors == 1 && err.code == CF_E_DEFINITION,
          "a contract that is wrong stops the build, and is heard");

    cf_error_options_init(&o);
    check(!cf_builder_errors(NULL, &o), "no builder");
    b      = cf_build(NULL);
    o.size = sizeof o.size;
    check(!cf_builder_errors(b, &o), "options of another layout");
    check(cf_builder_errors(b, NULL), "NULL takes them back");
    cf_error_options_init(NULL);
    cf_builder_abort(b);
}

#if CF_WITH_JSON
static void test_sources(void) {
    static const char cut[]  = "{\"port\": 0,\n \"low\": }";
    static const char also[] = "{\n\"high\": 77, \"nme\": 1}";
    cf_builder*       b      = contract(CF_TRUE, CF_TRUE);

    cf_builder_file(b, "gone", CF_RANK_SYS_FILE, "cf-diag-no-such.json", NULL, 0);
    (void)cf_builder_document(b, "cut", CF_RANK_USER_FILE, cut, sizeof cut - 1, "json",
                              0);
    (void)cf_builder_document(b, "also", CF_RANK_SYS_DROPIN, also, sizeof also - 1,
                              "json", 0);
    check(made(b) == NULL && err.code == CF_E_SOURCE, "sources: refused");
    check(got.errors >= 4 && strstr(got.text, "cf-diag-no-such.json") != NULL &&
              strstr(got.text, "cut:2:") != NULL &&
              strstr(got.text, "40 high|also:2:") != NULL &&
              strstr(got.text, "unknown key 'nme'") != NULL,
          "sources: each that cannot be read, and the others' errors");
    check(strstr(got.text, "required") == NULL,
          "sources: nothing is missing while one is unread");
}
#endif

int main(void) {
    test_first();
    test_every();
    test_good();
    test_no_echo();
    test_lists();
    test_warnings();
    test_definition();
#if CF_WITH_JSON
    test_sources();
#endif
    cf_error_clear(&err);
    return cf_test_done();
}
