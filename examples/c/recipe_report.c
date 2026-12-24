/*
 * recipe_report.c - the report a policy judges (examples/recipes/report.rego
 * and report.cue).
 *
 * A program writes where each of its values came from. Whether that is
 * allowed in production is somebody else's rule, in the language they keep
 * their other rules in. The report is the blind one: it says that a secret is
 * set and by which source, and not what it is.
 *
 *     ./recipe_report prod good > report-good.json
 *     ./recipe_report prod bad > report-bad.json
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

/* The mistakes of one deployment: the password in the file, a port that
   needs root, a value typed on the command line. */
static const char g_bad[]  = "[server]\nport = 80\n[db]\npassword = in-the-file\n";
static const char g_good[] = "[server]\nport = 9443\n";

int main(int argc, char** argv) {
    static char    text[16384];
    static char    program[]  = "recipe_report";
    static char    by_hand[]  = "--log.level=debug";
    static char    password[] = "APP_DB__PASSWORD=correct-horse";
    char*          args[3];
    char*          environment[2];
    int            bad  = argc > 2 && strcmp(argv[2], "bad") == 0;
    const char*    file = bad ? g_bad : g_good;
    cf_error       err  = CF_ERROR_INIT;
    cf_builder*    b    = cf_build(NULL);
    cf_config*     cfg;
    cf_report_info info = CF_REPORT_INFO_INIT;
    size_t         n;

    args[0]        = program;
    args[1]        = bad ? by_hand : NULL;
    args[2]        = NULL;
    environment[0] = bad ? NULL : password;
    environment[1] = NULL;

    cf_builder_document(b, "app.ini", CF_RANK_USER_FILE, file, strlen(file), "ini", 0);
    cf_builder_env(b, "env", CF_RANK_ENV, "APP_", environment);
    cf_builder_cli(b, "cli", CF_RANK_CLI, bad ? 2 : 1, args);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_text(b, "log.level", "info", 0);
    cf_builder_text(b, "db.password", NULL, CF_SENSITIVE);
    cfg = cf_builder_create(b, &err);
    if (cfg == NULL) {
        fprintf(stderr, "recipe_report: %s\n", err.message);
        return 1;
    }

    info.application = "example";
    info.profile     = argc > 1 ? argv[1] : "prod";
    n                = cf_report(cfg, &info, text, sizeof text);
    cf_config_free(cfg);
    if (n >= sizeof text) {
        return 1;
    }
    fputs(text, stdout);
    return 0;
}
