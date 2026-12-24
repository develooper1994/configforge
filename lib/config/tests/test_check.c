/*
 * test_check.c - a program's own rule for a key's value (D-269): cf_def.check,
 * asked after the bounds, of a default, of each source's value, of a list's
 * elements and of a value a reference makes.
 */

#include <configforge/configforge.h>

#include <stddef.h>
#include <string.h>

#include "cf_test.h"

static int g_asked;

/* A port of the program's: even, and not the one that `user` points at. */
static cf_bool even(const cf_value* v, void* user, char* why, size_t cap) {
    ++g_asked;
    if ((v->u.i % 2) != 0) {
        cf_fmt(why, cap, "%I is an odd port", v->u.i);
        return CF_FALSE;
    }
    if (user != NULL && v->u.i == *(const cf_i64*)user) {
        return CF_FALSE; /* and says nothing */
    }
    return CF_TRUE;
}

/* A text that begins with a slash; a reason longer than there is room for. */
static cf_bool rooted(const cf_value* v, void* user, char* why, size_t cap) {
    (void)user;
    ++g_asked;
    if (v->u.t.n != 0u && v->u.t.p[0] == '/') {
        return CF_TRUE;
    }
    memset(why, 'x', cap);
    return CF_FALSE;
}

static cf_i64 g_taken = 9000;

static cf_def port_def(void) {
    cf_def d;

    cf_def_init(&d, CF_TYPE_INT, "port");
    d.has_default = CF_TRUE;
    cf_value_int(&d.default_value, 8080);
    d.has_range  = CF_TRUE;
    d.imin       = 1;
    d.imax       = 65535;
    d.check      = even;
    d.check_user = &g_taken;
    return d;
}

/* The key of `d` with a file's value and a command line's, NULL for none. */
static cf_config* with(const cf_def* d, const char* file, const char* cli,
                       cf_error* err) {
    cf_builder* b = cf_build(NULL);
    cf_pair     low;
    cf_pair     high;

    low.key    = d->key;
    low.value  = file;
    high.key   = d->key;
    high.value = cli;
    cf_builder_define(b, d);
    if (file != NULL) {
        cf_builder_memory(b, "low", CF_RANK_USER_FILE, &low, 1);
    }
    if (cli != NULL) {
        cf_builder_memory(b, "high", CF_RANK_CLI, &high, 1);
    }
    return cf_builder_create(b, err);
}

static void refused(const cf_def* d, const char* value, const char* words) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = with(d, NULL, value, &err);

    check(c == NULL && err.code == CF_E_VALIDATE, words);
    has(err.message, words, words);
    check(strcmp(err.key, d->key) == 0, "the error has the key");
    cf_config_free(c);
    cf_error_clear(&err);
}

static void test_scalar(void) {
    cf_def      d   = port_def();
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c   = with(&d, NULL, "7000", &err);
    static char why[1024];

    check(c != NULL && cf_get_int(c, "port", 0) == 7000, "a value the program takes");
    cf_config_free(c);
    refused(&d, "7001", "7001 is an odd port");
    refused(&d, "9000", "refused by the program");
    g_asked = 0;
    refused(&d, "70001", "70001 is outside 1..65535");
    check(g_asked == 1, "a value out of range is not asked about: the default was");

    d.on_invalid = CF_INVALID_FALLBACK;
    c            = with(&d, "7000", "7001", &err);
    check(c != NULL && cf_get_int(c, "port", 0) == 7000,
          "a refused value hands over to the next");
    cf_explain(c, "port", why, sizeof why);
    has(why, "7001 is an odd port", "and explain() says why");
    cf_config_free(c);
}

static void test_secret(void) {
    cf_def   d   = port_def();
    cf_error err = CF_ERROR_INIT;

    d.flags = CF_SENSITIVE;
    refused(&d, "7001", "refused by the program");
    cf_value_int(&d.default_value, 8081);
    check(with(&d, NULL, NULL, &err) == NULL && strstr(err.message, "8081") == NULL,
          "a secret default's reason is not said");
    has(err.message, "refused by the program", "but that there is one");
    cf_error_clear(&err);
}

static void test_default(void) {
    cf_def   d   = port_def();
    cf_error err = CF_ERROR_INIT;

    cf_value_int(&d.default_value, 8081);
    check(with(&d, NULL, "7000", &err) == NULL && err.code == CF_E_DEFINITION,
          "a default the check refuses is refused where it is defined");
    has(err.message, "refused by its own check: 8081 is an odd port",
        "with the reason");
    cf_error_clear(&err);
}

static void test_text(void) {
    static const char* const allowed[] = {"/a", "b", NULL};
    cf_def                   d;
    cf_error                 err = CF_ERROR_INIT;
    cf_config*               c;

    cf_def_init(&d, CF_TYPE_TEXT, "dir");
    d.check = rooted;
    refused(&d, "tmp", "xxxxxxxx");
    c = with(&d, NULL, "/tmp", &err);
    check(c != NULL, "a text the program takes");
    cf_config_free(c);
    d.allowed = allowed;
    refused(&d, "b", "xxxxxxxx"); /* permitted, and still asked about */
    g_asked = 0;
    refused(&d, "c", "not one of");
    check(g_asked == 0, "what is not permitted is not asked about");
}

static void test_list(void) {
    static const cf_pair good[] = {
        {"ports.count", "2"}, {"ports.0", "2"}, {"ports.1", "4"}};
    static const cf_pair bad[] = {
        {"ports.count", "2"}, {"ports.0", "2"}, {"ports.1", "5"}};
    cf_def      d;
    cf_error    err = CF_ERROR_INIT;
    cf_value    one;
    cf_builder* b;
    cf_config*  c;

    cf_def_init(&d, CF_TYPE_INT, "ports");
    d.list_mode = CF_LIST_REPLACE;
    d.check     = even;
    b           = cf_build(NULL);
    cf_builder_define(b, &d);
    cf_builder_memory(b, "m", CF_RANK_CLI, good, 3);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_get_int(c, "ports.1", 0) == 4, "a list the program takes");
    cf_config_free(c);
    b = cf_build(NULL);
    cf_builder_define(b, &d);
    cf_builder_memory(b, "m", CF_RANK_CLI, bad, 3);
    check(cf_builder_create(b, &err) == NULL, "an element it does not");
    has(err.message, "5 is an odd port", "with the element's reason");
    check(strcmp(err.key, "ports") == 0, "and the list's key");
    cf_error_clear(&err);

    cf_value_int(&one, 3);
    d.has_default        = CF_TRUE;
    d.list_defaults      = &one;
    d.list_default_count = 1;
    b                    = cf_build(NULL);
    cf_builder_define(b, &d);
    check(cf_builder_create(b, &err) == NULL, "a list's default element");
    has(err.message, "3 is an odd port", "is asked about where it is defined");
    cf_error_clear(&err);
}

/* A value whose reference is filled in, and the values a derive brings. */
static void test_later(void) {
    static const cf_pair v[]  = {{"base", "700"}, {"port", "${base}1"}};
    static const cf_pair ok[] = {{"base", "700"}, {"port", "${base}2"}};
    static const cf_pair odd  = {"port", "7003"};
    cf_def               d    = port_def();
    cf_error             err  = CF_ERROR_INIT;
    cf_builder*          b    = cf_build(NULL);
    cf_config*           c;
    cf_config*           next;

    cf_builder_define(b, &d);
    cf_builder_memory(b, "m", CF_RANK_CLI, v, 2);
    check(cf_builder_create(b, &err) == NULL, "a value that a reference makes");
    has(err.message, "7001 is an odd port", "is asked about when it is whole");
    cf_error_clear(&err);

    b = cf_build(NULL);
    cf_builder_define(b, &d);
    cf_builder_memory(b, "m", CF_RANK_USER_FILE, ok, 2);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_get_int(c, "port", 0) == 7002, "a good one");
    next = cf_derive(c, "next", &odd, 1, &err);
    check(next == NULL, "a derived configuration asks too");
    has(err.message, "7003 is an odd port", "in the same words");
    cf_config_free(next);
    cf_config_free(c);
    cf_error_clear(&err);
}

/* A descriptor from before the member has none, whatever its bytes are. */
static void test_old_descriptor(void) {
    cf_def     d   = port_def();
    cf_error   err = CF_ERROR_INIT;
    cf_config* c;

    d.size = offsetof(cf_def, check);
    c      = with(&d, NULL, "7001", &err);
    check(c != NULL && cf_get_int(c, "port", 0) == 7001, "a 2.5 descriptor");
    cf_config_free(c);
    d.size = offsetof(cf_def, check_user);
    c      = with(&d, NULL, "7001", &err);
    check(c != NULL, "a descriptor that ends inside the members");
    cf_config_free(c);
    cf_error_clear(&err);
}

int main(void) {
    test_scalar();
    test_secret();
    test_default();
    test_text();
    test_list();
    test_later();
    test_old_descriptor();
    return cf_test_done();
}
