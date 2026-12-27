/*
 * why.c - the README's program: a file, a contract and the reason for a value.
 *
 *   ./why                                  run where app.toml is
 *   ./why --cf.explain=server.port
 */

/* start:1 */
#include <configforge/configforge.h>

#include <stdio.h>

int main(int argc, char** argv) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_app_builder("myapp", argc, argv); /* --key and MYAPP_KEY */
    cf_config*  cfg;
    char        why[1024];

    cf_builder_read(b, "app.toml", NULL);                /* one file */
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0); /* the contract */
    cf_builder_text(b, "server.host", "0.0.0.0", 0);
    cf_builder_text(b, "cf.explain", NULL, CF_TRANSIENT); /* the question */

    cfg = cf_builder_create(b, &err); /* the one place it can fail */
    if (cfg == NULL) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }

    if (cf_has(cfg, "cf.explain")) {
        cf_explain(cfg, cf_get_text(cfg, "cf.explain", ""), why, sizeof why);
        fputs(why, stdout);
    } else {
        printf("listening on %s:%d\n", cf_get_text(cfg, "server.host", ""),
               (int)cf_get_int(cfg, "server.port", 0));
    }

    cf_config_free(cfg);
    return 0;
}
/* end:1 */
