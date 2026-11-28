/*
 * test_app_profile.c - profiles: --profile NAME or <PREFIX>PROFILE adds
 * config.<profile>.<ext> above each base file of cf_builder_app_files
 * (D-120). C89.
 *
 * The finder (cfi_app_profile) is a function of a command line and an
 * environment; the builder cases read the fixtures CMake made in
 * CF_PROFILE_DIR.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_INI && CF_WITH_DIR

#if CF_PLATFORM_WIN32
#define PLAT CF_APP_WINDOWS
#else
#define PLAT CF_APP_POSIX
#endif

#define SLOTS 3
#define ITEMS 8
#define WIDTH 128

static char  g_text[SLOTS][ITEMS][WIDTH];
static char* g_vec[SLOTS][ITEMS + 1];

/* A NULL-ended vector of `items`, kept in slot `slot`. */
static char* const* mkvec(int slot, const char* const* items, int* count) {
    int i;

    for (i = 0; items[i] != NULL && i < ITEMS; ++i) {
        strcpy(g_text[slot][i], items[i]);
        g_vec[slot][i] = g_text[slot][i];
    }
    g_vec[slot][i] = NULL;
    if (count != NULL) {
        *count = i;
    }
    return g_vec[slot];
}

/* cfi_app_profile over a command line and an environment given as text. */
static int find(const char* const* av, const char* const* ev, char* out, size_t cap) {
    static const char* const none[] = {NULL};
    int                      argc   = 0;
    char* const*             argv   = mkvec(0, av, &argc);

    return cfi_app_profile(argc, argv, mkvec(1, (ev != NULL) ? ev : none, NULL),
                           "MYAPP_", out, cap);
}

static void case_find(void) {
    static const char* const eq[]     = {"app", "--profile=prod", NULL};
    static const char* const sp[]     = {"app", "--profile", "prod", NULL};
    static const char* const two[]    = {"app", "--profile=a", "--profile", "b", NULL};
    static const char* const empty[]  = {"app", "--profile=", NULL};
    static const char* const after[]  = {"app", "--", "--profile=prod", NULL};
    static const char* const last[]   = {"app", "--profile", NULL};
    static const char* const plain[]  = {"app", NULL};
    static const char* const bad_up[] = {"app", "--profile=../x", NULL};
    static const char* const bad_sp[] = {"app", "--profile=a b", NULL};
    static const char* const big[]    = {
        "app", "--profile=012345678901234567890123456789012", NULL};
    static const char* const e_x[]       = {"MYAPP_PROFILE=x", NULL};
    static const char* const e_staging[] = {"MYAPP_PROFILE=staging", NULL};
    static const char* const e_empty[]   = {"MYAPP_PROFILE=", NULL};
    static const char* const e_other[]   = {"OTHER_PROFILE=x", NULL};
    char                     out[64];

    out[0] = '\0';
    check(find(eq, NULL, out, sizeof out) == 1, "a: --profile=prod is found");
    check_text(out, "prod", "a: --profile=prod names prod");
    out[0] = '\0';
    check(find(sp, NULL, out, sizeof out) == 1, "a: --profile prod is found");
    check_text(out, "prod", "a: --profile prod names prod");
    out[0] = '\0';
    check(find(two, NULL, out, sizeof out) == 1, "a: two occurrences");
    check_text(out, "b", "a: the last wins");
    check(find(empty, e_x, out, sizeof out) == 0, "a: an empty value is none");
    check(find(after, NULL, out, sizeof out) == 0, "a: nothing counts after --");
    check(find(last, NULL, out, sizeof out) == 0, "a: a last --profile is none");
    out[0] = '\0';
    check(find(plain, e_staging, out, sizeof out) == 1, "a: the environment alone");
    check_text(out, "staging", "a: the environment names staging");
    out[0] = '\0';
    check(find(eq, e_x, out, sizeof out) == 1, "a: the command line beats it");
    check_text(out, "prod", "a: the command line names prod");
    check(find(plain, e_empty, out, sizeof out) == 0, "a: an empty variable is none");
    check(find(plain, e_other, out, sizeof out) == 0, "a: another prefix is none");
    check(find(plain, NULL, out, sizeof out) == 0, "a: neither is none");
    check(find(bad_up, NULL, out, sizeof out) == -1, "a: ../x is no name");
    check_text(out, "../x", "a: the text is kept");
    check(find(bad_sp, NULL, out, sizeof out) == -1, "a: a b is no name");
    check(find(big, NULL, out, sizeof out) == -1, "a: 33 bytes is no name");
    check(find(plain, NULL, out, 0) == 0, "a: no room, nothing found");
}

static char g_e[6][CF_PATH_MAX];

/* The environment of the fixtures; `profile` (or NULL) adds MYAPP_PROFILE. */
static char* const* fixture_env(const char* profile) {
    static char* v[7];
    int          i = 0;

    strcpy(g_e[0], "XDG_CONFIG_HOME=" CF_PROFILE_DIR "/home");
    strcpy(g_e[1], "XDG_CONFIG_DIRS=" CF_PROFILE_DIR "/sys1");
    strcpy(g_e[2], "APPDATA=" CF_PROFILE_DIR "/home");
    strcpy(g_e[3], "PROGRAMDATA=" CF_PROFILE_DIR "/sys1");
    for (i = 0; i < 4; ++i) {
        v[i] = g_e[i];
    }
    if (profile != NULL) {
        strcpy(g_e[4], "MYAPP_PROFILE=");
        strcat(g_e[4], profile);
        v[i++] = g_e[4];
    }
    v[i] = NULL;
    return v;
}

static cf_builder* contract(const char* flag, cf_bool app_files, char* const* e) {
    static char  arg0[] = "app";
    static char* av[3];
    static char  flag_text[WIDTH];
    cf_builder*  b;
    int          argc = 1;

    av[0] = arg0;
    av[1] = NULL;
    av[2] = NULL;
    if (flag != NULL) {
        strcpy(flag_text, flag);
        av[1] = flag_text;
        argc  = 2;
    }
    b = cf_app_builder("myapp", argc, av);
    cf_builder_text(b, "server.host", "dflt", 0);
    cf_builder_text(b, "log.level", "info", 0);
    cf_builder_int(b, "server.workers", 1, 1, 64, 0);
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    if (app_files) {
        (void)cfi_builder_app_files(b, "myapp", "ini", PLAT, e);
    }
    return b;
}

static cf_config* made(const char* flag, const char* env_profile, cf_error* err) {
    return cf_builder_create(contract(flag, CF_TRUE, fixture_env(env_profile)), err);
}

static void case_prod(void) {
    static char buf[8192];
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c   = made("--profile=prod", NULL, &err);

    check(c != NULL, "b: created");
    if (c == NULL) {
        printf("b: %s\n", err.message);
        return;
    }
    check_text(cf_get_text(c, "server.host", ""), "prod-home",
               "b: the user's profile beats the system base");
    check_text(cf_get_text(c, "log.level", ""), "error",
               "b: the system profile beats the system base");
    check(cf_get_int(c, "server.workers", -1) == 3, "b: the base still counts");
    check_text(cf_get_text(c, "profile", ""), "prod", "b: the key is prod");
    check_text(cf_profile(c), "prod", "b: cf_profile is prod");
    cf_explain(c, "server.host", buf, sizeof buf);
    has(buf, "config.prod.ini", "b: explain names the profile file");
    cf_explain(c, "profile", buf, sizeof buf);
    has(buf, "prod", "b: explain says which won");
    cf_config_free(c);
}

static void case_none(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = made(NULL, NULL, &err);

    check(c != NULL, "c: created");
    if (c == NULL) {
        printf("c: %s\n", err.message);
        return;
    }
    check(cf_profile(c) == NULL, "c: no profile");
    check_text(cf_get_text(c, "server.host", ""), "sys", "c: the base alone");
    check_text(cf_get_text(c, "log.level", ""), "warn", "c: the base alone");
    check_text(cf_get_text(c, "profile", "none"), "none", "c: the key has no value");
    check(cf_profile(NULL) == NULL, "c: a NULL configuration");
    cf_config_free(c);
}

#if CF_WITH_REPORT
static void case_report(void) {
    static char    rep[32768];
    cf_error       err  = CF_ERROR_INIT;
    cf_config*     c    = made("--profile=prod", NULL, &err);
    cf_config*     n    = made(NULL, NULL, &err);
    cf_report_info info = CF_REPORT_INFO_INIT;

    check(c != NULL && n != NULL, "d: created");
    if (c == NULL || n == NULL) {
        cf_config_free(c);
        cf_config_free(n);
        return;
    }
    cf_report(c, NULL, rep, sizeof rep);
    has(rep, "\"profile\": \"prod\"", "d: a NULL info");
    cf_report(c, &info, rep, sizeof rep);
    has(rep, "\"profile\": \"prod\"", "d: an info that names none");
    info.profile = "staging";
    cf_report(c, &info, rep, sizeof rep);
    has(rep, "\"profile\": \"staging\"", "d: the caller's own wins");
    info.profile = NULL;
    cf_report(n, &info, rep, sizeof rep);
    has(rep, "\"profile\": null", "d: no profile at all");
    cf_config_free(c);
    cf_config_free(n);
}
#endif

static void case_derive(void) {
    static const cf_pair pair = {"server.workers", "5"};
    cf_error             err  = CF_ERROR_INIT;
    cf_config*           c    = made("--profile=prod", NULL, &err);
    cf_config*           d;

    check(c != NULL, "e: created");
    if (c == NULL) {
        return;
    }
    d = cf_derive(c, "admin", &pair, 1, &err);
    check(d != NULL, "e: derived");
    if (d != NULL) {
        check_text(cf_profile(d), "prod", "e: a derived configuration keeps it");
        cf_config_free(d);
    }
    cf_config_free(c);
}

static void refused(const char* flag, const char* env_profile, const char* what) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = made(flag, env_profile, &err);

    check(c == NULL, what);
    has(err.message, "is not a profile name", what);
    if (c != NULL) {
        cf_config_free(c);
    }
    cf_error_clear(&err);
}

static void case_refused(void) {
    refused("--profile=../x", NULL, "f: a path as a name");
    refused(NULL, "../x", "f: a path in the environment");
}

static void case_own_key(void) {
    cf_error     err    = CF_ERROR_INIT;
    static char  arg0[] = "app";
    static char* av[2];
    cf_builder*  b;
    cf_config*   c;

    av[0] = arg0;
    av[1] = NULL;
    b     = cf_app_builder("myapp", 1, av);
    cf_builder_text(b, "profile", "dev", 0);
    check(cfi_builder_app_files(b, "myapp", "ini", PLAT, fixture_env(NULL)),
          "g: app files");
    c = cf_builder_create(b, &err);
    check(c != NULL, "g: created");
    if (c == NULL) {
        printf("g: %s\n", err.message);
    } else {
        check_text(cf_get_text(c, "profile", ""), "dev", "g: the program's own key");
        check(cf_profile(c) == NULL, "g: no profile was given");
        cf_config_free(c);
    }
}

#endif

int main(void) {
#if CF_WITH_INI && CF_WITH_DIR
    case_find();
    case_prod();
    case_none();
#if CF_WITH_REPORT
    case_report();
#endif
    case_derive();
    case_refused();
    case_own_key();
#else
    printf("skipped: no INI or no directory source in this build\n");
#endif
    return cf_test_done();
}
