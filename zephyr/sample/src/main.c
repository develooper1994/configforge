/*
 * main.c - a value and why it is what it is, on Zephyr (M-28).
 *
 * The document stands for bytes a device got from flash or a link.
 */

#include <configforge/configforge.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    static const char text[] = "{\"server\": {\"port\": 9443}}";
    cf_error          err    = CF_ERROR_INIT;
    cf_builder*       b      = cf_build(NULL);
    cf_config*        c;
    char              why[512];

    cf_builder_document(b, "flash", CF_RANK_USER_FILE, text, strlen(text), "json", 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    c = cf_builder_create(b, &err);
    if (c == NULL) {
        printf("refused: %s\n", err.message);
        return 1;
    }
    cf_explain(c, "server.port", why, sizeof why);
    printf("ConfigForge %s\n%s", cf_version(), why);
    cf_config_free(c);
    return 0;
}
