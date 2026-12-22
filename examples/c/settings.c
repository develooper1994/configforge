/*
 * settings.c - the whole lifecycle of a setting.
 *
 * The first example shows reading a configuration and asking why a
 * value is what it is. This one shows what happens next, which is most
 * of what a program with a settings screen actually does:
 *
 *     ./settings                       read, and print
 *     ./settings --explain server.port why is it that
 *     ./settings --set server.port 9000  change it and save
 *     ./settings --watch               notice the file changing
 *
 * Every line of its output is checked by the test suite, so nothing
 * here can drift away from what the library does.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#define SETTINGS_FILE "settings.json"

/* One recipe, called twice: once at startup and again after a reload.
   A reload is a rebuild, so the recipe has to be a function rather than
   a sequence of statements in main - which is the shape any program
   that reloads ends up with anyway. */
static cf_config* load(int argc, char** argv, cf_error* err) {
    cf_builder* b = cf_build(NULL);

    cf_builder_cli(b, "cli", CF_RANK_CLI, argc, argv);
    cf_builder_env(b, "env", CF_RANK_ENV, "SETTINGS_", cf_environ());
#if CF_WITH_WRITEBACK
    /* The file the library keeps the user's settings in (D-128): read
       like any file, and written back whole by cf_write once the program
       grants it. A program that keeps what its user changed has no file
       until the first write, so a missing one is not an error; it still
       shows up in explain() as a source that supplied nothing, rather
       than as silence. */
    cf_builder_overrides(b, "settings", CF_RANK_USER_FILE, SETTINGS_FILE);
    cf_builder_writable(b, "settings");
#else
    cf_builder_file(b, "settings", CF_RANK_USER_FILE, SETTINGS_FILE, NULL, CF_OPTIONAL);
#endif

    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_text(b, "server.host", "0.0.0.0", 0);
    cf_builder_text(b, "log.level", "info", 0);
    cf_builder_bool(b, "tls.enabled", CF_FALSE, 0);

    /* Commands, not settings. Saving a file that recorded --explain
       would make every later run explain something nobody asked about,
       which is what CF_TRANSIENT is for. */
    cf_builder_text(b, "explain", NULL, CF_TRANSIENT);
    cf_builder_text(b, "set", NULL, CF_TRANSIENT);
    cf_builder_bool(b, "watch", CF_FALSE, CF_TRANSIENT);
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);

    return cf_builder_create(b, err);
}

static void print(const cf_config* cfg) {
    printf("%s:%d  log=%s tls=%s\n", cf_get_text(cfg, "server.host", ""),
           (int)cf_get_int(cfg, "server.port", 0), cf_get_text(cfg, "log.level", ""),
           cf_get_bool(cfg, "tls.enabled", CF_FALSE) ? "on" : "off");
}

int main(int argc, char** argv) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* cfg = load(argc, argv, &err);

    if (cfg == NULL) {
        fprintf(stderr, "settings: %s\n", err.message);
        if (err.source[0] != '\0') {
            fprintf(stderr, "  set at: %s\n", err.source);
        }
        return 1;
    }

    if (cf_has(cfg, "explain")) {
        static char buf[4096];
        cf_explain(cfg, cf_get_text(cfg, "explain", ""), buf, sizeof buf);
        fputs(buf, stdout);
        cf_config_free(cfg);
        return 0;
    }

    /* Changing a setting is a write to the settings file: the library
       checks the value against the contract, reads the file again,
       applies the change and writes the whole file back, or nothing. The
       text after '=' is read as the type the contract gives the key
       (cf_value_from_text), because a JSON file keeps types: a text
       "9000" where the contract says integer would be refused. Text that
       is not of that type goes as text, and the contract refuses it. */
    if (cf_has(cfg, "set")) {
#if CF_WITH_WRITEBACK
        cf_write_item change;
        const char*   spec = cf_get_text(cfg, "set", "");
        const char*   eq   = strchr(spec, '=');

        if (eq == NULL) {
            fprintf(stderr, "settings: --set wants key=value\n");
            cf_config_free(cfg);
            return 1;
        }
        {
            static char key[CF_KEY_MAX];
            size_t      n = (size_t)(eq - spec);
            if (n + 1 > sizeof key) {
                fprintf(stderr, "settings: that key is too long\n");
                cf_config_free(cfg);
                return 1;
            }
            memcpy(key, spec, n);
            key[n]     = '\0';
            change.key = key;
            change.op  = CF_WRITE_SET;
            if (!cf_value_from_text(cf_type_of(cfg, key), eq + 1, strlen(eq + 1),
                                    &change.value)) {
                cf_value_text(&change.value, eq + 1, strlen(eq + 1));
            }
        }

        if (!cf_write(cfg, "settings", &change, 1, "settings --set", &err)) {
            /* The contract is asked first, so a value it would refuse is
               refused here, before anything is written. */
            fprintf(stderr, "settings: %s\n", err.message);
            cf_config_free(cfg);
            return 1;
        }
        cf_config_free(cfg);
        printf("saved %s\n", SETTINGS_FILE);
        cfg = load(argc, argv, &err);
        if (cfg == NULL) {
            fprintf(stderr, "settings: %s\n", err.message);
            return 1;
        }
        print(cfg);
        cf_config_free(cfg);
        return 0;
#else
#if CF_WITH_EMIT
        fprintf(stderr, "settings: --set requires CF_WITH_WRITEBACK\n");
#else
        fprintf(stderr, "settings: --set requires CF_WITH_EMIT\n");
#endif
        cf_config_free(cfg);
        return 1;
#endif
    }

    if (cf_get_bool(cfg, "watch", CF_FALSE)) {
        size_t i;

        printf("watching %u file(s)\n", (unsigned)cf_watch_count(cfg));
        for (i = 0; i < cf_watch_count(cfg); ++i) {
            printf("  %s\n", cf_watch_path(cfg, i));
        }
        printf("changed: %s\n", cf_changed(cfg) ? "yes" : "no");

        /* Standing in for somebody editing the file while this program
           runs. A one-shot process can never observe a change on its
           own - it stamps the file as it builds - so the whole point of
           watching only appears inside a process that outlives an edit,
           and that is what this imitates. */
        {
            FILE* f = fopen(SETTINGS_FILE, "ab");
            if (f != NULL) {
                fputs("\n", f);
                fclose(f);
            }
        }
        printf("after an edit, changed: %s\n", cf_changed(cfg) ? "yes" : "no");

        /* The reload. Nothing is mutated: a new snapshot is built and
           the old one is released when this program is done with it. A
           reader still holding the old one keeps a configuration that
           does not move underneath them, which is why watching needs no
           lock and changes no contract. */
        {
            cf_config* next = load(argc, argv, &err);
            if (next == NULL) {
                fprintf(stderr, "settings: reload failed: %s\n", err.message);
                cf_config_free(cfg);
                return 1;
            }
            printf("reloaded, changed: %s\n", cf_changed(next) ? "yes" : "no");
            cf_config_free(cfg);
            cfg = next;
        }
        print(cfg);
        cf_config_free(cfg);
        return 0;
    }

    print(cfg);
    cf_config_free(cfg);
    return 0;
}
