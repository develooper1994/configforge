/* Change a file in its own bytes: comments, order and quoting stay. */
#include <configforge/cf_docedit.h>

#include <stdio.h>

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_docedit* e   = cf_docedit_open("service.toml", NULL, NULL, &err);
    FILE*       f;
    char        line[128];

    if (e == NULL) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }
    /* start:1 */
    if (!cf_docedit_set_int(e, "server.port", 9100) ||
        !cf_docedit_set_bool(e, "server.tls", CF_TRUE) ||
        !cf_docedit_unset(e, "plugins.cache.size")) {
        cf_docedit_abort(e);
        return 1;
    }
    if (!cf_docedit_commit(e, &err)) { /* frees e; all or nothing */
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }
    /* end:1 */
    f = fopen("service.toml", "r");
    while (f != NULL && fgets(line, sizeof line, f) != NULL) {
        fputs(line, stdout);
    }
    if (f != NULL) {
        fclose(f);
    }
    return 0;
}
