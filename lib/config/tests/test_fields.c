/*
 * test_fields.c - a struct filled from one table (Y-56, D-256): each kind of member,
 * the refusals and that a refusal leaves the struct as it was, and the tables that
 * are no contract; a list of each kind and the program's own rule (Y-57, D-276); a
 * list of structs (Y-58, D-277).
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

/* unit.refused.field1 to 7: each has to be refused by the name of its check. */
#ifdef CF_TEST_REFUSED
typedef struct wrong {
    const char* pointer;
    int         number;
    unsigned    count;
    float       ratio;
    const char* names[4];
} wrong;
#if CF_TEST_REFUSED == 7
static const struct {
    int other;
} no_rule = {0};
#endif
static const cf_field refused_field[] = {
#if CF_TEST_REFUSED == 1
    CF_FIELD_TEXT(wrong, pointer, "k", "")
#elif CF_TEST_REFUSED == 2
    CF_FIELD_INT(wrong, count, "k", 0, 0, 0)
#elif CF_TEST_REFUSED == 3
    CF_FIELD_UINT(wrong, number, "k", 0, 0, 0)
#elif CF_TEST_REFUSED == 4
    CF_FIELD_INT(wrong, ratio, "k", 0, 0, 0)
#elif CF_TEST_REFUSED == 5
    CF_FIELD_TEXT(wrong, names[0], "k", NULL), CF_FIELD_LIST(wrong, names, count)
#elif CF_TEST_REFUSED == 6
    CF_FIELD_UINT(wrong, count, "k", 0, 0, 0), CF_FIELD_LIST(wrong, names, number)
#else
    CF_FIELD_UINT(wrong, count, "k", 0, 0, 0), CF_FIELD_RULE(wrong, no_rule)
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

/* The lists: each array between two guards. */
typedef struct lists {
    char           g0;
    cf_bool        flags[3];
    char           g1;
    signed char    small[3];
    char           g2;
    unsigned char  bytes[3];
    char           g3;
    unsigned short ports[4];
    char           g4;
    int            numbers[3];
    char           g5;
    cf_i64         waits[3];
    char           g6;
    cf_u64         sizes[3];
    char           g7;
    char           names[3][8];
    char           g8;
    mood           moods[3];
    char           g9;
#if CF_WITH_REAL
    float  ratios[3];
    char   ga;
    double rates[3];
    char   gb;
    size_t ratios_count, rates_count;
#endif
    unsigned char  flags_count, ports_count;
    unsigned short small_count, bytes_count;
    unsigned       numbers_count, waits_count;
    size_t         sizes_count, names_count, moods_count;
    int            last;
} lists;

/* 'ports' is even; with a user, at least as much as it says. */
static cf_bool is_even(const cf_value* v, void* user, char* why, size_t cap) {
    const cf_i64* least = (const cf_i64*)user;

    if (v->type != CF_TYPE_INT || (v->u.i % 2) != 0) {
        (void)cf_fmt(why, cap, "is odd");
        return CF_FALSE;
    }
    if (least != NULL && v->u.i < *least) {
        return CF_FALSE;
    }
    return CF_TRUE;
}

static const cf_field_rule even = {is_even, NULL};

static const cf_field all_lists[] = {
    CF_FIELD_BOOL(lists, flags[0], "flags", 0),
    CF_FIELD_LIST(lists, flags, flags_count),
    CF_FIELD_INT(lists, small[0], "small", 0, 0, 0),
    CF_FIELD_LIST(lists, small, small_count),
    CF_FIELD_UINT(lists, bytes[0], "bytes", 0, 0, 0),
    CF_FIELD_LIST(lists, bytes, bytes_count),
    CF_FIELD_UINT(lists, ports[0], "ports", 0, 1, 65535),
    CF_FIELD_LIST(lists, ports, ports_count),
    CF_FIELD_RULE(lists, even),
    CF_FIELD_INT(lists, numbers[0], "numbers", 0, -10, 10),
    CF_FIELD_LIST(lists, numbers, numbers_count),
    CF_FIELD_DURATION(lists, waits[0], "waits", 0, 0, 0),
    CF_FIELD_LIST(lists, waits, waits_count),
    CF_FIELD_BYTES(lists, sizes[0], "sizes", 0, 0, 0),
    CF_FIELD_LIST(lists, sizes, sizes_count),
    CF_FIELD_TEXT_WITH(lists, names[0], "names", "never looked at", CF_SENSITIVE, NULL),
    CF_FIELD_LIST(lists, names, names_count),
    CF_FIELD_CHOICE(lists, moods[0], "moods", 9, moods),
    CF_FIELD_LIST(lists, moods, moods_count),
#if CF_WITH_REAL
    CF_FIELD_REAL(lists, ratios[0], "ratios", 0, 0, 0),
    CF_FIELD_LIST(lists, ratios, ratios_count),
    CF_FIELD_REAL(lists, rates[0], "rates", 0, 0, 1),
    CF_FIELD_LIST(lists, rates, rates_count),
#endif
    CF_FIELD_INT(lists, last, "last", 7, 0, 0)};

/* As from(), with each pair a list whose elements a comma parts, given as a file
   gives an array: "key.0", "key.1", ... and "key.count". A key without a comma
   that is 'last' is a value. */
static cf_bool from_lists(const cf_field* table, size_t many, size_t each,
                          const cf_pair* lists_of, size_t n, void* out, cf_error* err) {
    static char    text[2048];
    static cf_pair pairs[64];
    size_t         used = 0;
    size_t         made = 0;
    size_t         i;

    for (i = 0; i < n; ++i) {
        const char* at    = lists_of[i].value;
        size_t      index = 0;

        if (strcmp(lists_of[i].key, "last") == 0) {
            pairs[made++] = lists_of[i];
            continue;
        }
        while (*at != '\0' || index != 0) {
            const size_t len = strcspn(at, ",");

            pairs[made].key = &text[used];
            used += cf_array_key(&text[used], sizeof text - used, lists_of[i].key,
                                 index++) +
                    1u;
            pairs[made++].value = &text[used];
            memcpy(&text[used], at, len);
            text[used + len] = '\0';
            used += len + 1u;
            at += len;
            if (*at++ == '\0') {
                break;
            }
        }
        pairs[made].key = &text[used];
        used +=
            cf_fmt(&text[used], sizeof text - used, "%s.count", lists_of[i].key) + 1u;
        pairs[made++].value = &text[used];
        used += cf_fmt(&text[used], sizeof text - used, "%zu", index) + 1u;
    }
    return from(table, many, each, pairs, made, out, err);
}

static cf_bool guarded(const lists* s) {
    return s->g0 == 0x5A && s->g1 == 0x5A && s->g2 == 0x5A && s->g3 == 0x5A &&
           s->g4 == 0x5A && s->g5 == 0x5A && s->g6 == 0x5A && s->g7 == 0x5A &&
           s->g8 == 0x5A && s->g9 == 0x5A;
}

static void test_lists_empty(void) {
    lists    s;
    cf_error err = CF_ERROR_INIT;

    memset(&s, 0x5A, sizeof s);
    check(from(CF_FIELDS_OF(all_lists), NULL, 0, &s, &err), err.message);
    check(s.flags_count == 0 && s.small_count == 0 && s.bytes_count == 0 &&
              s.ports_count == 0 && s.numbers_count == 0 && s.waits_count == 0 &&
              s.sizes_count == 0 && s.names_count == 0 && s.moods_count == 0,
          "a list with no source is empty");
    check(s.ports[0] == 0 && s.ports[3] == 0 && s.names[2][7] == '\0' &&
              s.waits[2] == 0,
          "and its array zero");
    check(s.last == 7 && guarded(&s), "the field after them, and nothing beside them");
    cf_error_clear(&err);
}

static void test_lists_full(void) {
    static const cf_pair pairs[] = {{"flags", "true,false,true"},
                                    {"small", "-128,127"},
                                    {"bytes", "0,255,1"},
                                    {"ports", "2,4,6,65534"},
                                    {"numbers", "-10,0,10"},
                                    {"waits", "1m30s,5"},
                                    {"sizes", "2MiB,1,3"},
                                    {"names", "1234567,,b"},
                                    {"moods", "loud,calm,loud"},
#if CF_WITH_REAL
                                    {"ratios", "0.5,-1.5"},
                                    {"rates", "1,0.25,0"},
#endif
                                    {"last", "8"}};
    lists    s;
    cf_error err = CF_ERROR_INIT;

    memset(&s, 0x5A, sizeof s);
    check(from_lists(CF_FIELDS_OF(all_lists), pairs, sizeof pairs / sizeof pairs[0], &s,
                     &err),
          err.message);
    check(s.flags_count == 3 && s.flags[0] == CF_TRUE && s.flags[1] == CF_FALSE &&
              s.flags[2] == CF_TRUE,
          "bools");
    check(s.small_count == 2 && s.small[0] == -128 && s.small[1] == 127 &&
              s.small[2] == 0,
          "signed bytes, and zero after the last");
    check(s.bytes_count == 3 && s.bytes[0] == 0 && s.bytes[1] == 255 && s.bytes[2] == 1,
          "unsigned bytes");
    check(s.ports_count == 4 && s.ports[0] == 2 && s.ports[1] == 4 && s.ports[2] == 6 &&
              s.ports[3] == 65534,
          "as many as fit");
    check(s.numbers_count == 3 && s.numbers[0] == -10 && s.numbers[2] == 10, "ints");
    check(s.waits_count == 2 && s.waits[0] == 90000 && s.waits[1] == 5, "durations");
    check(s.sizes_count == 3 && s.sizes[0] == 2097152 && s.sizes[2] == 3, "sizes");
    check(s.names_count == 3 && strcmp(s.names[0], "1234567") == 0 &&
              s.names[1][0] == '\0' && strcmp(s.names[2], "b") == 0,
          "texts, an empty one among them");
    check(s.moods_count == 3 && s.moods[0] == MOOD_LOUD && s.moods[1] == MOOD_CALM,
          "choices");
#if CF_WITH_REAL
    check(s.ratios_count == 2 && s.ratios[1] == -1.5f && s.ratios[2] == 0.0f &&
              s.rates_count == 3 && s.rates[1] == 0.25,
          "reals");
#endif
    check(s.last == 8 && guarded(&s), "and nothing beside them");
    cf_error_clear(&err);
}

static void list_refused(const char* key, const char* value, const char* says) {
    lists    s;
    lists    was;
    cf_pair  pair;
    cf_error err = CF_ERROR_INIT;

    memset(&s, 0x5A, sizeof s);
    memcpy(&was, &s, sizeof s);
    pair.key   = key;
    pair.value = value;
    check(!from_lists(CF_FIELDS_OF(all_lists), &pair, 1, &s, &err), key);
    check_text(err.key, key, "names the key");
    has(err.message, says, "says why");
    lacks(err.message, "s3cret", "a secret is not said");
    check(memcmp(&s, &was, sizeof s) == 0, "the struct is as it was");
    cf_error_clear(&err);
}

static void test_lists_refused(void) {
    list_refused("ports", "2,4,6,8,10",
                 "file: ports: it has 5 elements, and its member holds 4");
    list_refused("names", "a,b,c,s3cret",
                 "file: names: it has 4 elements, and its member holds 3");
    list_refused("ports", "2,65536", "1..65535");
    list_refused("ports", "2,4,5", "is odd");
    list_refused("small", "1,128", "-128..127");
    list_refused("numbers", "1,x", "");
    list_refused("names", "a,s3crets3", "");
    list_refused("moods", "calm,angry", "calm loud");
    list_refused("bytes", "0,-1", "0..255");
}

/* From an app's own sources, and from a document whose array has a null. */
static void test_lists_sources(void) {
    static char          arg0[] = "app";
    static char          arg1[] = "--ports=80";
    static char          arg2[] = "--ports=442";
    static char*         argv[] = {arg0, arg1, arg2, NULL};
    static char          env0[] = "APP_PORTS=2,4,6,8";
    static char*         envp[] = {env0, NULL};
    static const cf_pair low[]  = {
        {"ports.count", "3"}, {"ports.0", "2"}, {"ports.1", "4"}, {"ports.2", "6"}};
    static const cf_pair  high[] = {{"ports.count", "1"}, {"ports.0", "8"}};
    static const cf_pair  hole[] = {{"ports.count", "2"}, {"ports.0", "2"}};
    static const cf_pair  lone[] = {{"ports.0", "2"}};
    static const cf_field one[]  = {CF_FIELD_UINT(lists, ports[0], "ports", 0, 0, 0),
                                    CF_FIELD_LIST(lists, ports, ports_count)};
    lists                 s;
    cf_error              err = CF_ERROR_INIT;
    cf_builder*           b   = cf_build(NULL);
    cf_config*            c;

    memset(&s, 0, sizeof s);
    check(cf_load("cf_fields_app", 3, argv, CF_FIELDS_OF(all_lists), &s, &err),
          err.message);
    check(s.ports_count == 2 && s.ports[0] == 80 && s.ports[1] == 442,
          "from the command line");

    (void)cf_fields_define(b, CF_FIELDS_OF(one));
    (void)cf_builder_env(b, "env", CF_RANK_ENV, "APP_", envp);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_fields_read(c, CF_FIELDS_OF(one), &s, &err), err.message);
    check(s.ports_count == 4 && s.ports[3] == 8, "from the environment");
    cf_config_free(c);
    b = cf_build(NULL);

    (void)cf_fields_define(b, CF_FIELDS_OF(one));
    (void)cf_builder_memory(b, "low", CF_RANK_SYS_FILE, low, 4);
    (void)cf_builder_memory(b, "high", CF_RANK_USER_FILE, high, 2);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_fields_read(c, CF_FIELDS_OF(one), &s, &err), err.message);
    check(s.ports_count == 1 && s.ports[0] == 8 && s.ports[1] == 0,
          "a higher source's shorter list is the whole of it");
    cf_config_free(c);

    /* Of a configuration without the contract. */
    b = cf_build(NULL);
    (void)cf_builder_memory(b, "file", CF_RANK_USER_FILE, hole, 2);
    c          = cf_builder_create(b, &err);
    s.ports[0] = 77;
    check(c != NULL && !cf_fields_read(c, CF_FIELDS_OF(one), &s, &err) &&
              s.ports[0] == 77,
          "an element that is not there");
    check_text(err.key, "ports.1", "by its own key");
    cf_config_free(c);

    b = cf_build(NULL);
    (void)cf_builder_memory(b, "file", CF_RANK_USER_FILE, lone, 1);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_fields_read(c, CF_FIELDS_OF(one), &s, &err) &&
              s.ports_count == 0,
          "an element without a length is no list");
    cf_config_free(c);
    cf_error_clear(&err);
}

static void test_lists_required(void) {
    static const cf_field one[] = {
        CF_FIELD_UINT_WITH(lists, ports[0], "ports", 0, 1, 9, CF_REQUIRED, NULL),
        CF_FIELD_LIST(lists, ports, ports_count)};
    static const cf_pair none[] = {{"ports", ""}};
    lists                s;
    cf_error             err = CF_ERROR_INIT;

    memset(&s, 0x5A, sizeof s);
    check(!from(CF_FIELDS_OF(one), NULL, 0, &s, &err) && err.code == CF_E_REQUIRED,
          "a required list with no source");
    check_text(err.key, "ports", "by name");
    check(from_lists(CF_FIELDS_OF(one), none, 1, &s, &err), err.message);
    check(s.ports_count == 0 && s.ports[0] == 0, "an empty one that is set is set");
    cf_error_clear(&err);
}

static void test_rules(void) {
    static cf_i64         least    = 100;
    static cf_field_rule  from_100 = {NULL, NULL};
    static const cf_pair  good[]   = {{"count", "102"}};
    static const cf_pair  low[]    = {{"count", "98"}};
    static const cf_pair  odd[]    = {{"count", "103"}};
    static const cf_pair  ports[]  = {{"ports", "2,3"}};
    static const cf_field count[]  = {CF_FIELD_INT(settings, count, "count", 100, 0, 0),
                                      CF_FIELD_RULE(settings, from_100)};
    static const cf_field bad[]    = {CF_FIELD_INT(settings, count, "count", 1, 0, 0),
                                      CF_FIELD_RULE(settings, even)};
    static const cf_field secret[] = {
        CF_FIELD_INT_WITH(settings, count, "count", 2, 0, 0, CF_SENSITIVE, NULL),
        CF_FIELD_RULE(settings, even)};
    static const cf_field before[] = {CF_FIELD_UINT(lists, ports[0], "ports", 0, 0, 0),
                                      CF_FIELD_RULE(lists, even),
                                      CF_FIELD_LIST(lists, ports, ports_count)};
    settings              s;
    lists                 l;
    cf_error              err = CF_ERROR_INIT;

    from_100.check = is_even;
    from_100.user  = &least;
    memset(&s, 0, sizeof s);
    check(from(CF_FIELDS_OF(count), good, 1, &s, &err) && s.count == 102, "taken");
    check(!from(CF_FIELDS_OF(count), low, 1, &s, &err) && s.count == 102,
          "refused by its user, without a reason");
    check_text(err.key, "count", "by name");
    check(!from(CF_FIELDS_OF(count), odd, 1, &s, &err), "refused");
    has(err.message, "is odd", "with its reason");
    check(!from(CF_FIELDS_OF(secret), odd, 1, &s, &err), "a secret's");
    lacks(err.message, "is odd", "reason is not said");
    check(!from(CF_FIELDS_OF(bad), NULL, 0, &s, &err), "a default it refuses");
    check(!from_lists(CF_FIELDS_OF(before), ports, 1, &l, &err),
          "a rule before the list");
    has(err.message, "is odd", "is asked of each element");
    cf_error_clear(&err);
}

static void no_table(const cf_field* table, size_t many, const char* says) {
    static const cf_pair none[] = {{"other", "1"}};
    cf_builder*          b      = cf_build(NULL);
    cf_config*           c;
    lists                s;
    lists                was;
    cf_error             err = CF_ERROR_INIT;

    memset(&s, 0x5A, sizeof s);
    memcpy(&was, &s, sizeof s);
    check(!from(table, many, sizeof *table, NULL, 0, &s, &err), says);
    check(err.code == CF_E_DEFINITION, err.message);
    has(err.message, says, "says why");
    /* Read without having been defined, it is no safer. */
    (void)cf_builder_memory(b, "file", CF_RANK_USER_FILE, none, 1);
    c = cf_builder_create(b, &err);
    check(c != NULL && !cf_fields_read(c, table, many, sizeof *table, &s, &err), says);
    check(err.code == CF_E_DEFINITION, err.message);
    has(err.message, says, "says why");
    check(memcmp(&s, &was, sizeof s) == 0, "the struct is as it was");
    cf_config_free(c);
    cf_error_clear(&err);
}

static void test_lists_definitions(void) {
    static const cf_field_rule no_check = {NULL, NULL};
    cf_field                   t[4];

    memcpy(&t[0], &all_lists[7], sizeof t[0]); /* the list of ports' */
    no_table(t, 1, "says more of a field, and no field before it");
    memcpy(&t[0], &all_lists[8], sizeof t[0]); /* its rule */
    no_table(t, 1, "says more of a field, and no field before it");
    memcpy(t, &all_lists[6], 3u * sizeof t[0]);
    memcpy(&t[3], &t[1], sizeof t[0]);
    no_table(t, 4, "two lists or two rules for one field");
    memcpy(&t[3], &t[2], sizeof t[0]);
    no_table(t, 4, "two lists or two rules for one field");
    memcpy(&t[1], &all_lists[5], sizeof t[0]); /* another array's */
    no_table(t, 2, "its array is not the member before it");
    memcpy(&t[1], &all_lists[7], sizeof t[0]);
    t[1].min = 1;
    no_table(t, 2, "its array is not the member before it");
    t[1].min = (cf_i64)sizeof(unsigned short);
    t[1].max = 0;
    no_table(t, 2, "its array has no elements");
    t[1].max = 256;
    no_table(t, 2, "its count's member is too narrow");
    t[1].max  = 4;
    t[1].size = 3;
    no_table(t, 2, "its count's member is too narrow");
    memcpy(t, &all_lists[6], sizeof t[0]);
    memcpy(&t[1], &all_lists[8], sizeof t[0]);
    t[1].text = (const char*)&no_check.check;
    no_table(t, 2, "its rule has no function");
    t[1].text = NULL;
    no_table(t, 2, "its rule has no function");
}

/* The entries of a build without reals say a list and a rule as well. */
static void test_older_lists(void) {
    static const size_t  least   = offsetof(cf_field, names) + sizeof(char**);
    static const cf_pair pairs[] = {{"ports", "2,4"}};
    cf_field             whole[1];
    char                 packed[4u * sizeof(cf_field)];
    lists                s;
    cf_error             err = CF_ERROR_INIT;
    size_t               i;

    for (i = 0; i < 4u; ++i) {
        memcpy(whole, &all_lists[6u + i], sizeof whole);
        memcpy(&packed[i * least], whole, least);
    }
    memset(&s, 0x5A, sizeof s);
    check(
        from_lists((const cf_field*)(const void*)packed, 4, least, pairs, 1, &s, &err),
        err.message);
    check(s.ports_count == 2 && s.ports[1] == 4 && s.numbers[0] == 0, "read the same");
    cf_error_clear(&err);
}

/* A list of structs, each with guards. */
typedef struct upstream {
    char           g0;
    char           host[16];
    unsigned short port;
    char           tags[2][8];
    unsigned char  tags_count;
    char           g1;
} upstream;

typedef struct routes {
    char     g0;
    upstream up[12];
    char     g1;
    unsigned up_count;
    upstream spare[2];
    size_t   spare_count;
    int      last;
} routes;

static const cf_field upstream_fields[] = {
    CF_FIELD_TEXT_WITH(upstream, host, "host", NULL, CF_REQUIRED, "Where it is"),
    CF_FIELD_UINT(upstream, port, "port", 80, 1, 65535), CF_FIELD_RULE(upstream, even),
    CF_FIELD_TEXT(upstream, tags[0], "opt.tags", NULL),
    CF_FIELD_LIST(upstream, tags, tags_count)};
static const cf_field_table upstream_table = {CF_FIELDS_OF(upstream_fields)};

#if CF_WITH_MEMBERS
static const cf_field route_fields[] = {
    CF_FIELD_TABLES(routes, up, up_count, "srv.up", upstream_table),
    CF_FIELD_TABLES_WITH(routes, spare, spare_count, "spare", upstream_table, 0u,
                         "The others"),
    CF_FIELD_INT(routes, last, "last", 7, 0, 0)};

static void test_tables(void) {
    static const cf_pair pairs[] = {
        {"srv.up.count", "2"},  {"srv.up.1.host", "b"},
        {"srv.up.0.host", "a"}, {"srv.up.0.port", "8080"},
        {"spare.0.host", "c"},  {"srv.up.1.opt.tags.count", "2"},
        {"spare.count", "1"},   {"srv.up.1.opt.tags.0", "x"},
        {"last", "8"},          {"srv.up.1.opt.tags.1", "1234567"}};
    static const cf_pair numbers[] = {
        {"srv.up.10.host", "k"}, {"srv.up.9.host", "j"}, {"srv.up.8.host", "i"},
        {"srv.up.2.host", "c"},  {"srv.up.1.host", "b"}, {"srv.up.0.host", "a"},
        {"srv.up.3.host", "d"},  {"srv.up.4.host", "e"}, {"srv.up.5.host", "f"},
        {"srv.up.6.host", "g"},  {"srv.up.7.host", "h"}, {"srv.up.count", "11"}};
    static char  env0[] = "APP_SRV__UP__0__HOST=envhost";
    static char* envp[] = {env0, NULL};
    routes       s;
    cf_error     err = CF_ERROR_INIT;
    cf_builder*  b;
    cf_config*   c;
    size_t       i;

    memset(&s, 0x5A, sizeof s);
    check(from(CF_FIELDS_OF(route_fields), NULL, 0, &s, &err), err.message);
    check(s.up_count == 0 && s.spare_count == 0 && s.last == 7 &&
              s.up[0].host[0] == '\0' && s.up[11].port == 0,
          "none: no count, and zeros");

    memset(&s, 0x5A, sizeof s);
    check(from(CF_FIELDS_OF(route_fields), pairs, sizeof pairs / sizeof pairs[0], &s,
               &err),
          err.message);
    check(s.up_count == 2 && strcmp(s.up[0].host, "a") == 0 && s.up[0].port == 8080 &&
              s.up[0].tags_count == 0,
          "the first");
    check(strcmp(s.up[1].host, "b") == 0 && s.up[1].port == 80 &&
              s.up[1].tags_count == 2 && strcmp(s.up[1].tags[1], "1234567") == 0,
          "the second, with a default and a list of its own");
    check(s.up[2].host[0] == '\0' && s.up[2].port == 0, "zeros behind them");
    check(s.spare_count == 1 && strcmp(s.spare[0].host, "c") == 0 && s.last == 8,
          "another list by the same table");
    check(s.g0 == 0x5A && s.g1 == 0x5A, "and nothing beside them");

    check(from(CF_FIELDS_OF(route_fields), numbers, 12, &s, &err), err.message);
    check(s.up_count == 11, "eleven");
    for (i = 0; i < 11u; ++i) {
        check(s.up[i].host[0] == "abcdefghijk"[i], "in the order of their numbers");
    }

    b = cf_build(NULL);
    (void)cf_fields_define(b, CF_FIELDS_OF(route_fields));
    (void)cf_builder_memory(b, "file", CF_RANK_USER_FILE, pairs,
                            sizeof pairs / sizeof pairs[0]);
    (void)cf_builder_env(b, "env", CF_RANK_ENV, "APP_", envp);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_fields_read(c, CF_FIELDS_OF(route_fields), &s, &err),
          err.message);
    check(strcmp(s.up[0].host, "envhost") == 0 && s.up[0].port == 8080 &&
              strcmp(s.up[1].host, "b") == 0,
          "one member from the environment, over the file's");
    cf_config_free(c);

    b = cf_build(NULL);
    (void)cf_fields_define(b, CF_FIELDS_OF(route_fields));
    (void)cf_builder_env(b, "env", CF_RANK_ENV, "APP_", envp);
    c = cf_builder_create(b, &err);
    check(c == NULL || !cf_fields_read(c, CF_FIELDS_OF(route_fields), &s, &err) ||
              s.up_count == 0,
          "the environment alone gives no length");
    cf_config_free(c);
    cf_error_clear(&err);
}

static void tables_refused(const cf_pair* pairs, size_t n, const char* key,
                           const char* says) {
    routes   s;
    routes   was;
    cf_error err = CF_ERROR_INIT;

    memset(&s, 0x5A, sizeof s);
    memcpy(&was, &s, sizeof s);
    check(!from(CF_FIELDS_OF(route_fields), pairs, n, &s, &err), says);
    check_text(err.key, key, "names the key");
    has(err.message, says, "says why");
    check(memcmp(&s, &was, sizeof s) == 0, "the struct is as it was");
    cf_error_clear(&err);
}

static void test_tables_refused(void) {
    static const cf_pair none[] = {
        {"srv.up.count", "2"}, {"srv.up.0.host", "a"}, {"srv.up.1.port", "2"}};
    static const cf_pair nope[] = {
        {"srv.up.count", "1"}, {"srv.up.0.host", "a"}, {"srv.up.0.nope", "2"}};
    static const cf_pair text[]  = {{"spare", "a"}};
    static const cf_pair range[] = {
        {"spare.count", "1"}, {"spare.0.host", "a"}, {"spare.0.port", "65536"}};
    static const cf_pair odd[]       = {{"spare.count", "2"},
                                        {"spare.0.host", "a"},
                                        {"spare.1.host", "b"},
                                        {"spare.1.port", "3"}};
    static const cf_pair many[]      = {{"spare.count", "3"},
                                        {"spare.0.host", "a"},
                                        {"spare.1.host", "b"},
                                        {"spare.2.host", "c"}};
    static const cf_pair tags[]      = {{"spare.count", "1"},
                                        {"spare.0.host", "a"},
                                        {"spare.0.opt.tags.count", "3"},
                                        {"spare.0.opt.tags.0", "a"},
                                        {"spare.0.opt.tags.1", "b"},
                                        {"spare.0.opt.tags.2", "c"}};
    static const cf_pair long_host[] = {{"spare.count", "1"},
                                        {"spare.0.host", "0123456789abcdef"}};

    tables_refused(none, 3, "srv.up.1.host", "required");
    tables_refused(nope, 3, "srv.up.0.nope", "srv.up.0.nope");
    tables_refused(text, 1, "spare", "spare");
    tables_refused(range, 3, "spare.0.port", "1..65535");
    tables_refused(odd, 4, "spare.1.port", "is odd");
    tables_refused(many, 4, "spare.count", "0..2");
    tables_refused(tags, 6, "spare.0.opt.tags",
                   "file: spare.0.opt.tags: it has 3 elements, and its member holds 2");
    tables_refused(long_host, 2, "spare.0.host", "15");
}

static void test_tables_other(void) {
    static const cf_field one[]        = {CF_FIELD_TABLES_WITH(
        routes, spare, spare_count, "spare", upstream_table, CF_REQUIRED, NULL)};
    static const cf_pair  many[]       = {{"spare.count", "3"},
                                          {"spare.0.host", "a"},
                                          {"spare.1.host", "b"},
                                          {"spare.2.host", "c"}};
    static const cf_pair  lacks_host[] = {{"spare.count", "1"}, {"spare.0.port", "4"}};
    static const cf_pair  zero[]       = {{"spare.count", "0"}};
    routes                s;
    cf_error              err = CF_ERROR_INIT;
    cf_builder*           b   = cf_build(NULL);
    cf_config*            c;

    memset(&s, 0, sizeof s);
    check(!from(CF_FIELDS_OF(one), NULL, 0, &s, &err) && err.code == CF_E_REQUIRED,
          "a required list with no source");
    check_text(err.key, "spare.count", "by its length");
    check(from(CF_FIELDS_OF(one), zero, 1, &s, &err) && s.spare_count == 0,
          "an empty one that is set");

    /* Of configurations without the contract. */
    (void)cf_builder_memory(b, "file", CF_RANK_USER_FILE, many, 4);
    c = cf_builder_create(b, &err);
    check(c != NULL && !cf_fields_read(c, CF_FIELDS_OF(one), &s, &err) &&
              s.spare[0].host[0] == '\0',
          "more than fit");
    has(err.message, "file: spare: it has 3 elements, and its member holds 2",
        "says so and where");
    cf_config_free(c);
    b = cf_build(NULL);
    (void)cf_builder_memory(b, "file", CF_RANK_USER_FILE, lacks_host, 2);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_fields_read(c, CF_FIELDS_OF(one), &s, &err), err.message);
    check(s.spare_count == 1 && s.spare[0].host[0] == '\0' && s.spare[0].port == 4,
          "a text with no value is empty, as outside a list");
    cf_config_free(c);
    cf_error_clear(&err);
}
#endif

static void test_tables_definitions(void) {
    static const cf_field_table none     = {upstream_fields, 0, sizeof(cf_field)};
    static const cf_field_table unknown  = {NULL, 1, sizeof(cf_field)};
    static const cf_field       nested[] = {
        CF_FIELD_TABLES(routes, spare, spare_count, "k", upstream_table)};
    static const cf_field_table nested_table = {CF_FIELDS_OF(nested)};
    static const cf_field       rule[]       = {
        CF_FIELD_TABLES(lists, names, names_count, "k", upstream_table),
        CF_FIELD_RULE(lists, even)};
    cf_field       t[1];
    cf_field       in[2];
    cf_field_table table;

    memcpy(t, &nested[0], sizeof t);
#if !CF_WITH_MEMBERS
    {
        routes   s;
        cf_error err = CF_ERROR_INIT;
        check(!from(t, 1, sizeof t[0], NULL, 0, &s, &err), "this build has no members");
        check(err.code == CF_E_CAPABILITY, err.message);
        cf_error_clear(&err);
    }
#endif
    no_table(rule, 2, "says more of a field, and no field before it");
    t[0].text = (const char*)&none.fields;
    no_table(t, 1, "its table has no fields");
    t[0].text = NULL;
    no_table(t, 1, "its table has no fields");
    t[0].text = (const char*)&unknown.fields;
    no_table(t, 1, "its table is none that this library knows");
    t[0].text = (const char*)&nested_table.fields;
    no_table(t, 1, "a list of structs inside another");
    memcpy(t, &nested[0], sizeof t);
    t[0].flags = CF_REQUIRED | CF_SENSITIVE;
    no_table(t, 1, "a list of structs has no flag but CF_REQUIRED");
    memcpy(t, &nested[0], sizeof t);
    t[0].max = 0;
    no_table(t, 1, "its array has no elements");
    memcpy(t, &nested[0], sizeof t);
    t[0].size = 1;
    t[0].max  = 256;
    no_table(t, 1, "its count's member is too narrow");
    memcpy(t, &nested[0], sizeof t);
    t[0].key = NULL;
    no_table(t, 1, "a field: it has no key");

    /* The element's table, wrong in itself. */
    memcpy(t, &nested[0], sizeof t);
    table.fields = in;
    table.count  = 1;
    table.each   = sizeof in[0];
    t[0].text    = (const char*)&table.fields;
    memcpy(&in[0], &upstream_fields[1], sizeof in[0]);
    in[0].offset = sizeof(upstream) - 1u;
    no_table(t, 1, "its field lies outside its struct");
    in[0].offset = sizeof(upstream) + 4u;
    no_table(t, 1, "its field lies outside its struct");
    memcpy(&in[0], &upstream_fields[3], sizeof in[0]);
    memcpy(&in[1], &upstream_fields[4], sizeof in[1]);
    table.count = 2;
    in[1].max   = 200;
    no_table(t, 1, "its field lies outside its struct");
    in[1].max    = 2;
    in[1].offset = sizeof(upstream);
    no_table(t, 1, "its field lies outside its struct");
    in[0].key = NULL;
    no_table(t, 1, "a field of its table has no key");
    table.fields = &in[1];
    table.count  = 1;
    no_table(t, 1, "says more of a field, and no field before it");
}

/* The tables of a map (Y-69): each struct has the name that the user gave. */
typedef struct site {
    char     name[8];
    char     host[16];
    unsigned port;
    char     tags[2][8];
    unsigned tags_count;
} site;

typedef struct label {
    char name[8];
    int  value;
} label;

typedef struct sites {
    site     at[3];
    unsigned at_count;
    label    labels[2];
    unsigned labels_count;
    int      last;
} sites;

static const cf_field site_fields[] = {
    CF_FIELD_TEXT_WITH(site, host, "host", NULL, CF_REQUIRED, "Where it is"),
    CF_FIELD_NAME(site, name),
    CF_FIELD_UINT(site, port, "port", 80, 1, 65535),
    CF_FIELD_RULE(site, even),
    CF_FIELD_TEXT(site, tags[0], "opt.tags", NULL),
    CF_FIELD_LIST(site, tags, tags_count)};
static const cf_field_table site_table     = {CF_FIELDS_OF(site_fields)};
static const cf_field       label_fields[] = {CF_FIELD_NAME(label, name),
                                              CF_FIELD_INT(label, value, "", 9, 0, 99)};
static const cf_field_table label_table    = {CF_FIELDS_OF(label_fields)};

#if CF_WITH_MEMBERS
static const cf_field sites_fields[] = {
    CF_FIELD_TABLES(sites, at, at_count, "srv.<site>", site_table),
    CF_FIELD_TABLES(sites, labels, labels_count, "labels.<name>", label_table),
    CF_FIELD_INT(sites, last, "last", 7, 0, 0)};

static void test_maps(void) {
    static const cf_pair pairs[] = {
        {"srv.beta.host", "b"},       {"srv.alpha.host", "a"},
        {"srv.alpha.port", "8080"},   {"srv.beta.opt.tags.count", "1"},
        {"srv.beta.opt.tags.0", "x"}, {"labels.two", "2"},
        {"labels.one", "1"}};
    sites    s;
    cf_error err = CF_ERROR_INIT;

    memset(&s, 0x5a, sizeof s);
    check(from(CF_FIELDS_OF(sites_fields), pairs, 7, &s, &err), err.message);
    check(s.at_count == 2 && s.labels_count == 2 && s.last == 7,
          "as many as there are");
    check_text(s.at[0].name, "alpha", "in the order of the names");
    check_text(s.at[0].host, "a", "with its own values");
    check(s.at[0].port == 8080 && s.at[0].tags_count == 0, "and its own only");
    check_text(s.at[1].name, "beta", "the second");
    check(s.at[1].port == 80 && s.at[1].tags_count == 1, "a default, a list");
    check_text(s.at[1].tags[0], "x", "in a map");
    check(s.at[2].name[0] == '\0' && s.at[2].port == 0, "the rest is zero");
    check_text(s.labels[0].name, "one", "a name");
    check(s.labels[0].value == 1 && s.labels[1].value == 2, "and what is under it");

    memset(&s, 0x5a, sizeof s);
    check(from(CF_FIELDS_OF(sites_fields), NULL, 0, &s, &err), err.message);
    check(s.at_count == 0 && s.labels_count == 0 && s.at[0].port == 0, "none at all");
    cf_error_clear(&err);
}

static void maps_refused(const cf_pair* pairs, size_t n, const char* key,
                         const char* says) {
    sites    s;
    sites    was;
    cf_error err = CF_ERROR_INIT;

    memset(&s, 0x5a, sizeof s);
    was = s;
    check(!from(CF_FIELDS_OF(sites_fields), pairs, n, &s, &err), key);
    check_text(err.key, key, "names the key");
    has(err.message, says, "says why");
    check(memcmp(&s, &was, sizeof s) == 0, "the struct is as it was");
    cf_error_clear(&err);
}

static void test_maps_refused(void) {
    static const cf_pair none[]  = {{"srv.a.port", "2"}};
    static const cf_pair nope[]  = {{"srv.a.host", "a"}, {"srv.a.nope", "2"}};
    static const cf_pair text[]  = {{"srv", "a"}};
    static const cf_pair range[] = {{"labels.a", "100"}};
    static const cf_pair odd[]   = {{"srv.a.host", "a"}, {"srv.a.port", "3"}};
    static const cf_pair many[]  = {
        {"labels.a", "1"}, {"labels.b", "1"}, {"labels.c", "1"}};
    static const cf_pair name[] = {{"srv.a.host", "a"}, {"srv.a2345678.host", "b"}};

    maps_refused(none, 1, "srv.a.host", "required");
    maps_refused(nope, 2, "srv.a.nope", "srv.a.nope");
    maps_refused(text, 1, "srv", "srv");
    maps_refused(range, 1, "labels.a", "0..99");
    maps_refused(odd, 2, "srv.a.port", "is odd");
    maps_refused(many, 3, "labels.c",
                 "labels.c: there are more names than its member holds, which is 2");
    maps_refused(name, 2, "srv.a2345678", "the name is longer than its member");
}
#endif

static void test_maps_definitions(void) {
    static const cf_field in_list[] = {
        CF_FIELD_TABLES(sites, at, at_count, "k", site_table)};
    static const cf_field unnamed[] = {
        CF_FIELD_TABLES(routes, spare, spare_count, "k.<name>", upstream_table)};
    static const cf_field flags[]  = {CF_FIELD_TABLES_WITH(
        sites, at, at_count, "k.<name>", site_table, CF_REQUIRED, NULL)};
    static const cf_field rule[]   = {CF_FIELD_NAME(label, name),
                                      CF_FIELD_RULE(label, even),
                                      CF_FIELD_INT(label, value, "v", 1, 0, 9)};
    static const cf_field beside[] = {CF_FIELD_NAME(label, name),
                                      CF_FIELD_INT(label, value, "", 1, 0, 9),
                                      CF_FIELD_INT(label, value, "v", 1, 0, 9)};
    static const cf_field twice[]  = {CF_FIELD_NAME(label, name),
                                      CF_FIELD_NAME(label, name),
                                      CF_FIELD_INT(label, value, "v", 1, 0, 9)};
    static const cf_field value[]  = {CF_FIELD_INT(label, value, "", 1, 0, 9)};
    static const cf_field alone[]  = {CF_FIELD_NAME(label, name)};
    cf_field              t[1];
    cf_field_table        table;

    no_table(in_list, 1, "a CF_FIELD_NAME in the table of a list");
    no_table(unnamed, 1, "the table of a map has one CF_FIELD_NAME");
    no_table(flags, 1, "a map of structs has no flags");
    no_table(alone, 1, "a field: a CF_FIELD_NAME outside the table of a map");
    memcpy(t, &in_list[0], sizeof t);
    t[0].key     = "k.<name>";
    t[0].min     = (cf_i64)sizeof(label);
    t[0].text    = (const char*)&table.fields;
    table.each   = sizeof(cf_field);
    table.fields = rule;
    table.count  = 3;
    no_table(t, 1, "says more of a field, and no field before it");
    table.fields = beside;
    no_table(t, 1, "no other field is beside it");
    table.fields = twice;
    no_table(t, 1, "the table of a map has one CF_FIELD_NAME");
    table.fields = alone;
    table.count  = 1;
    no_table(t, 1, "its table has no fields but the name");
    t[0].key     = "k";
    table.fields = value;
    no_table(t, 1, "is that of a map's names");
}

typedef struct cache {
    char     dir[16];
    unsigned size;
    unsigned ports[2];
    unsigned ports_count;
} cache;

static const cf_field cache_fields[] = {
    CF_FIELD_TEXT_WITH(cache, dir, "dir", NULL, CF_REQUIRED, NULL),
    CF_FIELD_UINT(cache, size, "size", 64, 1, 512),
    CF_FIELD_UINT(cache, ports[0], "ports", 0, 1, 65535),
    CF_FIELD_LIST(cache, ports, ports_count)};

/* One table for two structs (D-292). */
static void test_under(void) {
    static const cf_pair pairs[] = {
        {"cache.a.dir", "/a"},        {"cache.b.dir", "/b"},    {"cache.b.size", "128"},
        {"cache.b.ports.count", "1"}, {"cache.b.ports.0", "9"}, {"dir", "/top"}};
    char        deep[CF_KEY_MAX];
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;
    cache       a;
    cache       z;

    check(cf_fields_define_under(b, "cache.a", CF_FIELDS_OF(cache_fields)) &&
              cf_fields_define_under(b, "cache.b", CF_FIELDS_OF(cache_fields)) &&
              cf_fields_define_under(b, NULL, CF_FIELDS_OF(cache_fields)),
          "defined three times");
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    (void)cf_builder_memory(b, "m", CF_RANK_USER_FILE, pairs, 6);
    c = cf_builder_create(b, &err);
    check(c != NULL, err.message);
    if (c == NULL) {
        return;
    }
    check(cf_fields_read_under(c, "cache.a", CF_FIELDS_OF(cache_fields), &a, &err),
          err.message);
    check(strcmp(a.dir, "/a") == 0 && a.size == 64u && a.ports_count == 0u,
          "the first");
    check(cf_fields_read_under(c, "cache.b", CF_FIELDS_OF(cache_fields), &z, &err),
          err.message);
    check(strcmp(z.dir, "/b") == 0 && z.size == 128u && z.ports_count == 1u &&
              z.ports[0] == 9u,
          "the second");
    check(cf_fields_read_under(c, "", CF_FIELDS_OF(cache_fields), &z, &err) &&
              strcmp(z.dir, "/top") == 0,
          "and one under nothing");
    memset(deep, 'k', sizeof deep);
    deep[sizeof deep - 1u] = '\0';
    check(!cf_fields_read_under(c, deep, CF_FIELDS_OF(cache_fields), &z, &err) &&
              strstr(err.message, "too long") != NULL,
          "a key that is too long there");
    cf_config_free(c);

    /* A text under a key is one where misreads are counted too. */
    b = cf_build(NULL);
    cf_builder_track_misreads(b);
    (void)cf_fields_define_under(b, "cache.a", CF_FIELDS_OF(cache_fields));
    (void)cf_builder_memory(b, "m", CF_RANK_USER_FILE, pairs, 1);
    c = cf_builder_create(b, &err);
    check(cf_fields_read_under(c, "cache.a", CF_FIELDS_OF(cache_fields), &a, &err),
          err.message);
    check_text(a.dir, "/a", "with its misreads counted");
    cf_config_free(c);

    b = cf_build(NULL);
    (void)cf_fields_define_under(b, "cache.a", CF_FIELDS_OF(cache_fields));
    c = cf_builder_create(b, &err);
    check(c == NULL && strcmp(err.key, "cache.a.dir") == 0, "a refusal names its key");
    cf_config_free(c);
    b = cf_build(NULL);
    check(!cf_fields_define_under(b, deep, CF_FIELDS_OF(cache_fields)),
          "and one is not defined");
    c = cf_builder_create(b, &err);
    check(c == NULL, "which create says");
}

int main(void) {
    test_under();
    test_defaults();
    test_values();
    test_refusals();
    test_other_configurations();
    test_definitions();
    test_required();
    test_older_tables();
    test_load();
    test_lists_empty();
    test_lists_full();
    test_lists_refused();
    test_lists_sources();
    test_lists_required();
    test_rules();
    test_lists_definitions();
    test_older_lists();
#if CF_WITH_MEMBERS
    test_tables();
    test_tables_refused();
    test_tables_other();
#endif
    test_tables_definitions();
    test_maps_definitions();
#if CF_WITH_MEMBERS
    test_maps();
    test_maps_refused();
#endif
    return cf_test_done();
}
