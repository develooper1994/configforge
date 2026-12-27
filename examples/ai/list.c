/* Arrays are keys `name.0`, `name.1`, ...; tables are walked by prefix. */
#include <configforge/configforge.h>

#include <stdio.h>

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  cfg;
    cf_iter     it;
    size_t      i, n;
    char        key[CF_KEY_MAX];

    cf_builder_read(b, "service.toml", NULL);
    cfg = cf_builder_create(b, &err);
    if (cfg == NULL) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }

    /* start:1 */
    n = cf_array_count(cfg, "server.hosts");
    for (i = 0; i < n; ++i) {
        cf_array_key(key, sizeof key, "server.hosts", i);
        printf("host %s\n", cf_get_text(cfg, key, ""));
    }

    if (cf_iter_children(&it, cfg, "plugins.")) { /* auth, cache */
        while (cf_iter_next(&it)) {
            printf("plugin %.*s\n", (int)it.namelen, it.name);
        }
    }
    if (cf_iter_keys(&it, cfg, "plugins.")) { /* every key under it */
        while (cf_iter_next(&it)) {
            printf("key %s\n", it.key);
        }
    }
    cf_config_free(cfg);
    /* end:1 */
    return 0;
}
