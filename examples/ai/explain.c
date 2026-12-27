/* Why does a key have its value: the chain, and the winning place alone. */
#include <configforge/configforge.h>

#include <stdio.h>

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  cfg;
    char        text[1024]; /* cf_explain returns the length it needs */

    /* start:1 */
    cf_builder_read(b, "service.toml", NULL); /* format from the name */
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cfg = cf_builder_create(b, &err);
    if (cfg == NULL) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }
    cf_explain(cfg, "server.port", text, sizeof text);
    fputs(text, stdout);
    printf("set at %s\n", cf_where(cfg, "server.port"));
    printf("has server.tls: %s\n", cf_has(cfg, "server.tls") ? "yes" : "no");
    /* end:1 */
    cf_config_free(cfg);
    return 0;
}
