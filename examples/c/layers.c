/*
 * layers.c - where a value comes from, with every kind of source at once.
 *
 * A deployed program rarely reads one file. A vendor ships defaults, an
 * administrator drops a file into conf.d, a container passes a .env, the
 * environment says something, and somebody types a flag. This is that
 * program, with each layer above the one before it:
 *
 *     the definitions' defaults          (rank 40)
 *     app.toml, shipped with the program (35)
 *     conf.d/, in the platform's system place (28)
 *     .env                               (15)
 *     the environment, LAYERS_*          (10)
 *     the command line                    (0)
 *
 * and then it asks, for one key from each layer, why the value is what
 * it is. The files are in examples/c/layers/; the suite runs this there.
 *
 * cf_builder_app_files adds the platform's own places for a program named
 * "layers": its system file and conf.d/, and the user's file. Here the
 * system place is pointed at this directory (XDG_CONFIG_DIRS or PROGRAMDATA
 * in the fixed environment); a real program passes cf_environ(). A place
 * that holds nothing is listed all the same, as cf_inspect shows at the end.
 *
 *     cd examples/c/layers && ../../../build/examples/c/layers
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

/* The directory that holds layers/: the build says where; without it ".." is
   not an absolute path, which the XDG rule ignores, and nothing is found. */
#ifndef LAYERS_ROOT
#define LAYERS_ROOT ".."
#endif

int main(void) {
    /* Fixed rather than the process's own, so that the output is the
       same on every machine; cf_environ() and argc/argv are what a real
       program passes. */
    static char  e0[] = "LAYERS_LOG__LEVEL=warn";
    static char  e1[1024];
    static char  e2[1024];
    static char* env[]  = {e0, e1, e2, NULL};
    static char  a0[]   = "layers";
    static char  a1[]   = "--server.port=9443";
    static char* argv[] = {a0, a1, NULL};

    static const char* const keys[] = {"server.host", "server.port", "server.workers",
                                       "db.url",      "log.level",   "cache.size",
                                       NULL};
    static char              why[2048];
    static char              insp[4096];
    char*                    line;
    cf_error                 err = CF_ERROR_INIT;
    cf_builder*              b   = cf_build(NULL);
    cf_config*               cfg;
    size_t                   i;

    strcpy(e1, "XDG_CONFIG_DIRS=" LAYERS_ROOT);
    strcpy(e2, "PROGRAMDATA=" LAYERS_ROOT);
    cf_builder_env(b, "env", CF_RANK_ENV, "LAYERS_", env);
    cf_builder_file(b, "app.toml", 35, "app.toml", NULL, 0);
    cf_builder_app_files(b, "layers", "toml");
    cf_builder_dotenv(b, ".env", 15, ".env", "LAYERS_", CF_OPTIONAL);
    cf_builder_cli(b, "cli", CF_RANK_CLI, 2, argv);

    /* The contract: what the program reads, with a default for each. */
    cf_builder_text(b, "server.host", "127.0.0.1", 0);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_int(b, "server.workers", 2, 1, 64, 0);
    cf_builder_text(b, "db.url", "sqlite:dev.db", CF_SENSITIVE);
    cf_builder_text(b, "log.level", "info", 0);
    cf_builder_int(b, "cache.size", 64, 1, 4096, 0);
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);

    cfg = cf_builder_create(b, &err);
    if (cfg == NULL) {
        fprintf(stderr, "layers: %s\n", err.message);
        return 1;
    }

    /* One answer per key: the winner, everything it beat, and where each
       was set. db.url is sensitive, so its values are not printed - only
       that they exist and where. */
    for (i = 0; keys[i] != NULL; ++i) {
        cf_explain(cfg, keys[i], why, sizeof why);
        fputs(why, stdout);
        fputs("\n", stdout);
    }

    /* A path that was looked at and held nothing is not a key: cf_inspect
       says so, one line each. */
    cf_inspect(cfg, insp, sizeof insp);
    line = insp;
    while (*line != '\0') {
        char* end = strchr(line, '\n');

        if (end != NULL) {
            *end = '\0';
        }
        if (strstr(line, "supplied nothing") != NULL) {
            fputs(line, stdout);
            fputs("\n", stdout);
        }
        if (end == NULL) {
            break;
        }
        line = end + 1;
    }
    cf_config_free(cfg);
    return 0;
}
