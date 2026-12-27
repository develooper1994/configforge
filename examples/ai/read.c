/* Read settings from the command line and the environment, with defaults. */
#include <configforge/configforge.h>

#include <stdio.h>

int main(int argc, char** argv) {
    /* start:1 */
    cf_error   err = CF_ERROR_INIT;
    cf_config* cfg = cf_app("myapp", argc, argv, &err); /* reads no file */

    if (cfg == NULL) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }
    printf("port %d\n", (int)cf_get_int(cfg, "server.port", 8080));
    printf("host %s\n", cf_get_text(cfg, "server.host", "0.0.0.0"));
    cf_config_free(cfg); /* every text cf_get_text gave is gone now */
    /* end:1 */
    return 0;
}
