/*
 * test_overrides.c - an override file the library owns (F-2a, D-128,
 * D-225): a file source that cf_write commits to once the program has
 * granted it. The file is read, the change applied, and the whole
 * document written back in its own format; a file the library cannot
 * read, a value the contract refuses and a document the format cannot
 * hold all leave the bytes as they were.
 */

#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200112L /* umask, chmod, stat */
#endif

#include <configforge/configforge.h>
#include <configforge/cf_source.h>
#include <configforge/cf_numeric.h>
#include <configforge/cf_platform.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if CF_PLATFORM_POSIX && !defined(__wasi__)
#include <sys/stat.h>
#include <sys/types.h>
#endif

#include "cf_test.h"

#if CF_WITH_WRITEBACK && CF_WITH_JSON

/* The whole file, or "" when it cannot be opened. */
static const char* slurp(const char* path) {
    static char buf[4096];
    FILE*       f = fopen(path, "rb");
    size_t      n = 0;

    if (f != NULL) {
        n = fread(buf, 1, sizeof buf - 1, f);
        (void)fclose(f);
    }
    buf[n] = '\0';
    return buf;
}

static cf_bool exists(const char* path) {
    FILE* f = fopen(path, "rb");

    if (f == NULL) {
        return CF_FALSE;
    }
    (void)fclose(f);
    return CF_TRUE;
}

static void put_bytes(const char* path, const void* data, size_t n) {
    FILE* f = fopen(path, "wb");

    if (f != NULL) {
        (void)fwrite(data, 1, n, f);
        (void)fclose(f);
    }
}

static void put(const char* path, const char* text) {
    put_bytes(path, text, strlen(text));
}

/* The contract, then the overrides file `path` as "user"; granted
   writing when `grant`. */
static cf_config* build(const char* path, cf_bool grant, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    (void)cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    (void)cf_builder_text(b, "log.level", "info", 0);
    (void)cf_builder_bool(b, "tls.enabled", CF_FALSE, 0);
    (void)cf_builder_text(b, "other.key", "", 0);
    (void)cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path);
    if (grant) {
        (void)cf_builder_writable(b, "user");
    }
    return cf_builder_create(b, err);
}

/* What a plain file source reads from `path`: the file as any file. */
static cf_config* reread(const char* path, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    (void)cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    (void)cf_builder_text(b, "log.level", "info", 0);
    (void)cf_builder_bool(b, "tls.enabled", CF_FALSE, 0);
    (void)cf_builder_text(b, "other.key", "", 0);
    (void)cf_builder_file(b, "user", CF_RANK_USER_FILE, path, NULL, 0);
    return cf_builder_create(b, err);
}

static void set_int(cf_write_item* it, const char* key, cf_i64 v) {
    it->key = key;
    it->op  = CF_WRITE_SET;
    cf_value_int(&it->value, v);
}

static void set_text(cf_write_item* it, const char* key, const char* v) {
    it->key = key;
    it->op  = CF_WRITE_SET;
    cf_value_text(&it->value, v, strlen(v));
}

static void set_bool(cf_write_item* it, const char* key, cf_bool v) {
    it->key = key;
    it->op  = CF_WRITE_SET;
    cf_value_bool(&it->value, v);
}

static void drop(cf_write_item* it, const char* key) {
    it->key = key;
    it->op  = CF_WRITE_DELETE;
    cf_value_null(&it->value);
}

/* (a) to (c): the first write makes the file, a second keeps what the
   first wrote, a delete takes a key out. */
static void test_create_keep_delete(void) {
    static const char path[] = "cf_ov.json";
    cf_error          err    = CF_ERROR_INIT;
    cf_write_item     items[2];
    cf_config*        c;
    char              text[1024];

    (void)remove(path);
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "(a) a missing overrides file is no error");
    if (c == NULL) {
        return;
    }
    set_int(&items[0], "server.port", 9000);
    set_text(&items[1], "log.level", "debug");
    check(cf_write(c, "user", items, 2, "t", &err), "(a) the first write");
    check(exists(path), "(a) makes the file");
    cf_config_free(c);

    c = reread(path, &err);
    check(c != NULL, "(a) a plain file source reads it");
    if (c != NULL) {
        check(cf_get_int(c, "server.port", 0) == 9000, "(a) server.port is 9000");
        check_text(cf_get_text(c, "log.level", ""), "debug", "(a) log.level is debug");
        cf_config_free(c);
    }
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "(a) and so does the overrides source");
    if (c == NULL) {
        return;
    }
    (void)cf_explain(c, "server.port", text, sizeof text);
    has(text, "user", "(a) explain names the source");
    has(text, "cf_ov.json:", "(a) and the file, with its place");

    set_text(&items[0], "log.level", "warn");
    set_bool(&items[1], "tls.enabled", CF_TRUE);
    check(cf_write(c, "user", items, 2, "t", &err), "(b) a second write");
    cf_config_free(c);
    c = reread(path, &err);
    if (c != NULL) {
        check(cf_get_int(c, "server.port", 0) == 9000, "(b) server.port is kept");
        check_text(cf_get_text(c, "log.level", ""), "warn", "(b) log.level changed");
        check(cf_get_bool(c, "tls.enabled", CF_FALSE), "(b) tls.enabled added");
        cf_config_free(c);
    }

    c = build(path, CF_TRUE, &err);
    if (c == NULL) {
        return;
    }
    drop(&items[0], "log.level");
    drop(&items[1], "no.such.key");
    check(cf_write(c, "user", items, 2, "t", &err),
          "(c) a delete, and a delete of a key the file lacks");
    cf_config_free(c);
    lacks(slurp(path), "log", "(c) the key is out of the file");
    c = reread(path, &err);
    if (c != NULL) {
        check_text(cf_get_text(c, "log.level", ""), "info", "(c) the default is back");
        check(cf_get_int(c, "server.port", 0) == 9000, "(c) the rest stays");
        cf_config_free(c);
    }
    (void)remove(path);
}

/* (d) to (f): not granted, refused by the contract, a file the library
   cannot read: nothing written. */
static void test_refusals(void) {
    static const char path[] = "cf_ov.json";
    cf_error          err    = CF_ERROR_INIT;
    cf_write_item     one;
    cf_config*        c;
    char              before[1024];

    (void)remove(path);
    c = build(path, CF_FALSE, &err);
    if (c != NULL) {
        set_int(&one, "server.port", 9000);
        check(!cf_write(c, "user", &one, 1, "t", &err) && err.code == CF_E_POLICY,
              "(d) not granted: CF_E_POLICY");
        check(!exists(path), "(d) and no file");
        cf_config_free(c);
    }
    put(path, "{\"server\": {\"port\": 9100}}\n");
    cf_fmt(before, sizeof before, "%s", slurp(path));
    c = build(path, CF_FALSE, &err);
    if (c != NULL) {
        check(!cf_write(c, "user", &one, 1, "t", &err) && err.code == CF_E_POLICY,
              "(d) not granted, with a file");
        check_text(slurp(path), before, "(d) the file as it was");
        cf_config_free(c);
    }

    c = build(path, CF_TRUE, &err);
    if (c != NULL) {
        set_int(&one, "server.port", 99999);
        check(!cf_write(c, "user", &one, 1, "t", &err) && err.code == CF_E_VALIDATE,
              "(e) the contract refuses 99999");
        check_text(slurp(path), before, "(e) the file as it was");
        cf_config_free(c);
    }

    (void)remove(path);
    c = build(path, CF_TRUE, &err);
    if (c != NULL) {
        put(path, "{ bad");
        set_int(&one, "server.port", 9000);
        check(!cf_write(c, "user", &one, 1, "t", &err) && err.code == CF_E_SOURCE,
              "(f) a file the reader refuses: CF_E_SOURCE");
        has(err.message, "cf_ov.json:1", "(f) with the reader's place");
        check_text(slurp(path), "{ bad", "(f) and the file is not replaced");
        cf_config_free(c);
    }
    (void)remove(path);
}

/* (g): a derived configuration writes through its stand-in. */
static void test_derived(void) {
    static const char path[] = "cf_ov.json";
    cf_error          err    = CF_ERROR_INIT;
    cf_write_item     one;
    cf_config*        c;
    cf_config*        d;
    static cf_pair    pairs[] = {{"log.level", "warn"}};

    (void)remove(path);
    c = build(path, CF_TRUE, &err);
    if (c == NULL) {
        return;
    }
    d = cf_derive(c, "admin", pairs, 1, &err);
    check(d != NULL, "(g) derive");
    if (d != NULL) {
        set_int(&one, "server.port", 9300);
        check(cf_write(d, "user", &one, 1, "t", &err),
              "(g) cf_write through the derived configuration");
        cf_config_free(d);
    }
    cf_config_free(c);
    c = reread(path, &err);
    if (c != NULL) {
        check(cf_get_int(c, "server.port", 0) == 9300, "(g) the file holds it");
        cf_config_free(c);
    }
    (void)remove(path);
}

/* (h): every format that is written, by the file's name. */
static void one_format(const char* path, const char* what) {
    cf_error      err = CF_ERROR_INIT;
    cf_write_item items[2];
    cf_config*    c;
    char          label[128];

    (void)remove(path);
    c = build(path, CF_TRUE, &err);
    cf_fmt(label, sizeof label, "(h) %s: the overrides source", what);
    check(c != NULL, label);
    if (c == NULL) {
        return;
    }
    set_int(&items[0], "server.port", 9400);
    set_text(&items[1], "log.level", "debug");
    cf_fmt(label, sizeof label, "(h) %s: written", what);
    check(cf_write(c, "user", items, 2, "t", &err), label);
    cf_config_free(c);
    c = reread(path, &err);
    cf_fmt(label, sizeof label, "(h) %s: read back", what);
    check(c != NULL && cf_get_int(c, "server.port", 0) == 9400 &&
              strcmp(cf_get_text(c, "log.level", ""), "debug") == 0,
          label);
    cf_config_free(c);
    (void)remove(path);
}

static void test_formats(void) {
#if CF_WITH_TOML
    one_format("cf_ov.toml", "TOML");
#endif
#if CF_WITH_INI
    one_format("cf_ov.ini", "INI");
#endif
#if CF_WITH_YAML
    one_format("cf_ov.yaml", "YAML");
#endif
#if CF_WITH_CBOR
    one_format("cf_ov.cbor", "CBOR");
#endif
#if CF_WITH_XML
    one_format("cf_ov.xml", "XML");
#endif
}

/* (i), (j): a format that is not written, a name that is no format, an
   encoding other than UTF-8: refused when the configuration is made. */
static void refused_at_create(const char* path, unsigned flags, const char* words,
                              const char* what) {
    cf_error               err = CF_ERROR_INIT;
    cf_builder*            b   = cf_build(NULL);
    cf_file_source_options o;
    cf_config*             c;

    cf_file_source_options_init(&o);
    o.flags    = flags;
    o.writable = CF_TRUE;
    (void)cf_builder_file_with(b, "user", CF_RANK_USER_FILE, path, &o);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_CAPABILITY, what);
    has(err.message, words, what);
    cf_config_free(c);
}

static void test_not_writable(void) {
#if CF_WITH_PROPERTIES
    refused_at_create("cf_ov.properties", CF_OPTIONAL, "can be read but not written",
                      "(i) .properties is read, not written");
#endif
    refused_at_create("cf_ov.zzz", CF_OPTIONAL, "no format is called by its name",
                      "(i) a name that is no format");
    refused_at_create("cf_ov.cfx.json", CF_OPTIONAL,
                      "cannot use include, import or expr",
                      "a writable source cannot use implicit extensions");
    refused_at_create("cf_ov.json",
                      (unsigned)CF_OPTIONAL | (unsigned)CF_ENCODING_UTF16LE,
                      "an overrides file is UTF-8", "(j) UTF-16 is refused");
}

/* (k): a document the format cannot hold leaves the old bytes. */
static void test_emit_refused(void) {
#if CF_WITH_INI
    static const char path[] = "cf_ov.ini";
    cf_error          err    = CF_ERROR_INIT;
    cf_write_item     one;
    cf_config*        c;

    put(path, "[server]\nport = 9500\n");
    c = build(path, CF_TRUE, &err);
    if (c != NULL) {
        set_text(&one, "log.level", "two\nlines \"and\" 'quotes'\n");
        check(!cf_write(c, "user", &one, 1, "t", &err), "(k) INI cannot hold the text");
        check_text(slurp(path), "[server]\nport = 9500\n", "(k) the old bytes stay");
        cf_config_free(c);
    }
    (void)remove(path);
#endif
}

static void test_empty_without_diagnostics(void) {
#if CF_WITH_INI
    static const char path[] = "cf_ov_empty.ini";
    cf_error          err    = CF_ERROR_INIT;
    cf_write_item     one;
    cf_config*        c;

    put(path, "[server]\nport = 9500\n");
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "build the INI source for an empty result");
    if (c != NULL) {
        drop(&one, "server.port");
        check(cf_write(c, "user", &one, 1, "t", NULL),
              "empty INI can be saved without a diagnostic buffer");
        check(exists(path), "the empty INI file exists");
        check_text(slurp(path), "", "the empty INI file has no bytes");
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
#endif
}

static void test_write_order(void) {
    static const char path[] = "cf_ov_order.json";
    cf_error          err    = CF_ERROR_INIT;
    cf_write_item     changes[5];
    cf_config*        c;

    put(path, "{\"server\":{\"port\":9500},\"log\":{\"level\":\"info\"},"
              "\"other\":{\"key\":\"kept\"}}\n");
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "build overrides for ordered edits");
    if (c != NULL) {
        drop(&changes[0], "server.port");
        drop(&changes[1], "server.port");
        set_int(&changes[2], "server.port", 9600);
        set_text(&changes[3], "log.level", "debug");
        drop(&changes[4], "log.level");
        check(cf_write(c, "user", changes, 5, "t", &err), "ordered edits succeed");
        cf_config_free(c);
        c = reread(path, &err);
        check(c != NULL && cf_get_int(c, "server.port", 0) == 9600,
              "the last SET supersedes both earlier DELETEs");
        check(c != NULL && strcmp(cf_get_text(c, "log.level", ""), "info") == 0,
              "the last DELETE removes the SET value");
        check(c != NULL && strcmp(cf_get_text(c, "other.key", ""), "kept") == 0,
              "unrelated keys are preserved");
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}

#define BULK 4000

/* The time to delete every key but one of an overrides file of `n` keys,
   one of them set again after its delete; negative if it went wrong. */
static double bulk_delete(size_t n) {
    static const char    path[] = "cf_ov_bulk.json";
    static char          keys[BULK][8];
    static cf_write_item changes[BULK + 1];
    cf_error             err = CF_ERROR_INIT;
    cf_config*           c;
    FILE*                f;
    clock_t              t0;
    double               ms = -1.0;
    size_t               i;

    if (n == 0 || n > BULK) {
        return -1.0;
    }
    f = fopen(path, "wb");
    if (f == NULL) {
        return -1.0;
    }
    fputc('{', f);
    for (i = 0; i < n; ++i) {
        keys[i][0] = 'k';
        keys[i][1] = (char)('0' + i / 1000 % 10);
        keys[i][2] = (char)('0' + i / 100 % 10);
        keys[i][3] = (char)('0' + i / 10 % 10);
        keys[i][4] = (char)('0' + i % 10);
        keys[i][5] = '\0';
        fprintf(f, "%s\"%s\":1", i ? "," : "", keys[i]);
        drop(&changes[i], keys[i]);
    }
    fputs("}\n", f);
    (void)fclose(f);
    set_int(&changes[n], keys[n / 2], 7);
    c = build(path, CF_TRUE, &err);
    if (c != NULL) {
        t0 = clock();
        if (cf_write(c, "user", changes, n + 1u, "t", &err)) {
            ms = (double)(clock() - t0) * 1000.0 / (double)CLOCKS_PER_SEC;
        }
        cf_config_free(c);
    }
    c = reread(path, &err);
    if (c == NULL || cf_get_int(c, keys[n / 2], 0) != 7 || cf_has(c, keys[0]) ||
        cf_has(c, keys[n - 1])) {
        ms = -1.0;
    }
    cf_config_free(c);
    cf_error_clear(&err);
    (void)remove(path);
    return ms;
}

/* Deleting costs about as much a key in a long batch as in a short one. */
static void test_bulk_delete(void) {
    double small = 0.0;
    double large;
    double t;
    int    i;

    for (i = 0; i < 8; ++i) {
        t = bulk_delete(BULK / 8);
        check(t >= 0.0, "a batch of deletes, and a set after one, is written");
        small += t;
    }
    large = bulk_delete(BULK);
    check(large >= 0.0, "a long batch is written");
    printf("  %d deletes as 8 x %d: %.1f ms, at once: %.1f ms\n", BULK, BULK / 8, small,
           large);
    if (small < 5.0 || getenv("CF_UNDER_VALGRIND") != NULL) {
        printf("  (too fast to compare; ratio not checked)\n");
        return;
    }
    check(large < small * 3.0, "a batch of deletes is not quadratic");
}

static void test_array_write_contract(void) {
    static const char path[] = "cf_ov_array.json";
    static const char before[] =
        "{\"servers\":[\"a\",\"b\"],\"server\":{\"port\":9500}}\n";
    cf_error      err = CF_ERROR_INIT;
    cf_write_item items[2];
    cf_config*    c;

    put(path, before);
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "build the overrides source containing an array");
    if (c != NULL) {
        drop(&items[0], "servers.0");
        set_int(&items[1], "server.port", 9600);
        check(!cf_write(c, "user", items, 2, "t", &err) && err.code == CF_E_CAPABILITY,
              "a partial array deletion refuses the whole batch");
        check_text(slurp(path), before, "a refused batch leaves the original bytes");
        check(cf_write(c, "user", &items[1], 1, "t", &err),
              "a scalar change beside the unchanged array succeeds");
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}

static void test_writeback_types_and_shapes(void) {
    static const char path[] = "cf_ov_shape.json";
    static const char before[] =
        "{\"server\":{\"port\":9000},\"pool\":{\"0\":\"first\",\"count\":1},"
        "\"zero\":{\"count\":0},\"outer\":[{\"0\":7,\"count\":1},[1,2]]}\n";
    cf_error      err = CF_ERROR_INIT;
    cf_write_item item;
    cf_config*    c;
    cf_config*    saved;

    put(path, before);
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "build nested numeric-key objects and real arrays");
    if (c != NULL) {
        set_int(&item, "outer.count", 1);
        check(!cf_write(c, "user", &item, 1, "t", &err),
              "an array with a conflicting count is refused");
        check_text(slurp(path), before, "invalid array edit leaves original bytes");
        set_int(&item, "server.port", 9501);
        check(cf_write(c, "user", &item, 1, "t", &err), "save the unrelated change");
        has(slurp(path), "\"pool\": {", "numeric-key object stays an object");
        has(slurp(path), "\"zero\": {", "a zero-count object stays an object");
        has(slurp(path), "\"outer\": [", "a genuine outer array stays an array");
        has(slurp(path), "\"0\": 7", "an object inside an array stays an object");
        saved = reread(path, &err);
        check(saved != NULL && cf_get_int(saved, "server.port", 0) == 9501 &&
                  cf_get_int(saved, "outer.1.1", 0) == 2 &&
                  strcmp(cf_get_text(saved, "pool.0", ""), "first") == 0,
              "the saved structure rereads, including an inner array");
        cf_config_free(saved);
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}

#if CF_WITH_INI || CF_WITH_YAML
static cf_config* build_unit_overrides(const char* path, const cf_unit* unit,
                                       cf_error* err) {
    cf_builder* b = cf_build(NULL);
    cf_def      d;

    cf_def_init(&d, CF_TYPE_INT, "timeout");
    d.unit = unit;
    check(cf_builder_define(b, &d), "define a duration requiring explicit units");
    check(cf_builder_int(b, "p", 1, 0, 100, 0), "define an unrelated setting");
    check(cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path),
          "add the unit overrides source");
    check(cf_builder_writable(b, "user"), "grant writing");
    return cf_builder_create(b, err);
}

#endif

#if CF_WITH_INI
static void test_writeback_ini_units(void) {
    static const char path[]   = "cf_ov_units.ini";
    static const char before[] = "timeout=12s\np=1\n";
    cf_unit           unit     = *cf_unit_duration_get();
    cf_error          err      = CF_ERROR_INIT;
    cf_write_item     edit;
    cf_config*        c;

    unit.options.allow_bare = CF_FALSE;
    put(path, before);
    c = build_unit_overrides(path, &unit, &err);
    check(c != NULL && cf_get_int(c, "timeout", 0) == 12000,
          "INI duration with suffix loads under a strict definition");
    if (c != NULL) {
        set_int(&edit, "timeout", 9502);
        check(cf_write(c, "user", &edit, 1, "t", &err),
              "write the typed duration in unit notation");
        cf_config_free(c);
        c = build_unit_overrides(path, &unit, &err);
        check(c != NULL && cf_get_int(c, "timeout", 0) == 9502,
              "INI round-trips the typed duration without changing its unit");
        cf_config_free(c);
    }

    unit.format = NULL;
    put(path, before);
    c = build_unit_overrides(path, &unit, &err);
    check(c != NULL, "a strict unit without a formatter can still be read");
    if (c != NULL) {
        set_int(&edit, "timeout", 9502);
        check(!cf_write(c, "user", &edit, 1, "t", &err) && err.code == CF_E_CAPABILITY,
              "a unit value that cannot be rendered is refused");
        check_text(slurp(path), before, "the original INI remains byte-identical");
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}
#endif

#if CF_WITH_YAML
static void test_writeback_yaml_plain_refusal(void) {
    static const char path[]   = "cf_ov_plain_refuse.yaml";
    static const char before[] = "server:\n  port: 9000\nnote: one\ttwo\n";
    cf_error          err      = CF_ERROR_INIT;
    cf_write_item     it;
    cf_config*        c;

    put(path, before);
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "the existing YAML plain token with a tab is readable");
    if (c != NULL) {
        set_int(&it, "server.port", 9502);
        check(!cf_write(c, "user", &it, 1, "t", NULL),
              "an unsupported plain token refuses the update without diagnostics");
        check_text(slurp(path), before, "YAML write refusal preserves every byte");
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}

static void test_writeback_yaml_units(void) {
    static const char path[] = "cf_ov_units.yaml";
    cf_unit           unit   = *cf_unit_duration_get();
    cf_error          err    = CF_ERROR_INIT;
    cf_write_item     edit;
    cf_config*        c;

    unit.options.allow_bare = CF_FALSE;
    put(path, "timeout: !!int 12\np: 1\n");
    c = build_unit_overrides(path, &unit, &err);
    check(c != NULL && cf_get_int(c, "timeout", 0) == 12,
          "an authored int tag denotes base units");
    if (c != NULL) {
        set_int(&edit, "p", 2);
        check(cf_write(c, "user", &edit, 1, "t", &err), "save unrelated key");
        has(slurp(path), "timeout: !!int 12", "the original int tag survives");
        cf_config_free(c);
    }
    put(path, "timeout: 12s\np: 1\n");
    c = build_unit_overrides(path, &unit, &err);
    check(c != NULL && cf_get_int(c, "timeout", 0) == 12000,
          "an untagged duration with a suffix remains valid");
    if (c != NULL) {
        set_int(&edit, "timeout", 9502);
        check(cf_write(c, "user", &edit, 1, "t", &err),
              "a typed edit can directly write a value in base units");
        has(slurp(path), "timeout: !!int 9502", "a typed edit writes an int tag");
        cf_config_free(c);
        c = build_unit_overrides(path, &unit, &err);
        check(c != NULL && cf_get_int(c, "timeout", 0) == 9502,
              "the exact base-unit value reloads with the same contract");
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}

static void test_writeback_yaml_plain(void) {
    static const char path[]   = "cf_ov_plain.yaml";
    static const char before[] = "server:\n  port: 9000\n"
                                 "plain_number: 0042\n"
                                 "quoted_number: \"0042\"\n"
                                 "plain_bool: true\n"
                                 "plain_null: null\n"
                                 "items: [42, \"42\", false]\n"
                                 "note: room for two\n";
    cf_error          err      = CF_ERROR_INIT;
    cf_write_item     it;
    cf_config*        c;
    cf_config*        saved;

    put(path, before);
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "build YAML with plain and quoted values");
    if (c != NULL) {
        set_int(&it, "server.port", 9502);
        check(cf_write(c, "user", &it, 1, "t", &err), "save the YAML edit");
        has(slurp(path), "plain_number: 0042", "keep exact plain number spelling");
        has(slurp(path), "quoted_number: \"0042\"", "quoted number remains text");
        has(slurp(path), "plain_bool: true", "plain boolean remains unquoted");
        has(slurp(path), "plain_null: null", "null remains null");
        has(slurp(path), "- 42\n", "plain sequence scalar stays unquoted");
        has(slurp(path), "- \"42\"\n", "quoted sequence scalar remains text");
        has(slurp(path), "note: room for two", "ordinary plain text stays plain");
        saved = reread(path, &err);
        check(saved != NULL && cf_get_int(saved, "server.port", 0) == 9502 &&
                  cf_get_bool(saved, "plain_bool", CF_FALSE),
              "the saved YAML still reads with the plain boolean inferred");
        cf_config_free(saved);
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}
#endif

static void test_writeback_dotted_member_refusal(void) {
    static const struct {
        const char* path;
        const char* doc;
    } cases[] = {
        {"cf_ov_dotted.json", "{\"keep.name\":\"a\",\"p\":1}\n"},
        {"cf_ov_dotted.json", "{\"keep.u\\u002en\":{},\"p\":1}\n"},
        {"cf_ov_dotted.json", "{\"keep\":[{\"name.part\":[1]}],\"p\":1}\n"},
#if CF_WITH_YAML
        {"cf_ov_dotted.yaml", "keep.name: one\np: 1\n"},
#endif
#if CF_WITH_TOML
        {"cf_ov_dotted.toml", "'keep.name' = 'one'\np = 1\n"},
#endif
    };
    cf_error      err = CF_ERROR_INIT;
    cf_write_item edit;
    size_t        i;

    set_int(&edit, "p", 2);
    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        cf_config* c;
        put(cases[i].path, cases[i].doc);
        c = build(cases[i].path, CF_TRUE, &err);
        check(c != NULL, "ordinary read still accepts a literal dotted member");
        if (c != NULL) {
            check(!cf_write(c, "user", &edit, 1, "t", &err) &&
                      err.code == CF_E_CAPABILITY,
                  "unsupported literal dotted member refuses writeback");
            has(err.message, "literal dot", "the refusal names the ambiguity");
            check(!cf_write(c, "user", &edit, 1, "t", NULL),
                  "literal dotted member refuses even without an error buffer");
            check_text(slurp(cases[i].path), cases[i].doc,
                       "writeback does not change the original bytes");
            cf_config_free(c);
        }
        cf_error_clear(&err);
        (void)remove(cases[i].path);
    }
#if CF_WITH_TOML
    {
        static const char path[] = "cf_ov_real_dotted.toml";
        cf_config*        c;

        put(path, "p = 1\nkeep.name = 'one'\n");
        c = build(path, CF_TRUE, &err);
        check(c != NULL && cf_write(c, "user", &edit, 1, "t", &err),
              "a true TOML dotted path can still be saved");
        cf_config_free(c);
        c = reread(path, &err);
        check(c != NULL && cf_get_int(c, "p", 0) == 2 &&
                  strcmp(cf_get_text(c, "keep.name", ""), "one") == 0,
              "the true dotted path survives the writeback");
        cf_config_free(c);
        cf_error_clear(&err);
        (void)remove(path);
    }
#endif
}

static cf_config* build_duplicate_fallback(const char* path, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    (void)cf_builder_int(b, "port", 9000, 1, 65535, 0);
    (void)cf_builder_on_invalid(b, CF_INVALID_FALLBACK);
    (void)cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path);
    (void)cf_builder_writable(b, "user");
    return cf_builder_create(b, err);
}

static void test_writeback_duplicate_fallback(void) {
    static const char path[]   = "cf_ov_duplicates.json";
    static const char before[] = "{\"port\":8087,\"port\":\"bad\",\"name\":\"a\"}";
    cf_error          err      = CF_ERROR_INIT;
    cf_config*        c;
    cf_write_item     edit;

    put(path, before);
    c = build_duplicate_fallback(path, &err);
    check(c != NULL && cf_get_int(c, "port", 0) == 8087,
          "a repeated key can supply the current fallback value");
    if (c != NULL) {
        set_text(&edit, "name", "b");
        check(!cf_write(c, "user", &edit, 1, "t", &err) && err.code == CF_E_CAPABILITY,
              "an unrelated write cannot collapse the previous candidates");
        has(err.message, "repeated key", "the refusal identifies the cause");
        check(!cf_write(c, "user", &edit, 1, "t", NULL),
              "the duplicate is not collapsed without a diagnostic");
        check_text(slurp(path), before, "both candidates stay in the file");
        cf_error_clear(&err);

        set_int(&edit, "port", 9090);
        check(cf_write(c, "user", &edit, 1, "t", &err),
              "explicitly setting the repeated key may replace its candidates");
        cf_config_free(c);
        c = build_duplicate_fallback(path, &err);
        check(c != NULL && cf_get_int(c, "port", 0) == 9090 &&
                  strcmp(cf_get_text(c, "name", ""), "a") == 0,
              "the intentional edit and its unrelated neighbor reload");
        if (c != NULL) {
            put(path, before);
            edit.op = CF_WRITE_DELETE;
            check(cf_write(c, "user", &edit, 1, "t", &err),
                  "explicit deletion may remove all assignments to the key");
            has(slurp(path), "\"name\": \"a\"", "deleting a repeat keeps other keys");
            check(strstr(slurp(path), "\"port\"") == NULL,
                  "there is no assignment to the deleted key");
        }
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}

#if CF_WITH_YAML
static cf_config* build_yaml_split(const char* path, cf_error* err) {
    cf_builder* b = cf_build(NULL);
    cf_def      def;

    cf_def_init(&def, CF_TYPE_TEXT, "tags");
    def.list_mode      = CF_LIST_REPLACE;
    def.list_separator = ',';
    (void)cf_builder_define(b, &def);
    (void)cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path);
    (void)cf_builder_writable(b, "user");
    return cf_builder_create(b, err);
}

static void test_writeback_yaml_split(void) {
    static const char path[] = "cf_ov_split.yaml";
    cf_error          err    = CF_ERROR_INIT;
    cf_config*        c;
    cf_write_item     edit;

    put(path, "p: 1\ntags: first,null,true,42,#hash\n");
    c = build_yaml_split(path, &err);
    check(c != NULL && strcmp(cf_get_text(c, "tags.1", ""), "null") == 0,
          "the split string contains ordinary text");
    if (c != NULL) {
        set_int(&edit, "p", 2);
        check(cf_write(c, "user", &edit, 1, "t", &err),
              "saving an unrelated value preserves the list");
        cf_config_free(c);
        c = build_yaml_split(path, &err);
        check(c != NULL && cf_get_int(c, "p", 0) == 2 &&
                  cf_get_int(c, "tags.count", 0) == 5 &&
                  strcmp(cf_get_text(c, "tags.1", ""), "null") == 0 &&
                  strcmp(cf_get_text(c, "tags.2", ""), "true") == 0 &&
                  strcmp(cf_get_text(c, "tags.3", ""), "42") == 0 &&
                  strcmp(cf_get_text(c, "tags.4", ""), "#hash") == 0,
              "the list reloads with the same text values");
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}
#endif

static void test_writeback_json5_native(void) {
    static const char path[] = "cf_ov_native.json5";
    static const char doc[]  = "{p: 1, up: Infinity, down: -Infinity, "
                               "values: [+Infinity, NaN, -NaN, +NaN, 'NaN'], "
                               "quoted: '+Infinity'}";
    cf_write_item     edit;
    cf_error          err = CF_ERROR_INIT;
    cf_config*        c;

    put(path, doc);
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "the override reader accepts JSON5 nonfinite numbers");
    if (c != NULL) {
        set_int(&edit, "p", 2);
        check(cf_write(c, "user", &edit, 1, "t", &err),
              "an unrelated JSON5 write leaves number types in place");
        has(slurp(path), "\"up\": Infinity", "positive infinity remains numeric");
        has(slurp(path), "\"down\": -Infinity", "negative infinity remains numeric");
        has(slurp(path), "\n    +Infinity,", "explicitly signed infinity survives");
        has(slurp(path), "\n    NaN,", "NaN remains numeric");
        has(slurp(path), "\n    -NaN,", "signed NaN remains numeric");
        has(slurp(path), "\n    +NaN,", "explicitly positive NaN survives");
        has(slurp(path), "\n    \"NaN\"", "a string in the same array remains quoted");
        has(slurp(path), "\"quoted\": \"+Infinity\"", "a string remains quoted");
        cf_config_free(c);
        c = reread(path, &err);
        check(c != NULL && cf_get_int(c, "p", 0) == 2 &&
                  cf_get_int(c, "values.count", 0) == 5,
              "the updated JSON5 document reloads with its array");
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}

#if CF_WITH_TOML
static void test_writeback_toml_native(void) {
    static const char path[]   = "cf_ov_native.toml";
    static const char before[] = "p = 1\n"
                                 "start = 2026-12-20T01:02:03Z\n"
                                 "clock = 01:02:03.50\n"
                                 "speed = inf\n"
                                 "other = -nan\n"
                                 "quoted = \"inf\"\n"
                                 "times = [2026-12-20, +inf, \"inf\"]\n"
                                 "[a]\n[b]\nx = 1\n[a.c]\nx = 2\n";
    static const char empty[]  = "p = 1\n[a]\n[b]\nx = 1\n[a-side]\nx = 2\n";
    cf_error          err      = CF_ERROR_INIT;
    cf_write_item     edit;
    cf_config*        c;

    set_int(&edit, "p", 2);
    put(path, before);
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "TOML with a later child and native tokens reads");
    if (c != NULL) {
        check(cf_write(c, "user", &edit, 1, "t", &err),
              "a table with a later child is not logically empty");
        has(slurp(path), "start = 2026-12-20T01:02:03Z", "date-time remains native");
        has(slurp(path), "clock = 01:02:03.50", "time remains native");
        has(slurp(path), "speed = inf", "positive infinity remains numeric");
        has(slurp(path), "other = -nan", "signed NaN remains numeric");
        has(slurp(path), "quoted = \"inf\"", "a real string stays quoted");
        has(slurp(path), "times = [2026-12-20, +inf, \"inf\"]",
            "native tokens in arrays remain distinct from strings");
        cf_config_free(c);
        c = reread(path, &err);
        check(c != NULL && cf_get_int(c, "p", 0) == 2 &&
                  cf_get_int(c, "a.c.x", 0) == 2 && cf_get_int(c, "b.x", 0) == 1,
              "both the reopened table and its unrelated neighbor reload");
        cf_config_free(c);
    }

    put(path, empty);
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "TOML with a truly empty table still reads");
    if (c != NULL) {
        check(!cf_write(c, "user", &edit, 1, "t", &err) && err.code == CF_E_CAPABILITY,
              "a similar name is not evidence that the empty table has a child");
        check_text(slurp(path), empty, "refusal leaves the empty table in place");
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}
#endif

#if CF_WITH_BSON && CF_WITH_REAL
static void test_writeback_bson_nonfinite(void) {
    static const char path[] = "cf_ov_nonfinite.bson";
    /* {"p": 1, "t": <double>}: 1.5, then infinity. */
    unsigned char doc[] = {23,  0, 0, 0, 0x10, 'p', 0, 1, 0,    0,    0, 0x01,
                           't', 0, 0, 0, 0,    0,   0, 0, 0xf8, 0x3f, 0};
    cf_error      err   = CF_ERROR_INIT;
    cf_write_item edit;
    cf_config*    c;

    set_int(&edit, "p", 2);
    put_bytes(path, doc, sizeof doc);
    c = build(path, CF_TRUE, &err);
    check(c != NULL, err.message);
    if (c != NULL) {
        check(cf_write(c, "user", &edit, 1, "t", &err), "a finite double is kept");
        cf_config_free(c);
        c = reread(path, &err);
        check(c != NULL && cf_get_int(c, "p", 0) == 2 && cf_get_real(c, "t", 0) == 1.5,
              "and the BSON file reads as saved");
        cf_config_free(c);
    }
    doc[20] = 0xf0;
    doc[21] = 0x7f;
    put_bytes(path, doc, sizeof doc);
    c = build(path, CF_TRUE, &err);
    check(c != NULL, err.message);
    if (c != NULL) {
        check(!cf_write(c, "user", &edit, 1, "t", &err), "infinity refuses the save");
        has(err.message, "non-finite BSON number", "by what it is");
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}
#endif

#if CF_WITH_MSGPACK && CF_WITH_REAL
static void test_writeback_msgpack_nonfinite(void) {
    static const char path[] = "cf_ov_nonfinite.msgpack";
    /* {"p": 1, "t": <value>}: float 32 +inf, float 64 -inf, a nan in an array. */
    static const unsigned char pos[]     = {0x82, 0xa1, 'p',  1,    0xa1, 't',
                                            0xca, 0x7f, 0x80, 0x00, 0x00};
    static const unsigned char neg[]     = {0x82, 0xa1, 'p', 1, 0xa1, 't', 0xcb, 0xff,
                                            0xf0, 0,    0,   0, 0,    0,   0};
    static const unsigned char nan_in[]  = {0x82, 0xa1, 'p', 1, 0xa1, 't', 0x91, 0xcb,
                                            0x7f, 0xf8, 0,   0, 0,    0,   0,    1};
    static const unsigned char control[] = {0x83, 0xa1, 'p',  1,   0xa1, 't',
                                            0xa3, 'i',  'n',  'f', 0xa1, 'v',
                                            0xca, 0x3f, 0xc0, 0,   0};
    static const struct {
        const unsigned char* bytes;
        size_t               n;
    } cases[]         = {{pos, sizeof pos}, {neg, sizeof neg}, {nan_in, sizeof nan_in}};
    cf_error      err = CF_ERROR_INIT;
    cf_write_item edit;
    cf_config*    c;
    size_t        i;

    set_int(&edit, "p", 2);
    put_bytes(path, control, sizeof control);
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "MessagePack with literal inf text and a finite number reads");
    if (c != NULL) {
        check(cf_write(c, "user", &edit, 1, "t", &err),
              "literal inf text and finite floats permit a MessagePack save");
        cf_config_free(c);
        c = reread(path, &err);
        check(c != NULL && cf_get_int(c, "p", 0) == 2 &&
                  strcmp(cf_get_text(c, "t", ""), "inf") == 0 &&
                  cf_get_real(c, "v", 0) == 1.5,
              "the MessagePack control reloads both expected types");
        cf_config_free(c);
    }
    cf_error_clear(&err);

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        const char* after;
        put_bytes(path, cases[i].bytes, cases[i].n);
        c = build(path, CF_TRUE, &err);
        check(c != NULL && cf_get_int(c, "p", 0) == 1,
              "MessagePack non-finite floats read");
        if (c != NULL) {
            check(!cf_write(c, "user", &edit, 1, "t", &err) &&
                      err.code == CF_E_CAPABILITY,
                  "saving cannot turn a non-finite MessagePack number into text");
            has(err.message, "non-finite MessagePack number", "the loss is named");
            after = slurp(path);
            check(memcmp(after, cases[i].bytes, cases[i].n) == 0,
                  "refusal preserves the MessagePack bytes");
            cf_config_free(c);
        }
        cf_error_clear(&err);
    }
    (void)remove(path);
}
#endif

#if CF_WITH_CBOR
#if CF_WITH_REAL
static void test_writeback_cbor_nonfinite(void) {
    static const char path[] = "cf_ov_nonfinite.cbor";
    /* {"p": 1, "t": <value>}; use all three float widths. */
    static const unsigned char half[] = {0xa2, 0x61, 'p', 1, 0x61, 't', 0xf9, 0x7c, 0};
    static const unsigned char single[]  = {0xa2, 0x61, 'p',  1, 0x61, 't',
                                            0xfa, 0xff, 0x80, 0, 0};
    static const unsigned char wide[]    = {0xa2, 0x61, 'p', 1, 0x61, 't', 0x81, 0xfb,
                                            0x7f, 0xf8, 0,   0, 0,    0,   0,    1};
    static const unsigned char control[] = {
        0xa3, 0x61, 'p', 1, 0x61, 't', 0x63, 'i', 'n', 'f', 0x61, 'v', 0xf9, 0x3e, 0};
    static const struct {
        const unsigned char* bytes;
        size_t               n;
    } cases[] = {{half, sizeof half}, {single, sizeof single}, {wide, sizeof wide}};
    cf_error      err = CF_ERROR_INIT;
    cf_write_item edit;
    cf_config*    c;
    size_t        i;

    set_int(&edit, "p", 2);
    put_bytes(path, control, sizeof control);
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "CBOR with literal inf text and a finite number reads");
    if (c != NULL) {
        check(cf_write(c, "user", &edit, 1, "t", &err),
              "literal inf text and finite floats permit a save");
        cf_config_free(c);
        c = reread(path, &err);
        check(c != NULL && cf_get_int(c, "p", 0) == 2 &&
                  strcmp(cf_get_text(c, "t", ""), "inf") == 0 &&
                  cf_get_real(c, "v", 0) == 1.5,
              "positive control reloads both expected types");
        cf_config_free(c);
    }
    cf_error_clear(&err);

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        const char* after;
        put_bytes(path, cases[i].bytes, cases[i].n);
        c = build(path, CF_TRUE, &err);
        check(c != NULL && cf_get_int(c, "p", 0) == 1, "CBOR non-finite floats read");
        if (c != NULL) {
            check(!cf_write(c, "user", &edit, 1, "t", &err) &&
                      err.code == CF_E_CAPABILITY,
                  "saving cannot turn a non-finite CBOR number into text");
            has(err.message, "non-finite CBOR number", "the loss is named");
            check(!cf_write(c, "user", &edit, 1, "t", NULL),
                  "refuse a lossy save without diagnostics too");
            after = slurp(path);
            check(memcmp(after, cases[i].bytes, cases[i].n) == 0,
                  "refusal preserves the numeric wire encoding");
            cf_config_free(c);
        }
        cf_error_clear(&err);
    }
    (void)remove(path);
}
#endif

static void test_writeback_cbor_tags(void) {
    static const char path[] = "cf_ov_tags.cbor";
    /* {"p": 1}, with the optional self-described CBOR marker. */
    static const char plain[] = "\xd9\xd9\xf7\xa1\x61p\x01";
    /* {"p": 1, "t": <tag>}; include a tag inside an array. */
    static const char date[]  = "\xa2\x61p\x01\x61t\xc0\x74"
                                "2026-12-20T08:00:00Z";
    static const char epoch[] = "\xa2\x61p\x01\x61t\x81\xc1\x18\x7b";
    static const char uri[]   = "\xa2\x61p\x01\x61t\xd8\x20\x69"
                                "https://x";
    static const struct {
        const char* bytes;
        size_t      n;
    } fixtures[] = {
        {date, sizeof date - 1}, {epoch, sizeof epoch - 1}, {uri, sizeof uri - 1}};
    cf_error      err = CF_ERROR_INIT;
    cf_write_item edit;
    cf_config*    c;
    size_t        i;

    set_int(&edit, "p", 2);
    put_bytes(path, plain, sizeof plain - 1);
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "self-described untagged CBOR opens for writing");
    if (c != NULL) {
        check(cf_write(c, "user", &edit, 1, "t", &err),
              "the self-described marker does not stop a write");
        cf_config_free(c);
        c = reread(path, &err);
        check(c != NULL && cf_get_int(c, "p", 0) == 2,
              "untagged CBOR still saves its new value");
        cf_config_free(c);
    }
    cf_error_clear(&err);

    for (i = 0; i < sizeof fixtures / sizeof fixtures[0]; ++i) {
        put_bytes(path, fixtures[i].bytes, fixtures[i].n);
        c = build(path, CF_TRUE, &err);
        check(c != NULL && cf_get_int(c, "p", 0) == 1, "CBOR semantic tags still read");
        if (c != NULL) {
            check(!cf_write(c, "user", &edit, 1, "t", &err) &&
                      err.code == CF_E_CAPABILITY,
                  "saving cannot silently strip a CBOR tag");
            has(err.message, "cannot write back CBOR semantic tag",
                "the refusal identifies the unsupported tag");
            check_text(slurp(path), fixtures[i].bytes, "tagged CBOR file is unchanged");
            check(!cf_write(c, "user", &edit, 1, "t", NULL),
                  "write is also refused without a diagnostic");
            check_text(slurp(path), fixtures[i].bytes,
                       "tagged CBOR file is still unchanged");
            cf_config_free(c);
        }
        cf_error_clear(&err);
    }
    (void)remove(path);
}
#endif

#if CF_WITH_MSGPACK || CF_WITH_BSON
/* {"p": 1, "t": <a date>}: read as its text, and not saved over by one (D-326). */
static void test_writeback_dates(void) {
    static const char pack[] = "\x82\xa1p\x01\xa1t\xd6\xff\x6b\x30\xbc\x3e";
    static const char bson[] = "\x17\0\0\0\x10p\0\1\0\0\0\x09t\0\0\0\0\0\0\0\0\0";
    static const struct {
        const char* path;
        const char* bytes;
        size_t      n;
        const char* date;
    } files[] = {{"cf_ov_date.msgpack", pack, sizeof pack - 1u, "2026-12-27T07:20:30Z"},
                 {"cf_ov_date.bson", bson, sizeof bson, "1970-01-01T00:00:00Z"}};
    cf_error      err = CF_ERROR_INIT;
    cf_write_item edit;
    cf_config*    c;
    size_t        i;

    set_int(&edit, "p", 2);
    for (i = 0; i < sizeof files / sizeof files[0]; ++i) {
        if (cf_codec_by_path(files[i].path) == NULL) {
            continue;
        }
        put_bytes(files[i].path, files[i].bytes, files[i].n);
        c = build(files[i].path, CF_TRUE, &err);
        check(c != NULL && cf_get_int(c, "p", 0) == 1, err.message);
        if (c != NULL) {
            check_text(cf_get_text(c, "t", ""), files[i].date, "the date is its text");
            check(!cf_write(c, "user", &edit, 1, "t", &err) &&
                      err.code == CF_E_CAPABILITY,
                  "a save does not turn a date into a string");
            has(err.message, "cannot write back a", "and says so");
            check(memcmp(slurp(files[i].path), files[i].bytes, files[i].n) == 0,
                  "the file is as it was");
            cf_config_free(c);
        }
        cf_error_clear(&err);
        (void)remove(files[i].path);
    }
}
#endif

static void test_override_encoding(void) {
    static const char          path[]  = "cf_ov_encoding.json";
    static const char          doc[]   = "{\"server\":{\"port\":9876}}\n";
    static const unsigned char utf32[] = {0x00, 0x00, 0xFE, 0xFF,
                                          0x00, 0x00, 0x00, 0x7B};
    unsigned char              utf16[2 + 2 * (sizeof doc - 1)];
    cf_error                   err = CF_ERROR_INIT;
    cf_write_item              edit;
    cf_config*                 c;
    size_t                     i;
    size_t                     order;

    for (order = 0; order < 2; ++order) {
        utf16[order]      = 0xFF;
        utf16[1u - order] = 0xFE;
        for (i = 0; i + 1 < sizeof doc; ++i) {
            utf16[2 + 2 * i + order]        = (unsigned char)doc[i];
            utf16[2 + 2 * i + (1u - order)] = 0;
        }
        put_bytes(path, utf16, sizeof utf16);
        c = reread(path, &err);
        check(c != NULL && cf_get_int(c, "server.port", 0) == 9876,
              "ordinary files accept BOM-detected UTF-16 in either byte order");
        cf_config_free(c);
        c = build(path, CF_TRUE, &err);
        check(c == NULL, "writable overrides reject BOM-detected UTF-16 at load");
        has(err.message, "requires UTF-8", "encoding error says what to convert to");
        cf_config_free(c);
        cf_error_clear(&err);
    }
    put_bytes(path, utf32, sizeof utf32);
    c = build(path, CF_TRUE, &err);
    check(c == NULL, "UTF-32 is rejected before a text override may be written");
    has(err.message, "requires UTF-8", "UTF-32 names the same encoding requirement");
    cf_config_free(c);
    cf_error_clear(&err);

    put(path, doc);
    c = build(path, CF_TRUE, &err);
    check(c != NULL, "UTF-8 override opens for writing");
    if (c != NULL) {
        put_bytes(path, utf16, sizeof utf16);
        set_int(&edit, "server.port", 9999);
        check(!cf_write(c, "user", &edit, 1, "t", &err) && err.code == CF_E_CAPABILITY,
              "BOM appearing after load is also refused before rewriting");
        has(err.message, "requires UTF-8", "rewrite reports the same requirement");
        check(memcmp(slurp(path), utf16, sizeof utf16) == 0,
              "rewrite refusal preserves the raw file");
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}

static void test_empty_tables(void) {
    static const char        path[] = "cf_ov_empty_tables.json";
    static const char* const docs[] = {"{\"server\":{\"port\":9000},\"metadata\":{}}\n",
                                       "{\"server\":{\"port\":9000},\"rows\":[{}]}\n"};
    cf_error                 err    = CF_ERROR_INIT;
    cf_write_item            edit;
    size_t                   i;

    set_int(&edit, "server.port", 9001);
    for (i = 0; i < sizeof docs / sizeof docs[0]; ++i) {
        cf_config* c;
        put(path, docs[i]);
        c = build(path, CF_TRUE, &err);
        check(c != NULL, "reading a document with empty tables still works");
        if (c != NULL) {
            check(!cf_write(c, "user", &edit, 1, "t", &err) &&
                      err.code == CF_E_CAPABILITY,
                  "writing would lose an empty table");
            check(!cf_write(c, "user", &edit, 1, "t", NULL),
                  "a refusal still holds without diagnostics");
            check_text(slurp(path), docs[i], "the refused write keeps the whole file");
            cf_config_free(c);
        }
    }
    put(path, "{\"rows\":[]}\n");
    {
        cf_config* c = build(path, CF_TRUE, &err);
        check(c != NULL && cf_write(c, "user", &edit, 1, "t", &err),
              "an empty array is representable and can be saved");
        check(strstr(slurp(path), "[]") != NULL, "the empty array stays an array");
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}

#if !CF_FIXED_LIMITS
static cf_config* build_sized(const char* path, cf_sizing mode, size_t cap,
                              cf_error* err) {
    cf_sizing_options options;
    cf_builder*       b = cf_build(NULL);

    cf_sizing_options_init(&options);
    options.mode = mode;
    options.cap  = cap;
    check(cf_builder_sizing(b, &options), "the builder accepts the sizing mode");
    (void)cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    (void)cf_builder_text(b, "log.level", "info", 0);
    (void)cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path);
    (void)cf_builder_writable(b, "user");
    return cf_builder_create(b, err);
}

#if CF_WITH_INI
static cf_config* build_tiny_ini(const char* path, cf_error* err) {
    cf_builder*       b = cf_build(NULL);
    cf_sizing_options o;

    cf_sizing_options_init(&o);
    o.mode = CF_SIZING_SEMI;
    o.cap  = 3;
    check(cf_builder_sizing(b, &o), "set a three-byte text cap");
    check(cf_builder_int(b, "p", 80, 1, 65535, 0), "define a short key");
    check(cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path),
          "add the INI overrides source");
    check(cf_builder_writable(b, "user"), "grant writing");
    return cf_builder_create(b, err);
}

static void test_writeback_encoded_cap(void) {
    static const char path[]   = "cf_ov_wire_cap.ini";
    static const char before[] = "p=80\n";
    cf_error          err      = CF_ERROR_INIT;
    cf_write_item     edit;
    cf_config*        c;

    put(path, before);
    c = build_tiny_ini(path, &err);
    check(c != NULL, "build with a short encoded integer");
    if (c != NULL) {
        set_int(&edit, "p", 1234);
        check(!cf_write(c, "user", &edit, 1, "t", &err),
              "a typed value too long on the wire cannot be saved");
        has(err.message, "sizing cap", "the reader's sizing error is returned");
        check(!cf_write(c, "user", &edit, 1, "t", NULL),
              "the same write fails without diagnostics");
        check_text(slurp(path), before, "no write replaces the original");
        set_int(&edit, "p", 123);
        check(cf_write(c, "user", &edit, 1, "t", &err), "save at the exact wire cap");
        cf_config_free(c);
        c = build_tiny_ini(path, &err);
        check(c != NULL && cf_get_int(c, "p", 0) == 123,
              "the at-limit integer reloads");
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}
#endif

static void test_write_sizing(void) {
    static const char path[]   = "cf_ov_sizing.json";
    static const char before[] = "{\"log\":{\"level\":\"info\"}}\n";
    cf_error          err      = CF_ERROR_INIT;
    cf_write_item     edit;
    cf_config*        c;
    char              value[514];
    char              key[CF_KEY_MAX + 16u];
    char              doc[sizeof key + 64u];

    memset(value, 'a', sizeof value - 1);
    value[sizeof value - 1] = '\0';
    put(path, before);
    c = build_sized(path, CF_SIZING_SEMI, 512u, &err);
    check(c != NULL, "open the file with a text cap");
    if (c != NULL) {
        set_text(&edit, "log.level", value);
        check(!cf_write(c, "user", &edit, 1, "t", &err) && err.code == CF_E_VALIDATE,
              "a value over the cap cannot be saved");
        check_text(slurp(path), before, "an over-cap write preserves the file");
        value[512] = '\0';
        set_text(&edit, "log.level", value);
        check(cf_write(c, "user", &edit, 1, "t", &err), "the exact cap can be saved");
        cf_config_free(c);
        c = build_sized(path, CF_SIZING_SEMI, 512u, &err);
        check(c != NULL && strcmp(cf_get_text(c, "log.level", ""), value) == 0,
              "the exact cap reloads with the same policy");
        cf_config_free(c);
    }

    memset(key, 'b', sizeof key - 1);
    key[sizeof key - 1] = '\0';
    (void)cf_fmt(doc, sizeof doc, "{\"%s\":\"kept\"}\n", key);
    put(path, doc);
    c = build_sized(path, CF_SIZING_DYNAMIC, 0, &err);
    check(c != NULL, "dynamic read accepts the long key");
    if (c != NULL) {
        cf_config* derived = cf_derive(c, "same", NULL, 0, &err);
        cf_config_free(c);
        check(derived != NULL, "derived config inherits dynamic sizing");
        set_int(&edit, "server.port", 9100);
        check(derived != NULL && cf_write(derived, "user", &edit, 1, "t", &err),
              "a short edit beside a long key works from the derived config");
        cf_config_free(derived);
        c = build_sized(path, CF_SIZING_DYNAMIC, 0, &err);
        check(c != NULL && cf_get_int(c, "server.port", 0) == 9100,
              "the saved edit reloads");
        check(strstr(slurp(path), key) != NULL && strstr(slurp(path), "kept") != NULL,
              "the unrelated long key survives");
        cf_config_free(c);
    }
    cf_error_clear(&err);
    (void)remove(path);
}
#endif

static void test_derived_list(void) {
#if CF_WITH_INI
    static const char path[] = "cf_ov_ports.ini";
    cf_error          err    = CF_ERROR_INIT;
    cf_def            def;
    cf_builder*       b = cf_build(NULL);
    cf_config*        c;
    cf_config*        derived;
    cf_config*        again;
    cf_write_item     one;

    put(path, "ports = 80,443\n");
    cf_def_init(&def, CF_TYPE_INT, "ports");
    def.list_mode      = CF_LIST_REPLACE;
    def.list_separator = ',';
    check(cf_builder_define(b, &def), "define the INI list");
    check(cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path), "use INI list");
    check(cf_builder_writable(b, "user"), "grant writing the INI list");
    c = cf_builder_create(b, &err);
    check(c != NULL, "build original INI list");
    if (c != NULL) {
        derived = cf_derive(c, "next", NULL, 0, &err);
        cf_config_free(c);
        check(derived != NULL, "derive the INI source");
        if (derived != NULL) {
            again = cf_derive(derived, "next-again", NULL, 0, &err);
            cf_config_free(derived);
            check(again != NULL, "derive from the stand-in");
            if (again != NULL) {
                set_int(&one, "ports.0", 8080);
                check(cf_write(again, "user", &one, 1, "t", &err),
                      "write the list after freeing both source configurations");
                has(slurp(path), "8080", "updated list item survives");
                has(slurp(path), "443", "unchanged list item survives");
                cf_config_free(again);
            }
        }
    }
    cf_error_clear(&err);
    (void)remove(path);
#endif
}

/* (n): a reference the file holds is written back as a reference, and a
   "${" in a value the program writes reads back as the text it is. */
static void test_references(void) {
    static const char path[] = "cf_ov.json";
    cf_error          err    = CF_ERROR_INIT;
    cf_write_item     items[2];
    cf_config*        c;

    put(path, "{\"other\": {\"key\": \"${log.level}\"}}\n");
    c = build(path, CF_TRUE, &err);
    if (c == NULL) {
        check(0, "(n) the overrides source");
        return;
    }
    set_int(&items[0], "server.port", 9700);
    set_text(&items[1], "log.level", "${not.a.reference}");
    check(cf_write(c, "user", items, 2, "t", &err), "(n) written");
    cf_config_free(c);
    has(slurp(path), "\"${log.level}\"", "(n) the file's reference is kept");
    c = reread(path, &err);
    check(c != NULL, "(n) read back");
    if (c != NULL) {
        check_text(cf_get_text(c, "log.level", ""), "${not.a.reference}",
                   "(n) the program's text is text");
        check_text(cf_get_text(c, "other.key", ""), "${not.a.reference}",
                   "(n) and the reference resolves to it");
        cf_config_free(c);
    }
    (void)remove(path);
}

/* (l), (m): another writer between the read and the replace. */
static int g_between = 0;

static void rewrite_once(void* user) {
    (void)user;
    if (g_between++ == 0) {
        put("cf_ov.json", "{\"other\": {\"key\": \"theirs\"}}\n");
    }
}

static void rewrite_always(void* user) {
    char text[64];

    (void)user;
    ++g_between;
    cf_fmt(text, sizeof text, "{\"other\": {\"key\": \"v%d\"}}\n", g_between);
    put("cf_ov.json", text);
}

static void test_another_writer(void) {
    static const char path[] = "cf_ov.json";
    cf_error          err    = CF_ERROR_INIT;
    cf_write_item     one;
    cf_source         src;
    const cf_source*  s     = &src;
    void*             state = malloc(cf_source_file_state_size());

    (void)remove(path);
    /* The source as the builder makes it, without a configuration: the
       hook is the internal call's, which cf_write does not take. */
    check(state != NULL &&
              cf_source_file(&src, "user", CF_RANK_USER_FILE, path, NULL, CF_OPTIONAL,
                             state, cf_source_file_state_size()) &&
              cf_source_file_overrides(&src),
          "an overrides source of the test's own");
    if (state == NULL) {
        return;
    }
    set_int(&one, "server.port", 9600);
    g_between = 0;
    check(cfi_overrides_write(s, NULL, &one, 1, "t", rewrite_once, NULL, &err),
          "(l) a change between the read and the replace is applied again");
    check(g_between == 2, "(l) a second attempt");
    {
        cf_config* r = reread(path, &err);
        check(r != NULL && cf_get_int(r, "server.port", 0) == 9600 &&
                  strcmp(cf_get_text(r, "other.key", ""), "theirs") == 0,
              "(l) both keys survive");
        cf_config_free(r);
    }

    g_between = 0;
    check(!cfi_overrides_write(s, NULL, &one, 1, "t", rewrite_always, NULL, &err),
          "(m) a file that changes every time is refused");
    check(err.code == CF_E_BUSY, "(m) CF_E_BUSY");
    has(err.message, "changed while it was written; try again", "(m) the words");
    check(g_between == 3, "(m) three attempts");
    has(slurp(path), "v3", "(m) the file holds the last rewrite");
    cfi_file_write_how(s)->attempts = 2;
    g_between                       = 0;
    check(!cfi_overrides_write(s, NULL, &one, 1, "t", rewrite_always, NULL, &err) &&
              err.code == CF_E_BUSY && g_between == 2,
          "(m) as many attempts as the source was given");
    free(state);
    (void)remove(path);
}

#endif /* CF_WITH_WRITEBACK && CF_WITH_JSON */

#if CF_WITH_WRITEBACK && CF_WITH_JSON && CF_WITH_TOML && CF_WITH_REAL
/* A document the options let in is one a write reads too, and what the write
   does not name stays its literal. */
static void test_number_policy(void) {
    static const char path[] = "cf_ov_numbers.toml";
    cf_number_options o;
    cf_error          err = CF_ERROR_INIT;
    cf_builder*       b   = cf_build(NULL);
    cf_config*        c;
    cf_write_item     one;

    put(path, "a = 123456789012345678901234567890\nb = 1\n");
    cf_number_options_init(&o);
    o.overflow = CF_OVERFLOW_TEXT;
    (void)cf_builder_numbers(b, &o);
    (void)cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path);
    (void)cf_builder_writable(b, "user");
    c = cf_builder_create(b, &err);
    check(c != NULL, "numbers: the file is read");
    set_int(&one, "b", 2);
    check(c != NULL && cf_write(c, "user", &one, 1, "t", &err), "numbers: and written");
    check_text(slurp(path), "a = 123456789012345678901234567890\nb = 2\n",
               "numbers: the long one as it was");
    cf_config_free(c);
    cf_error_clear(&err);
    (void)remove(path);
}
#endif

#if CF_WITH_WRITEBACK && CF_WITH_JSON && CF_PLATFORM_POSIX && !defined(__wasi__)
static int mode_of(const char* path) {
    struct stat st;

    return (stat(path, &st) == 0) ? (int)(st.st_mode & 0777) : -1;
}

/* The mode of the overrides file after `key` is written to it. */
static int mode_after(const char* path, const char* key) {
    cf_builder*   b   = cf_build(NULL);
    cf_error      err = CF_ERROR_INIT;
    cf_config*    c;
    cf_write_item one;

    (void)cf_builder_text(b, "log.level", "info", 0);
    (void)cf_builder_text(b, "db.password", "", CF_SENSITIVE);
    (void)cf_builder_overrides(b, "user", CF_RANK_USER_FILE, path);
    (void)cf_builder_writable(b, "user");
    c = cf_builder_create(b, &err);
    set_text(&one, key, "x");
    check(c != NULL && cf_write(c, "user", &one, 1, "t", &err), "a write");
    cf_config_free(c);
    return mode_of(path);
}

/* F-9: a file made to hold a secret is its owner's alone, one that is there
   keeps the mode it has. */
static void test_new_secret_mode(void) {
    static const char path[] = "cf_ov_mode.json";
    const mode_t      old    = umask(022);

    (void)remove(path);
    check(mode_after(path, "log.level") == 0644, "no secret: the umask's mode");
    check(mode_after(path, "db.password") == 0644, "a file that is there keeps it");
    (void)remove(path);
    check(mode_after(path, "db.password") == 0600, "a secret: the owner's alone");
    check(mode_after(path, "log.level") == 0600, "and that stays, too");
    check(chmod(path, 0640) == 0 && mode_after(path, "db.password") == 0640,
          "as does a mode the operator gave");
    (void)remove(path);
    umask(0);
    check(mode_after(path, "db.password") == 0600, "whatever the umask");
    (void)remove(path);
    umask(0700);
    check(mode_after(path, "db.password") == 0600,
          "one that takes the owner's bits too");
    umask(old);
    (void)remove(path);
}
#endif

int main(void) {
#if CF_WITH_WRITEBACK && CF_WITH_JSON
    if (cf_platform_write_steps() == 0u) {
        const char*     path     = "cf_ov_no_writer.json";
        const char*     original = "{\"server\":{\"port\":8081}}";
        static cf_error err      = CF_ERROR_INIT;
        cf_config*      c;
        cf_write_item   item;

        (void)remove(path);
        put(path, original);
        c = build(path, CF_TRUE, &err);
        check(c != NULL && cf_get_int(c, "server.port", 0) == 8081,
              "no writer: existing overrides still load");
        set_int(&item, "server.port", 8082);
        check(c != NULL && !cf_write(c, "user", &item, 1, "t", &err) &&
                  err.code == CF_E_CAPABILITY,
              "no writer: a granted write is refused");
        check(strcmp(slurp(path), original) == 0, "no writer: original bytes remain");
        cf_config_free(c);
        (void)remove(path);
        return cf_test_done();
    }
    test_create_keep_delete();
#if CF_PLATFORM_POSIX && !defined(__wasi__)
    test_new_secret_mode();
#endif
    test_refusals();
    test_derived();
    test_formats();
    test_not_writable();
    test_emit_refused();
    test_empty_without_diagnostics();
    test_write_order();
    test_bulk_delete();
    test_array_write_contract();
    test_writeback_types_and_shapes();
#if CF_WITH_INI
    test_writeback_ini_units();
#endif
#if CF_WITH_YAML
    test_writeback_yaml_plain();
    test_writeback_yaml_units();
    test_writeback_yaml_plain_refusal();
#endif
    test_writeback_dotted_member_refusal();
    test_writeback_json5_native();
    test_writeback_duplicate_fallback();
#if CF_WITH_YAML
    test_writeback_yaml_split();
#endif
    test_override_encoding();
#if CF_WITH_CBOR
    test_writeback_cbor_tags();
#if CF_WITH_REAL
    test_writeback_cbor_nonfinite();
#endif
#endif
#if CF_WITH_MSGPACK || CF_WITH_BSON
    test_writeback_dates();
#endif
#if CF_WITH_MSGPACK && CF_WITH_REAL
    test_writeback_msgpack_nonfinite();
#endif
#if CF_WITH_BSON && CF_WITH_REAL
    test_writeback_bson_nonfinite();
#endif
    test_empty_tables();
#if CF_WITH_TOML
    test_writeback_toml_native();
#if CF_WITH_REAL
    test_number_policy();
#endif
#endif
#if !CF_FIXED_LIMITS
    test_write_sizing();
#if CF_WITH_INI
    test_writeback_encoded_cap();
#endif
#endif
    test_derived_list();
    test_references();
    test_another_writer();
#elif !CF_WITH_WRITEBACK
    {
        /* Without a writer, an overrides file is refused, and says why. */
        cf_error    err = CF_ERROR_INIT;
        cf_builder* b   = cf_build(NULL);
        cf_config*  c;

        (void)cf_builder_overrides(b, "user", CF_RANK_USER_FILE, "cf_ov.json");
        c = cf_builder_create(b, &err);
        check(c == NULL && err.code == CF_E_CAPABILITY,
              "without writeback an overrides file is refused");
#if CF_WITH_EMIT
        has(err.message, "CF_WITH_WRITEBACK", "and names the option");
#else
        has(err.message, "CF_WITH_EMIT", "and names the option");
#endif
        cf_config_free(c);
    }
#if CF_WITH_EMIT && CF_WITH_JSON
    {
        cf_error    err = CF_ERROR_INIT;
        cf_builder* b   = cf_build(NULL);
        cf_config*  c;
        char        buf[128];

        (void)cf_builder_int(b, "value", 42, 0, 99, 0);
        c = cf_builder_create(b, &err);
        check(c != NULL, "a build without writeback still creates snapshots");
        check(cf_emit(c, "json", CF_EMIT_ALL, 0, buf, sizeof buf, &err) != 0,
              "a build without writeback still exports snapshots");
        has(buf, "42", "the snapshot export contains the value");
        cf_config_free(c);
    }
#endif
#else
    printf("test_overrides: needs CF_WITH_JSON; skipped\n");
#endif
    return cf_test_done();
}
