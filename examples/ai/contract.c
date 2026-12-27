/* A contract: types, ranges, required keys, and what a refusal tells you. */
#include <configforge/configforge.h>

#include <stdio.h>

static void load(const char* port) {
    static const char* const levels[] = {"debug", "info", "warn", NULL};
    static const cf_pair     none     = {"log.level", "info"};
    cf_error                 err      = CF_ERROR_INIT;
    cf_builder*              b        = cf_build(NULL);
    cf_pair                  given[2];
    cf_def                   level;
    cf_config*               cfg;

    given[0]       = none;
    given[1].key   = "server.port";
    given[1].value = port;
    cf_builder_memory(b, "test", CF_RANK_USER_FILE, given, 2);
    /* start:1 */
    cf_builder_int(b, "server.port", 8080, 1, 65535, CF_REQUIRED);

    cf_def_init(&level, CF_TYPE_TEXT, "log.level"); /* sets level.size */
    level.allowed = levels;
    cf_builder_define(b, &level);

    cf_builder_unknown(b, CF_UNKNOWN_REJECT); /* a typo is an error */

    cfg = cf_builder_create(b, &err); /* frees b, whatever happens */
    if (cfg == NULL) {
        printf("%s | key %s | %s\n", cf_code_name((cf_code)err.code), err.key,
               err.message);
        cf_error_clear(&err); /* frees a long text the error owned */
        return;
    }
    printf("ok %d\n", (int)cf_get_int(cfg, "server.port", 0));
    cf_config_free(cfg);
    /* end:1 */
}

int main(void) {
    load("9000");
    load("99999");
    load("nine");
    return 0;
}
