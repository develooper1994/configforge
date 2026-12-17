/*
 * start.c - docs/start/c.md: from the build to explain() (D-160).
 *
 *   ./start                     server.port = 8080, the contract's default
 *   ./start --server.port=7000  the command line overrides it, and says so
 */

#include <configforge/configforge.h>

#include <stdio.h>

int main(int argc, char** argv) {
    cf_error    err = CF_ERROR_INIT;
    cf_config*  cfg;
    static char why[1024];
    /* start:2 */
    cf_builder* b = cf_build(NULL);
    if (b == NULL || !cf_builder_int(b, "server.port", 8080, 1, 65535, 0) ||
        !cf_builder_cli(b, "cli", CF_RANK_CLI, argc, argv)) {
        cf_builder_abort(b);
        return 1;
    }
    /* end:2 */
    /* start:3 */
    cfg = cf_builder_create(b, &err);
    if (cfg == NULL) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }
    printf("server.port = %d\n", (int)cf_get_int(cfg, "server.port", 0));
    /* end:3 */
    /* start:5 */
    cf_explain(cfg, "server.port", why, sizeof why);
    fputs(why, stdout);
    /* end:5 */
    cf_config_free(cfg);
    return 0;
}
