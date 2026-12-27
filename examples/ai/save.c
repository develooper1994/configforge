/* Save what the user changed, in a file the library keeps, under a contract. */
#include <configforge/configforge.h>

#include <stdio.h>

static cf_config* load(cf_error* err) {
    cf_builder* b = cf_build(NULL);
    /* start:1 */
    cf_builder_overrides(b, "user", CF_RANK_USER_FILE, "user.json");
    cf_builder_writable(b, "user"); /* without this cf_write refuses */
    /* end:1 */
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    return cf_builder_create(b, err);
}

int main(void) {
    cf_error      err = CF_ERROR_INIT;
    cf_config*    cfg = load(&err);
    cf_write_item change;
    char          json[256];

    if (cfg == NULL) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }
    /* start:2 */
    change.key = "server.port";
    change.op  = CF_WRITE_SET;
    cf_value_int(&change.value, 9000);
    if (!cf_write(cfg, "user", &change, 1, "settings screen", &err)) {
        fprintf(stderr, "%s\n", err.message);
    }
    cf_config_free(cfg); /* the old snapshot still says 8080 */
    /* end:2 */

    cfg = load(&err);
    if (cfg == NULL) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }
    cf_emit(cfg, "json", CF_EMIT_CONFIGURED, 0, json, sizeof json, &err);
    fputs(json, stdout);
    cf_config_free(cfg);
    return 0;
}
