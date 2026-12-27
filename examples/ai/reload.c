/* A snapshot never changes. To reload, build a new one and swap. */
#include <configforge/configforge.h>

#include <stdio.h>

static cf_config* load(cf_error* err) {
    cf_builder* b = cf_build(NULL);
    cf_builder_read(b, "live.toml", NULL);
    return cf_builder_create(b, err);
}

static void save(const char* text) {
    FILE* f = fopen("live.toml", "wb");
    if (f != NULL) {
        fputs(text, f);
        fclose(f);
    }
}

int main(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* cfg;
    cf_config* next;

    save("port = 8000\n");
    cfg = load(&err);
    if (cfg == NULL) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }
    save("port = 9443\nworkers = 4\n");

    /* start:1 */
    if (cf_changed(cfg)) { /* you ask; the library calls nothing back */
        next = load(&err);
        if (next == NULL) {
            fprintf(stderr, "kept the old one: %s\n", err.message);
        } else {
            char changes[512];

            cf_diff_text(cfg, next, changes, sizeof changes);
            fputs(changes, stdout);
            cf_config_free(cfg);
            cfg = next;
        }
    }
    /* end:1 */
    cf_config_free(cfg);
    return 0;
}
