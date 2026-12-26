/* A program's struct written back (cf_fields_edit, Y-76, D-297). */

#include "configforge/configforge.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_edit.h"
#include "configforge/cf_fields.h"
#include "configforge/cf_platform_file.h"
#include "cf_test.h"

#include <stdio.h>
#include <string.h>

/* A build without a platform writes no file. */
#if CF_WITH_JSON && CF_WITH_EMIT && CF_WITH_WRITEBACK && CF_WITH_MEMBERS &&            \
    !CF_PLATFORM_NONE

typedef struct upstream {
    char     host[16];
    unsigned port;
    char     note[16];
} upstream;

typedef struct site {
    char name[16];
    char root[16];
    int  workers;
} site;

typedef struct settings {
    int           port;
    unsigned char small;
    cf_i64        wait;
    int           tls;
    int           level;
    char          host[16];
    char          motto[16];
    unsigned      port_list[4];
    unsigned      ports;
    char          tags[3][8];
    unsigned      tag_count;
    upstream      up[3];
    unsigned      ups;
    site          sites[3];
    unsigned      nsites;
} settings;

static const char* const levels[] = {"low", "mid", "high", NULL};

static const cf_field upstream_fields[] = {
    CF_FIELD_TEXT_WITH(upstream, host, "host", NULL, CF_REQUIRED, NULL),
    CF_FIELD_UINT(upstream, port, "port", 80, 1, 65535),
    CF_FIELD_TEXT(upstream, note, "note", NULL)};
static const cf_field_table upstream_table = {CF_FIELDS_OF(upstream_fields)};

static const cf_field site_fields[] = {CF_FIELD_NAME(site, name),
                                       CF_FIELD_TEXT(site, root, "root", "/"),
                                       CF_FIELD_INT(site, workers, "workers", 1, 1, 9)};
static const cf_field_table site_table = {CF_FIELDS_OF(site_fields)};

static const cf_field fields[] = {
    CF_FIELD_INT(settings, port, "port", 80, 1, 65535),
    CF_FIELD_UINT(settings, small, "small", 1, 0, 200),
    CF_FIELD_DURATION(settings, wait, "wait", 1000, 0, 0),
    CF_FIELD_BOOL(settings, tls, "tls", 0),
    CF_FIELD_CHOICE(settings, level, "level", 0, levels),
    CF_FIELD_TEXT(settings, host, "host", "here"),
    CF_FIELD_TEXT(settings, motto, "motto", NULL),
    CF_FIELD_UINT(settings, port_list[0], "ports", 0, 0, 0),
    CF_FIELD_LIST(settings, port_list, ports),
    CF_FIELD_TEXT(settings, tags[0], "tags", NULL),
    CF_FIELD_LIST(settings, tags, tag_count),
    CF_FIELD_TABLES(settings, up, ups, "upstream", upstream_table),
    CF_FIELD_TABLES(settings, sites, nsites, "site.<name>", site_table)};

static const char* path = "cf_fields_edit.json";

static cf_config* open_it(settings* s) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    (void)cf_fields_define(b, CF_FIELDS_OF(fields));
    check(cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path), "a file");
    (void)cf_builder_writable(b, "user");
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_fields_read(c, CF_FIELDS_OF(fields), s, &err), err.message);
    return c;
}

/* The struct saved; "" or the refusal. */
static const char* save(cf_config* c, const settings* s) {
    static cf_error err;
    cf_edit*        e;
    cf_bool         ok;

    err.size = sizeof err;
    cf_error_clear(&err);
    e = cf_edit_begin(c, "user", &err);
    if (e == NULL) {
        return err.message;
    }
    ok = cf_fields_edit(e, NULL, CF_FIELDS_OF(fields), s, NULL);
    if (cf_edit_commit(e, "test", &err) != CF_FALSE) {
        return (ok != CF_FALSE) ? "" : "committed after a refusal";
    }
    return err.message;
}

static size_t changes(cf_config* c, const settings* s) {
    cf_edit* e = cf_edit_begin(c, "user", NULL);
    size_t   n;

    check(cf_fields_edit(e, NULL, CF_FIELDS_OF(fields), s, NULL), "an edit");
    n = cf_edit_count(e);
    cf_edit_abort(e);
    return n;
}

static const char* slurp(void) {
    static char buf[2048];
    FILE*       f = fopen(path, "rb");
    size_t      n = 0;

    if (f != NULL) {
        n = fread(buf, 1, sizeof buf - 1u, f);
        (void)fclose(f);
    }
    buf[n] = '\0';
    return buf;
}

static void copy(char* to, const char* from) {
    (void)memcpy(to, from, strlen(from) + 1u);
}

/* Everything changed, saved, read again, and then made shorter. */
static void test_round(const char* file) {
    static settings s;
    static settings again;
    cf_config*      c;

    path = file;
    (void)remove(path);
    c = open_it(&s);
    check(changes(c, &s) == 0, "what was read is no change");
    s.port         = 81;
    s.small        = 200;
    s.wait         = 2500;
    s.tls          = 1;
    s.level        = 2;
    s.ports        = 2;
    s.port_list[0] = 5;
    s.port_list[1] = 6;
    s.tag_count    = 1;
    s.ups          = 2;
    s.nsites       = 2;
    copy(s.motto, "${home} \"a\"");
    copy(s.up[0].host, "a");
    s.up[0].port = 80; /* its default, and given all the same */
    copy(s.up[1].host, "b");
    s.up[1].port = 90;
    copy(s.up[1].note, "n");
    copy(s.sites[0].name, "blog");
    copy(s.sites[0].root, "/b");
    s.sites[0].workers = 1;
    copy(s.sites[1].name, "shop");
    copy(s.sites[1].root, "/");
    s.sites[1].workers = 3;
    check_text(save(c, &s), "", "saved");
    cf_config_free(c);

    c = open_it(&again);
    check(memcmp(&s, &again, sizeof s) == 0, "read as it was written");
    check(changes(c, &again) == 0, "and is no change again");
    again.port_list[1] = 7;
    check(changes(c, &again) == 1, "one element of a list in its own file");
    again.ports = 0;
    (void)memset(again.port_list, 0, sizeof again.port_list);
    again.ups = 1;
    (void)memset(&again.up[1], 0, sizeof again.up[1]);
    again.nsites   = 1;
    again.sites[0] = again.sites[1];
    (void)memset(&again.sites[1], 0, sizeof again.sites[1]);
    again.port = 80;
    check_text(save(c, &again), "", "shorter lists and a name less");
    cf_config_free(c);

    c = open_it(&s);
    check(memcmp(&s, &again, sizeof s) == 0, "read as it was written again");
    cf_config_free(c);
    (void)remove(path);
}

/* A list is an array of the file, and other keys stay as they are. */
static void test_file(void) {
    static settings s;
    cf_config*      c;
    FILE*           f;

    path = "cf_fields_edit.json";
    f    = fopen(path, "wb");
    if (f == NULL) {
        check(CF_FALSE, "a file to start from");
        return;
    }
    (void)fputs("{\"host\":\"there\",\"ports\":[1,2,3]}", f);
    (void)fclose(f);
    c       = open_it(&s);
    s.ports = 2;
    check_text(save(c, &s), "", "saved");
    has(slurp(), "\"host\": \"there\"", "what did not change");
    has(slurp(), "\"ports\": [\n    1,\n    2\n  ]", "an array");
    check(strstr(slurp(), "level") == NULL, "a default is not written");
    cf_config_free(c);
    (void)remove(path);
}

static void refused(void (*change)(settings* s), const char* why) {
    static settings s;
    cf_config*      c = open_it(&s);

    change(&s);
    has(save(c, &s), why, why);
    check(slurp()[0] == '\0', "nothing is written");
    cf_config_free(c);
}

static void out_of_range(settings* s) {
    s->port = 0;
}
static void no_choice(settings* s) {
    s->level = -1;
}
static void long_count(settings* s) {
    s->ports = 5;
}
static void no_end(settings* s) {
    (void)memset(s->host, 'x', sizeof s->host);
}
static void no_name(settings* s) {
    s->nsites = 1;
    copy(s->sites[0].name, "a.b");
}
static void one_name(settings* s) {
    s->nsites = 2;
    copy(s->sites[0].name, "a");
    copy(s->sites[1].name, "a");
}
static void test_refusals(void) {
    cf_error err = CF_ERROR_INIT;

    path = "cf_fields_edit_no.json";
    (void)remove(path);
    refused(out_of_range, "'port'");
    refused(no_choice, "level: its member is none of its names");
    refused(long_count, "ports: its count is beyond its array");
    refused(no_end, "host: its text has no end");
    refused(no_name, "site: one of its names is no part of a key");
    refused(one_name, "site: two of its structs have one name");
    check(!cf_fields_edit(NULL, NULL, CF_FIELDS_OF(fields), "", &err), "no edit");
}

#if CF_WITH_REAL
typedef struct reals {
    float  f;
    double d;
} reals;

static const cf_field real_fields[] = {CF_FIELD_REAL(reals, f, "f", 0.5, 0.0, 0.0),
                                       CF_FIELD_REAL(reals, d, "d", 0.5, 0.0, 0.0)};

static float not_a_number(void) {
    static const float zero = 0.0F;
    const float        big  = 3.0e38F;
    const float        inf  = big * (big + zero);

    return inf - inf;
}

/* A float is written as short as it was, and under a key of the program's. */
static void test_reals(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;
    cf_edit*    e;
    reals       r;

    path = "cf_fields_edit_real.json";
    (void)remove(path);
    (void)cf_fields_define_under(b, "a.b", CF_FIELDS_OF(real_fields));
    check(cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path), "a file");
    (void)cf_builder_writable(b, "user");
    c   = cf_builder_create(b, &err);
    r.f = 0.1F;
    r.d = 0.1;
    e   = cf_edit_begin(c, "user", &err);
    check(cf_fields_edit(e, "a.b", CF_FIELDS_OF(real_fields), &r, &err), err.message);
    check(cf_edit_commit(e, NULL, &err), err.message);
    has(slurp(), "\"d\": 0.1,", "a double");
    has(slurp(), "\"f\": 0.1\n", "a float");
    /* Not a number is neither less nor more than what is there, and still another. */
    r.f = not_a_number();
    e   = cf_edit_begin(c, "user", &err);
    check(cf_fields_edit(e, "a.b", CF_FIELDS_OF(real_fields), &r, &err), err.message);
    check(cf_edit_count(e) == 2u, "a NaN is a change, as 0.1 is");
    cf_edit_abort(e);
    cf_config_free(c);
    (void)remove(path);
}
#endif

/* cf_edit_changes by hand: what is before `from`, a table that is unset, a list in a
   list's table. */
typedef struct loose {
    char     names[2][8];
    unsigned count;
} loose;

static const cf_field loose_fields[] = {
    CF_FIELD_TEXT_WITH(loose, names[0], "names", NULL, CF_NULLABLE, NULL),
    CF_FIELD_LIST(loose, names, count)};

/* A list that there is none of, given in an edit and then given empty: the last says.
 */
static void test_empty_again(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;
    cf_edit*    e;
    loose       s;

    path = "cf_fields_edit_loose.json";
    (void)cf_fields_define(b, CF_FIELDS_OF(loose_fields));
    check(cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path), "a file");
    (void)cf_builder_writable(b, "user");
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_fields_read(c, CF_FIELDS_OF(loose_fields), &s, &err),
          err.message);
    e = cf_edit_begin(c, "user", &err);
    (void)strcpy(s.names[0], "one");
    s.count = 1u;
    check(cf_fields_edit(e, NULL, CF_FIELDS_OF(loose_fields), &s, &err), err.message);
    check(cf_edit_count(e) == 2u, "an element and the length");
    s.count = 0u;
    check(cf_fields_edit(e, NULL, CF_FIELDS_OF(loose_fields), &s, &err), err.message);
    check(cf_edit_count(e) == 0u, "nothing is left of the first");
    cf_edit_abort(e);
    cf_config_free(c);
}

/* A null in the file gives way to the table or the list that is written there. */
static void test_over_null(void) {
    static const char* const was[] = {"{\"t\": null}", "{\"t\": {\"n\": null}}"};
    cf_error                 err   = CF_ERROR_INIT;
    size_t                   i;

    path = "cf_edit_null.json";
    for (i = 0; i < sizeof was / sizeof was[0]; ++i) {
        cf_builder* b = cf_build(NULL);
        cf_config*  c;
        cf_edit*    e;
        cf_bool     ok;

        (void)spill(path, was[i]);
        (void)cf_builder_int(b, "t.n.x", 0, 0, 9, 0);
        check(cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path), "a file");
        (void)cf_builder_writable(b, "user");
        c = cf_builder_create(b, &err);
        check(c != NULL, err.message);
        e = cf_edit_begin(c, "user", &err);
        check(cf_edit_set_int(e, "t.n.x", 4), "a change");
        ok = cf_edit_commit(e, NULL, &err);
        check(ok, err.message);
        cf_config_free(c);
        check(strstr(slurp(), "\"x\": 4") != NULL && strstr(slurp(), "null") == NULL,
              slurp());
    }
    (void)remove(path);
}

static void test_changes(void) {
    static cf_error err;
    cf_builder*     b = cf_build(NULL);
    cf_config*      c;
    cf_edit*        e;

    err.size = sizeof err;
    path     = "cf_edit_changes.json";
    (void)spill(path, "{\"n\": 1, \"site\": {\"a\": \"x\", \"b\": \"y\"},"
                      " \"s\": [{\"p\": [1, 2]}, {\"p\": [3]}]}");
    (void)cf_builder_int(b, "n", 0, 0, 9, 0);
    check(cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path), "a file");
    (void)cf_builder_writable(b, "user");
    cf_builder_unknown(b, CF_UNKNOWN_IGNORE);
    c = cf_builder_create(b, &err);
    check(c != NULL, err.message);

    e = cf_edit_begin(c, "user", NULL);
    check(cf_edit_set_int(e, "n", 1) && cf_edit_changes(e, 1) && cf_edit_count(e) == 1,
          "what is before `from` stays");
    check(cf_edit_changes(e, 0) && cf_edit_count(e) == 0, "and goes with the rest");
    check(cf_edit_set_int(e, "n", 2) && cf_edit_unset(e, "gone") &&
              cf_edit_changes(e, 0) && cf_edit_count(e) == 1,
          "an absent key unset is no change");
    check(cf_edit_unset(e, "site") && cf_edit_set_text(e, "site.b", "y") &&
              cf_edit_changes(e, 1) && cf_edit_count(e) == 2,
          "a table unset but for one name");
    check(cf_edit_commit(e, NULL, &err), err.message);
    cf_config_free(c);
    check(strstr(slurp(), "\"x\"") == NULL && strstr(slurp(), "\"y\"") != NULL,
          "one name is gone");
    (void)remove(path);
    check(cf_edit_changes(NULL, 0) == CF_FALSE, "no edit");
}

/* Two structs written into one edit: the second is what is written. */
static void test_changes_again(void) {
    static cf_error err;
    cf_builder*     b = cf_build(NULL);
    cf_config*      c;
    cf_edit*        e;
    size_t          from;
    char            q[24];
    const char*     at;
    cf_def          d;

    err.size = sizeof err;
    path     = "cf_edit_again.json";
    (void)spill(path, "{\"m\": {\"a\": 1, \"old\": 5},"
                      " \"s\": [{\"n\": 1, \"x\": 10}, {\"n\": 2, \"x\": 20}]}");
    cf_def_init(&d, CF_TYPE_INT, "s.*.n");
    (void)cf_builder_define(b, &d);
    check(cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path), "a file");
    (void)cf_builder_writable(b, "user");
    cf_builder_unknown(b, CF_UNKNOWN_IGNORE);
    c = cf_builder_create(b, &err);
    check(c != NULL, err.message);
    e = cf_edit_begin(c, "user", NULL);
    check(cf_edit_set_int(e, "m.b", 9), "a name of the caller's own");

    /* the first: a and b are 2, old is no more, the list loses its first */
    from = cf_edit_count(e);
    check(cf_edit_unset(e, "m") && cf_edit_set_int(e, "m.a", 2) &&
              cf_edit_set_int(e, "m.b", 2) && cf_edit_set_int(e, "s.0.n", 2) &&
              cf_edit_set_int(e, "s.count", 1) && cf_edit_changes(e, from),
          "the first");
    /* the second: a as it was in the file, no b, a new one; the list as it was */
    from = cf_edit_count(e);
    check(cf_edit_unset(e, "m") && cf_edit_set_int(e, "m.a", 1) &&
              cf_edit_set_int(e, "m.c", 3) && cf_edit_set_int(e, "s.0.n", 1) &&
              cf_edit_set_int(e, "s.1.n", 2) && cf_edit_set_int(e, "s.count", 2) &&
              cf_edit_changes(e, from),
          "the second");
    (void)cf_fmt(q, sizeof q, "%zu", cf_edit_count(e));
    check(cf_edit_count(e) == 2, q); /* m.c, and m.old unset */
    check(cf_edit_commit(e, NULL, &err), err.message);
    cf_config_free(c);
    check(strstr(slurp(), "\"b\"") == NULL && strstr(slurp(), "old") == NULL &&
              strstr(slurp(), "\"a\": 1") != NULL &&
              strstr(slurp(), "\"c\": 3") != NULL,
          slurp());
    /* what the program does not know, at its place */
    at = strstr(slurp(), "\"x\": 10");
    check(at != NULL && strstr(at, "\"n\": 2") != NULL &&
              strstr(at, "\"x\": 20") != NULL,
          slurp());
    (void)remove(path);
}

/* How many changes are left of one that makes the list whose length is `key` empty. */
static size_t emptied(cf_edit* e, const char* key) {
    const size_t from = cf_edit_count(e);

    check(cf_edit_set_int(e, key, 0) && cf_edit_changes(e, from), key);
    return cf_edit_count(e) - from;
}

typedef struct maybe {
    int      n[3];
    unsigned count;
} maybe;

static const cf_field maybe_fields[] = {
    CF_FIELD_INT_WITH(maybe, n[0], "n", 0, 0, 0, CF_REQUIRED | CF_NULLABLE, NULL),
    CF_FIELD_LIST(maybe, n, count)};

static cf_config* maybe_open(maybe* m) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    (void)cf_fields_define(b, CF_FIELDS_OF(maybe_fields));
    check(cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path), "a file");
    (void)cf_builder_writable(b, "user");
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_fields_read(c, CF_FIELDS_OF(maybe_fields), m, &err),
          err.message);
    return c;
}

/* A list that may be null: none and an empty one are two things, but not in a struct,
   which leaves it as it is. */
static void test_empty(void) {
    static const char* const before[] = {"{\"n\": null}", "{\"n\": []}"};
    cf_error                 err      = CF_ERROR_INIT;
    size_t                   i;

    path = "cf_edit_empty.json";
    for (i = 0; i < sizeof before / sizeof before[0]; ++i) {
        maybe      m;
        cf_config* c;
        cf_edit*   e;
        cf_bool    ok;

        (void)memset(&m, 0, sizeof m);
        (void)spill(path, before[i]);
        c = maybe_open(&m);
        check(m.count == 0u && cf_has(c, "n.count") == (i != 0u), before[i]);
        e = cf_edit_begin(c, "user", &err);
        check(cf_fields_edit(e, NULL, CF_FIELDS_OF(maybe_fields), &m, NULL) &&
                  cf_edit_count(e) == 0u,
              "the struct changes nothing");
        check(emptied(e, "n.count") == ((i == 0u) ? 1u : 0u), "none made an empty one");
        ok = cf_edit_commit(e, NULL, &err);
        check(ok, err.message);
        cf_config_free(c);
        check(strstr(slurp(), "\"n\": []") != NULL, slurp());
        c = maybe_open(&m);
        check(cf_has(c, "n.count"), "and it is there");
        cf_config_free(c);
    }
    (void)remove(path);
}

#endif

int main(void) {
/* A build without a platform writes no file. */
#if CF_WITH_JSON && CF_WITH_EMIT && CF_WITH_WRITEBACK && CF_WITH_MEMBERS &&            \
    !CF_PLATFORM_NONE
    test_round("cf_fields_edit.json");
#if CF_WITH_TOML
    test_round("cf_fields_edit.toml");
#endif
#if CF_WITH_INI
    test_round("cf_fields_edit.ini");
#endif
    test_file();
    test_refusals();
    test_changes();
    test_changes_again();
    test_over_null();
    test_empty_again();
    test_empty();
#if CF_WITH_REAL
    test_reals();
#endif
#endif
    return cf_test_done();
}
