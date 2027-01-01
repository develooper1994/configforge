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

#if CF_WITH_INI && CF_WITH_DIR && CF_WITH_SEARCH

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

    for (i = 0; i < ITEMS && items[i] != NULL; ++i) {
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

static cf_config* made(int argc, char** argv, const char* env_profile, cf_error* err) {
    cf_builder* b = cf_app_builder("myapp", argc, argv);

    cf_builder_text(b, "server.host", "dflt", 0);
    cf_builder_text(b, "log.level", "info", 0);
    cf_builder_int(b, "server.workers", 1, 1, 64, 0);
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    (void)cfi_builder_app_files(b, "myapp", "ini", PLAT, fixture_env(env_profile));
    return cf_builder_create(b, err);
}

#if CF_WITH_REPORT
static void case_report(const cf_config* c, cf_bool prod) {
    static char    rep[32768];
    cf_report_info info = CF_REPORT_INFO_INIT;

    if (prod) {
        cf_report(c, NULL, rep, sizeof rep);
        has(rep, "\"profile\": \"prod\"", "d: a NULL info");
        cf_report(c, &info, rep, sizeof rep);
        has(rep, "\"profile\": \"prod\"", "d: an info that names none");
        info.profile = "staging";
        cf_report(c, &info, rep, sizeof rep);
        has(rep, "\"profile\": \"staging\"", "d: the caller's own wins");
    } else {
        cf_report(c, &info, rep, sizeof rep);
        has(rep, "\"profile\": null", "d: no profile at all");
    }
}
#endif

static void case_prod(int argc, char** argv) {
    static char buf[8192];
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c   = made(argc, argv, NULL, &err);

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
#if CF_WITH_REPORT
    case_report(c, CF_TRUE);
#endif
    cf_config_free(c);
}

static void case_none(int argc, char** argv) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = made(argc, argv, NULL, &err);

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
#if CF_WITH_REPORT
    case_report(c, CF_FALSE);
#endif
    cf_config_free(c);
}

static void case_derive(int argc, char** argv) {
    static const cf_pair pair = {"server.workers", "5"};
    cf_error             err  = CF_ERROR_INIT;
    cf_config*           c    = made(argc, argv, NULL, &err);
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

static void refused(int argc, char** argv, const char* env_profile, const char* what) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = made(argc, argv, env_profile, &err);

    check(c == NULL, what);
    has(err.message, "is not a profile name", what);
    if (c != NULL) {
        cf_config_free(c);
    }
    cf_error_clear(&err);
}

static void case_own_key(int argc, char** argv) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_app_builder("myapp", argc, argv);
    cf_config*  c;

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

int main(int argc, char** argv) {
#if CF_WITH_INI && CF_WITH_DIR && CF_WITH_SEARCH
    /* cf_app_builder reads the actual wide command line on Windows. */
    if (argc == 2 && strcmp(argv[1], "--profile=prod") == 0) {
        case_prod(argc, argv);
        case_derive(argc, argv);
    } else if (argc == 2 && strcmp(argv[1], "--profile=../x") == 0) {
        refused(argc, argv, NULL, "f: a path as a name");
    } else if (argc == 1) {
        case_find();
        case_none(argc, argv);
        refused(argc, argv, "../x", "f: a path in the environment");
        case_own_key(argc, argv);
    } else {
        check(0, "unexpected test arguments");
    }
#else
    (void)argc;
    (void)argv;
    printf("skipped: no INI, no directory source or no search in this build\n");
#endif
    return cf_test_done();
}
