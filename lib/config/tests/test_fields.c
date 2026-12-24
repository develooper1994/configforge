/*
 * test_fields.c - a struct filled from one table (Y-56, D-256): each kind of member,
 * the refusals and that a refusal leaves the struct as it was, and the tables that
 * are no contract.
 */

#include <configforge/configforge.h>

#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "cf_test.h"

typedef enum mood { MOOD_CALM, MOOD_LOUD } mood;

typedef struct inner {
    unsigned short port;
    char           host[16];
} inner;

typedef struct settings {
    char          guard0;
    signed char   small;
    unsigned char byte;
    inner         server;
    int           count;
    unsigned      mask;
    cf_i64        timeout;
    cf_u64        cache;
    cf_bool       tls;
    mood          how;
    char          token[8];
#if CF_WITH_REAL
    float  ratio;
    double rate;
#endif
    char guard1;
} settings;

static const char* const moods[] = {"calm", "loud", NULL};

/* unit.refused.field1 to 4: each has to be refused by the name of its check. */
#ifdef CF_TEST_REFUSED
typedef struct wrong {
    const char* pointer;
    int         number;
    unsigned    count;
    float       ratio;
} wrong;
static const cf_field refused_field[] = {
#if CF_TEST_REFUSED == 1
    CF_FIELD_TEXT(wrong, pointer, "k", "")
#elif CF_TEST_REFUSED == 2
    CF_FIELD_INT(wrong, count, "k", 0, 0, 0)
#elif CF_TEST_REFUSED == 3
    CF_FIELD_UINT(wrong, number, "k", 0, 0, 0)
#else
    CF_FIELD_INT(wrong, ratio, "k", 0, 0, 0)
#endif
};
#endif

static const cf_field fields[] = {
    CF_FIELD_INT(settings, small, "small", -5, 0, 0),
    CF_FIELD_UINT(settings, byte, "byte", 200, 0, 0),
    CF_FIELD_UINT_WITH(settings, server.port, "server.port", 8080, 1, 65535, CF_RESTART,
                       "Where to listen"),
    CF_FIELD_TEXT(settings, server.host, "server.host", "0.0.0.0"),
    CF_FIELD_INT(settings, count, "count", 3, -10, 10),
    CF_FIELD_UINT(settings, mask, "mask", 0, 0, 0),
    CF_FIELD_DURATION(settings, timeout, "timeout", 30000, 1000, 3600000),
    CF_FIELD_BYTES(settings, cache, "cache", 1024, 0, 0),
    CF_FIELD_BOOL(settings, tls, "tls", 1),
    CF_FIELD_CHOICE(settings, how, "how", MOOD_CALM, moods),
#if CF_WITH_REAL
    CF_FIELD_REAL(settings, ratio, "ratio", 0.5, 0, 0),
    CF_FIELD_REAL(settings, rate, "rate", 0.25, 0, 1),
#endif
    CF_FIELD_TEXT_WITH(settings, token, "token", NULL, CF_SENSITIVE, NULL)};

/* `out` from the table and the pairs, as a file would give them. */
static cf_bool from(const cf_field* table, size_t many, size_t each,
                    const cf_pair* pairs, size_t n, void* out, cf_error* err) {
    cf_builder* b = cf_build(NULL);
    cf_config*  c;
    cf_bool     ok;

    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    (void)cf_fields_define(b, table, many, each);
    (void)cf_builder_memory(b, "file", CF_RANK_USER_FILE, pairs, n);
    c = cf_builder_create(b, err);
    if (c == NULL) {
        return CF_FALSE;
    }
    ok = cf_fields_read(c, table, many, each, out, err);
    cf_config_free(c);
    return ok;
}

static void test_defaults(void) {
    settings s;
    cf_error err = CF_ERROR_INIT;

    memset(&s, 0x5A, sizeof s);
    check(from(CF_FIELDS_OF(fields), NULL, 0, &s, &err), err.message);
    check(s.small == -5 && s.byte == 200 && s.server.port == 8080 && s.count == 3 &&
              s.mask == 0,
          "integers of each width");
    check(strcmp(s.server.host, "0.0.0.0") == 0 && s.server.host[15] == '\0', "a text");
    check(s.timeout == 30000 && s.cache == 1024, "a duration and a size");
    check(s.tls == CF_TRUE && s.how == MOOD_CALM, "a bool and a choice");
    check(s.token[0] == '\0', "a text with no default is empty");
#if CF_WITH_REAL
    check(s.ratio == 0.5f && s.rate == 0.25, "reals");
#endif
    check(s.guard0 == 0x5A && s.guard1 == 0x5A, "and nothing beside them");
}

static void test_values(void) {
    static const cf_pair pairs[] = {
        {"small", "-128"},    {"byte", "255"},
        {"server.port", "9"}, {"server.host", "a.very.long.on"},
        {"count", "-10"},     {"mask", "4294967295"},
        {"timeout", "1m30s"}, {"cache", "2MiB"},
        {"tls", "false"},     {"how", "loud"},
        {"token", "1234567"}};
    settings s;
    cf_error err = CF_ERROR_INIT;

    memset(&s, 0x5A, sizeof s);
    check(from(CF_FIELDS_OF(fields), pairs, sizeof pairs / sizeof pairs[0], &s, &err),
          err.message);
    check(s.small == -128 && s.byte == 255 && s.server.port == 9 && s.count == -10 &&
              s.mask == UINT_MAX,
          "integers");
    check(strcmp(s.server.host, "a.very.long.on") == 0 &&
              strcmp(s.token, "1234567") == 0,
          "texts that just fit");
    check(s.timeout == 90000 && s.cache == 2097152, "with their units");
    check(s.tls == CF_FALSE && s.how == MOOD_LOUD, "a bool and a choice");
}

static void refused(const char* key, const char* value, const char* says) {
    settings s;
    settings was;
    cf_pair  pair;
    cf_error err = CF_ERROR_INIT;

    memset(&s, 0x5A, sizeof s);
    memcpy(&was, &s, sizeof s);
    pair.key   = key;
    pair.value = value;
    check(!from(CF_FIELDS_OF(fields), &pair, 1, &s, &err), key);
    check_text(err.key, key, "names the key");
    has(err.message, says, "says why");
    check(memcmp(&s, &was, sizeof s) == 0, "the struct is as it was");
    cf_error_clear(&err);
}

static void test_refusals(void) {
    refused("small", "128", "-128..127");
    refused("byte", "-1", "0..255");
    refused("server.port", "65536", "1..65535");
    refused("server.host", "0123456789abcdef", "15");
    refused("count", "11", "-10..10");
    refused("mask", "4294967296", "0..4294967295");
    refused("timeout", "2h", "");
    refused("cache", "-1", "");
    refused("how", "angry", "calm loud");
    refused("nope", "1", "nope");
}

/* Read from a configuration that has no such contract: the member still holds
   what fits it, and only that. */
static void test_other_configurations(void) {
    static const cf_pair  pairs[] = {{"small", "300"},
                                     {"token", "much too long"},
                                     {"how", "angry"},
                                     {"byte", "7"},
                                     {"tls", "text"}};
    static const cf_field one[]   = {CF_FIELD_INT(settings, small, "small", 0, 0, 0)};
    static const cf_field two[]   = {
        CF_FIELD_UINT(settings, byte, "byte", 0, 0, 0),
        CF_FIELD_TEXT_WITH(settings, token, "token", NULL, CF_SENSITIVE, NULL)};
    static const cf_field three[] = {CF_FIELD_CHOICE(settings, how, "how", 0, moods)};
    static const cf_field four[]  = {CF_FIELD_BOOL(settings, tls, "tls", 0)};
    static const cf_field five[]  = {CF_FIELD_INT(settings, count, "gone", 0, 0, 0)};
    settings              s;
    cf_error              err = CF_ERROR_INIT;
    cf_builder*           b   = cf_build(NULL);
    cf_config*            c;

    (void)cf_builder_memory(b, "file", CF_RANK_USER_FILE, pairs,
                            sizeof pairs / sizeof pairs[0]);
    c = cf_builder_create(b, &err);
    check(c != NULL, err.message);
    if (c == NULL) {
        return;
    }
    memset(&s, 0, sizeof s);
    check(!cf_fields_read(c, CF_FIELDS_OF(one), &s, &err), "wider than its member");
    check_text(err.message, "file: small: the value is outside its member's range",
               "and says where");
    check(!cf_fields_read(c, CF_FIELDS_OF(two), &s, &err) && s.byte == 0,
          "a later field's refusal keeps the first one's member");
    lacks(err.message, "much", "a secret's value is not said");
    lacks(err.message, "longer", "nor what is wrong with it");
    check(!cf_fields_read(c, CF_FIELDS_OF(three), &s, &err), "none of the names");
    has(err.message, "none of its names", "says so");
    check(!cf_fields_read(c, CF_FIELDS_OF(four), &s, &err), "another type");
    check(!cf_fields_read(c, CF_FIELDS_OF(five), &s, &err), "no value");
    check_text(err.key, "gone", "names the key");
    check(!cf_fields_read(c, CF_FIELDS_OF(one), NULL, &err), "no struct");
    check(!cf_fields_read(NULL, CF_FIELDS_OF(one), &s, &err), "no configuration");
    check(!cf_fields_read(c, NULL, 1, sizeof(cf_field), &s, &err), "no table");
    check(cf_fields_read(c, NULL, 0, 0, &s, &err), "an empty one is read");
    cf_error_clear(&err);
    cf_config_free(c);
}

static void undefined(const cf_field* table, const char* says) {
    settings s;
    cf_error err = CF_ERROR_INIT;

    check(!from(table, 1, sizeof *table, NULL, 0, &s, &err), says);
    check(err.code == CF_E_DEFINITION, err.message);
    has(err.message, says, "says why");
    cf_error_clear(&err);
}

static void test_definitions(void) {
    static const char* const none[] = {NULL};
    static const cf_field    wide[] = {CF_FIELD_INT(settings, small, "k", 0, 0, 128)};
    static const cf_field    out[]  = {CF_FIELD_INT(settings, small, "k", 200, 0, 0)};
    static const cf_field    name[] = {CF_FIELD_CHOICE(settings, how, "k", 2, moods)};
    static const cf_field    no[]   = {CF_FIELD_CHOICE(settings, how, "k", 0, none)};
    static const cf_field    text[] = {
        CF_FIELD_TEXT(settings, token, "k", "longer than eight")};
    cf_field odd[1];

    undefined(wide, "its range is wider than its member");
    undefined(out, "");
    undefined(name, "its default is none of its names");
    undefined(no, "no names");
    undefined(text, "its default is longer than its member");
    memcpy(odd, wide, sizeof odd);
    odd[0].size = 3;
    undefined(odd, "the size of no integer");
    odd[0].kind = CF_FIELD_KIND_BOOL;
    undefined(odd, "the size of no integer");
    odd[0].kind = (cf_field_kind)99;
    undefined(odd, "its kind");
    odd[0].kind = CF_FIELD_KIND_REAL;
#if CF_WITH_REAL
    undefined(odd, "no float or double");
#else
    undefined(odd, "no reals");
#endif
    odd[0].kind = CF_FIELD_KIND_TEXT;
    odd[0].size = 1;
    undefined(odd, "no room");
    odd[0].key = NULL;
    undefined(odd, "a field: ");
    check(!cf_fields_define(NULL, CF_FIELDS_OF(wide)), "no builder");
}

static void test_required(void) {
    static const cf_field one[] = {
        CF_FIELD_TEXT_WITH(settings, token, "token", NULL, CF_REQUIRED, NULL),
        CF_FIELD_INT_WITH(settings, count, "count", 0, 1, 9, CF_REQUIRED, NULL)};
    static const cf_pair pairs[] = {{"token", "t"}, {"count", "4"}};
    settings             s;
    cf_error             err = CF_ERROR_INIT;

    memset(&s, 0, sizeof s);
    check(!from(CF_FIELDS_OF(one), pairs, 1, &s, &err), "one is missing");
    check(err.code == CF_E_REQUIRED, "as a required key is");
    check_text(err.key, "count", "by name");
    check(from(CF_FIELDS_OF(one), pairs, 2, &s, &err) && s.count == 4,
          "both are there");
    cf_error_clear(&err);
}

static void test_load(void) {
    static char  arg0[] = "app";
    static char  arg1[] = "--server.port=7";
    static char  arg2[] = "--nope=7";
    static char* good[] = {arg0, arg1, NULL};
    static char* bad[]  = {arg0, arg2, NULL};
    settings     s;
    cf_error     err = CF_ERROR_INIT;

    memset(&s, 0, sizeof s);
    check(cf_load("cf_fields_app", 2, good, CF_FIELDS_OF(fields), &s, &err),
          err.message);
    check(s.server.port == 7 && s.count == 3, "one call");
    s.server.port = 1;
    check(!cf_load("cf_fields_app", 2, bad, CF_FIELDS_OF(fields), &s, &err) &&
              s.server.port == 1,
          "a key the table does not have");
    has(err.message, "nope", "by name");
    cf_error_clear(&err);
}

/* A program that was built when an entry ended sooner: its table is read by the
   size it says, and one that is longer than this library's is refused. */
static void test_older_tables(void) {
    static const size_t  least   = offsetof(cf_field, names) + sizeof(char**);
    static const cf_pair pairs[] = {{"count", "4"}, {"small", "5"}};
    cf_field             two[2];
    char                 packed[2u * sizeof(cf_field) + 1u];
    settings             s;
    cf_error             err = CF_ERROR_INIT;

    memset(&s, 0, sizeof s);
    two[0]        = fields[0];
    two[1]        = fields[0];
    two[0].key    = "count";
    two[0].kind   = CF_FIELD_KIND_INT;
    two[0].offset = offsetof(settings, count);
    two[0].size   = sizeof s.count;
    two[0].dflt = two[0].min = two[0].max = 0;
    two[1]                                = two[0];
    two[1].key                            = "small";
    two[1].kind                           = CF_FIELD_KIND_UINT;
    two[1].offset                         = offsetof(settings, byte);
    two[1].size                           = sizeof s.byte;
    memcpy(packed, &two[0], least);
    memcpy(&packed[least], &two[1], least);
    check(from((const cf_field*)(const void*)packed, 2, least, pairs, 2, &s, &err),
          err.message);
    check(s.count == 4 && s.byte == 5, "each entry is found");
    check(!from(two, 2, sizeof two[0] + 1u, pairs, 2, &s, &err), "a longer one");
    has(err.message, "none that this library knows", "is refused, and why");
    check(!from(two, 2, least - 1u, pairs, 2, &s, &err), "and one with no end");
    cf_error_clear(&err);
}

int main(void) {
    test_defaults();
    test_values();
    test_refusals();
    test_other_configurations();
    test_definitions();
    test_required();
    test_older_tables();
    test_load();
    return cf_test_done();
}
