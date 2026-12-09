/*
 * migration.c - renaming a key without breaking anybody's file.
 *
 * Version 1 of a program read db.host. Version 2 calls it
 * database.host, because there is now database.port and database.name
 * beside it. Every file written for version 1 still says db.host, on
 * machines nobody will log in to this month.
 *
 * The old key stays in the contract, CF_DEPRECATED, with replaced_by
 * naming the new one. A value written under the old name then
 * configures the new key - below the new spelling in the same file, and
 * by ordinary precedence across sources - and explain() says where it
 * was written and under which name, which is the line a person needs
 * to update the file. Doctor's CFD009 names the same place in CI.
 * A key can also change its unit: the old key's definition carries a
 * function, and explain() says the value was converted.
 *
 *     ./migration
 *
 * The suite checks its output.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#define FILE_NAME "app.ini"

/* Version 1 counted seconds; the key now counts milliseconds. */
static cf_bool seconds_to_ms(const cf_value* in, cf_value* out, void* user, char* why,
                             size_t cap) {
    (void)user;
    (void)why;
    (void)cap;
    cf_value_int(out, in->u.i * 1000);
    return CF_TRUE;
}

/* This example accepts a host name and port, not an IPv6 literal. */
static const char* address_colon(const cf_value* in, char* why, size_t cap) {
    const char* colon = (const char*)memchr(in->u.t.p, ':', in->u.t.n);
    if (colon == NULL || colon == in->u.t.p) {
        (void)cf_fmt(why, cap, "expected a nonempty host and a colon");
        return NULL;
    }
    return colon;
}

static cf_bool address_host(const cf_value* in, cf_value* out, void* user, char* why,
                            size_t cap) {
    const char* colon = address_colon(in, why, cap);
    (void)user;
    if (colon == NULL) {
        return CF_FALSE;
    }
    cf_value_text(out, in->u.t.p, (size_t)(colon - in->u.t.p));
    return CF_TRUE;
}

static cf_bool address_port(const cf_value* in, cf_value* out, void* user, char* why,
                            size_t cap) {
    const char* colon = address_colon(in, why, cap);
    (void)user;
    if (colon == NULL) {
        return CF_FALSE;
    }
    if (!cf_value_from_text(CF_TYPE_INT, colon + 1,
                            in->u.t.n - (size_t)(colon + 1 - in->u.t.p), out)) {
        (void)cf_fmt(why, cap, "the port must be an integer");
        return CF_FALSE;
    }
    return CF_TRUE;
}

static cf_config* load(cf_error* err) {
    cf_builder* b = cf_build(NULL);
    cf_def      old, split;

    cf_builder_file(b, "app.ini", CF_RANK_USER_FILE, FILE_NAME, NULL, 0);
    cf_def_init(&old, CF_TYPE_TEXT, "address");
    old.flags = CF_DEPRECATED;
    cf_builder_define(b, &old);

    cf_def_init(&split, CF_TYPE_TEXT, "database.host");
    split.has_default = CF_TRUE;
    cf_value_text(&split.default_value, "localhost", sizeof "localhost" - 1);
    split.migrate_from_key = "address";
    split.migrate_from     = address_host;
    cf_builder_define(b, &split);

    cf_def_init(&split, CF_TYPE_INT, "database.port");
    split.has_default = CF_TRUE;
    cf_value_int(&split.default_value, 5432);
    split.has_range        = CF_TRUE;
    split.imin             = 1;
    split.imax             = 65535;
    split.migrate_from_key = "address";
    split.migrate_from     = address_port;
    cf_builder_define(b, &split);
    cf_def_init(&old, CF_TYPE_TEXT, "db.host");
    old.flags       = CF_DEPRECATED;
    old.replaced_by = "database.host";
    cf_builder_define(b, &old);
    cf_builder_int(b, "database.timeout_ms", 5000, 1, 3600000, 0);
    cf_def_init(&old, CF_TYPE_INT, "database.timeout_s");
    old.flags       = CF_DEPRECATED;
    old.replaced_by = "database.timeout_ms";
    old.migrate     = seconds_to_ms;
    cf_builder_define(b, &old);
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    return cf_builder_create(b, err);
}

static void run(const char* title, const char* text) {
    static char why[2048];
    cf_error    err = CF_ERROR_INIT;
    cf_config*  cfg;
    FILE*       f = fopen(FILE_NAME, "wb");

    if (f != NULL) {
        fputs(text, f);
        fclose(f);
    }
    cfg = load(&err);
    printf("%s\n", title);
    if (cfg == NULL) {
        printf("  refused: %s\n\n", err.message);
        return;
    }
    printf("  connecting to %s:%d\n", cf_get_text(cfg, "database.host", "?"),
           (int)cf_get_int(cfg, "database.port", 0));
    cf_explain(cfg, "database.host", why, sizeof why);
    fputs(why, stdout);
    fputs("\n", stdout);
    if (cf_get_text(cfg, "address", NULL) != NULL) {
        cf_explain(cfg, "database.port", why, sizeof why);
        fputs(why, stdout);
        fputs("\n", stdout);
        printf("  old address still reads %s\n", cf_get_text(cfg, "address", "?"));
    }
    printf("  timeout of %d ms\n", (int)cf_get_int(cfg, "database.timeout_ms", 0));
    cf_explain(cfg, "database.timeout_ms", why, sizeof why);
    fputs(why, stdout);
    fputs("\n", stdout);
    cf_config_free(cfg);
}

int main(void) {
    run("1. a file written for version 1", "[db]\nhost = db1.internal\n");
    run("2. a file half updated: the new spelling wins",
        "[database]\nhost = db2.internal\n[db]\nhost = db1.internal\n");
    run("3. a value in the old unit", "[database]\ntimeout_s = 30\n");
    run("4. one old address becomes two settings", "address = db3.internal:6432\n");
    remove(FILE_NAME);
    return 0;
}
