/*
 * sources.c - a build without one source: what asks for the source is
 * refused by the option's name, and the rest still loads. WITHOUT is the
 * option's number below (D-343).
 */

#include "configforge/configforge.h"

#include <stdio.h>
#include <string.h>

#define ENV 1
#define SECRETS 2
#define REGISTRY 3
#define SEARCH 4
#define CLI 5

static char* const g_env[]  = {(char*)"APP_PORT=9000", NULL};
static char        g_prog[] = "app";
static char        g_port[] = "--port=9000";
static char* const g_argv[] = {g_prog, g_port, NULL};

static int g_bad = 0;

static void expect(int ok, const char* what) {
    if (!ok) {
        printf("FAIL: %s\n", what);
        ++g_bad;
    }
}

/* The builder is refused, by the name of `option`. */
static void refused(cf_builder* b, const char* option) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = cf_builder_create(b, &err);

    expect(c == NULL, "a source that is not built is refused");
    expect(err.code == CF_E_CAPABILITY, "as a part that the build does not have");
    expect(strstr(err.message, option) != NULL, err.message);
    cf_config_free(c);
    cf_error_clear(&err);
}

int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  c;

#if WITHOUT == ENV
    b = cf_build(NULL);
    (void)cf_builder_env(b, "env", CF_RANK_ENV, "APP_", g_env);
    refused(b, "CF_WITH_ENV");
    expect(!cf_has_feature("env"), "the feature is not there");
#endif

#if WITHOUT == SECRETS
    b = cf_build(NULL);
    (void)cf_builder_secrets(b, "secrets", CF_RANK_ENV, "/run/secrets", "APP_",
                             CF_OPTIONAL);
    refused(b, "CF_WITH_SECRETS");
    b = cf_build(NULL);
    (void)cf_builder_credentials(b, NULL, CF_RANK_ENV, "APP_", CF_OPTIONAL);
    refused(b, "CF_WITH_SECRETS");
    expect(!cf_has_feature("secrets"), "the feature is not there");
#endif
#if WITHOUT == REGISTRY
    b = cf_build(NULL);
    (void)cf_builder_registry(b, "registry", CF_RANK_SYS_FILE, "HKCU\\Software\\App",
                              CF_OPTIONAL);
    refused(b, "CF_WITH_REGISTRY");
    expect(!cf_has_feature("registry"), "the feature is not there");
#endif
#if WITHOUT == SEARCH
    {
        static const char* const files[] = {"app.json", NULL};

        b = cf_build(NULL);
        (void)cf_builder_app_files(b, "app", "json");
        refused(b, "CF_WITH_SEARCH");
        b = cf_build(NULL);
        (void)cf_builder_search_up(b, "project", CF_RANK_USER_FILE, NULL, files, NULL,
                                   CF_OPTIONAL);
        refused(b, "CF_WITH_SEARCH");
        expect(!cf_has_feature("search"), "the feature is not there");
    }
#endif
#if WITHOUT == CLI
    b = cf_build(NULL);
    (void)cf_builder_cli(b, "cli", CF_RANK_CLI, 2, g_argv);
    refused(b, "CF_WITH_CLI");
    b = cf_app_builder("app", 2, g_argv);
    expect(!cf_builder_response_files(b), "nor is a response file read");
    refused(b, "CF_WITH_CLI");
    expect(!cf_has_feature("cli"), "the feature is not there");
#endif

    /* What a program begins with leaves out what is not built, and loads. */
    b = cf_app_builder("app", (WITHOUT == CLI) ? 2 : 1, g_argv);
    (void)cf_builder_int(b, "port", 8080, 1, 65535, 0);
    c = cf_builder_create(b, &err);
    expect(c != NULL, err.message);
    expect(cf_get_int(c, "port", 0) == 8080, "its defaults are there");
    cf_config_free(c);
    cf_error_clear(&err);
    (void)g_env;
    return (g_bad == 0) ? 0 : 1;
}
