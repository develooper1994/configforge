/*
 * test_appfiles.c - cf_builder_app_files: a program's files where its
 * platform keeps them (D-124). C89.
 *
 * The planner (cfi_app_places) is a function of a platform and an
 * environment, so the places of all three platforms are checked on every
 * host; the builder cases read the fixtures CMake made in CF_APPFILES_DIR.
 */

#include <configforge/cf_platform.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

#if CF_WITH_SEARCH

#define SLOTS 4
#define ITEMS 12

static char  g_text[SLOTS][ITEMS][CF_PATH_MAX + 64];
static char* g_vec[SLOTS][ITEMS + 1];

/* A fixed environment vector from `items` (NULL-ended), in slot `slot`. */
static char* const* mkenv(int slot, const char* const* items) {
    int i;

    for (i = 0; i < ITEMS && items[i] != NULL; ++i) {
        strcpy(g_text[slot][i], items[i]);
        g_vec[slot][i] = g_text[slot][i];
    }
    g_vec[slot][i] = NULL;
    return g_vec[slot];
}

static cf_app_place g_pl[CF_APP_PLACES_MAX];
static char         g_arena[8192];

static size_t plan(cf_app_platform platform, const char* const* items, const char* name,
                   const char* profile) {
    cf_arena* ar = cf_arena_fixed(g_arena, sizeof g_arena);
    return cfi_app_places(ar, platform, mkenv(0, items), name, "toml", profile, g_pl,
                          CF_APP_PLACES_MAX);
}

/* No two places of one call share a rank. */
static void distinct(size_t n, const char* what) {
    size_t i;
    size_t j;
    int    clash = 0;

    for (i = 0; i < n; ++i) {
        for (j = i + 1; j < n; ++j) {
            if (g_pl[i].rank == g_pl[j].rank) {
                clash = 1;
            }
        }
    }
    check(!clash, what);
}

static void place(size_t i, size_t n, const char* path, int rank, cf_bool dir,
                  const char* what) {
    if (i >= n) {
        check(0, what);
        return;
    }
    check_text(g_pl[i].path, path, what);
    check(g_pl[i].rank == rank, what);
    check(g_pl[i].dir == dir, what);
}

static const char* const none[]      = {NULL};
static const char* const posix1[]    = {"XDG_CONFIG_HOME=/h/c", "XDG_CONFIG_DIRS=/a:/b",
                                        NULL};
static const char* const home1[]     = {"HOME=/home/u", NULL};
static const char* const relhome[]   = {"XDG_CONFIG_HOME=rel", "HOME=/home/u", NULL};
static const char* const reldirs1[]  = {"XDG_CONFIG_DIRS=rel:/x", NULL};
static const char* const reldirs2[]  = {"XDG_CONFIG_DIRS=rel", NULL};
static const char* const emptyhome[] = {"XDG_CONFIG_HOME=", "HOME=/home/u", NULL};
static const char* const four[]      = {"XDG_CONFIG_DIRS=/a:/b:/c:/d", NULL};
static const char* const slash[]     = {"XDG_CONFIG_HOME=/h/c/", NULL};

static void case_posix(void) {
    size_t n = plan(CF_APP_POSIX, posix1, "myapp", NULL);

    check(n == 5, "posix: five places");
    place(0, n, "/a/myapp/config.toml", 30, CF_FALSE, "posix: first file");
    place(1, n, "/a/myapp/conf.d", 28, CF_TRUE, "posix: first drop-in");
    place(2, n, "/b/myapp/config.toml", 33, CF_FALSE, "posix: second file");
    place(3, n, "/b/myapp/conf.d", 31, CF_TRUE, "posix: second drop-in");
    place(4, n, "/h/c/myapp/config.toml", 20, CF_FALSE, "posix: user file");
    distinct(n, "posix: distinct ranks");

    n = plan(CF_APP_POSIX, home1, "myapp", NULL);
    check(n == 3, "home: three places");
    place(2, n, "/home/u/.config/myapp/config.toml", 20, CF_FALSE, "home: user file");

    n = plan(CF_APP_POSIX, none, "myapp", NULL);
    check(n == 2, "no variables: the system pair");
    place(0, n, "/etc/myapp/config.toml", 30, CF_FALSE, "etc file");
    place(1, n, "/etc/myapp/conf.d", 28, CF_TRUE, "etc drop-in");

    n = plan(CF_APP_POSIX, relhome, "myapp", NULL);
    place(2, n, "/home/u/.config/myapp/config.toml", 20, CF_FALSE,
          "relative XDG_CONFIG_HOME is ignored");

    n = plan(CF_APP_POSIX, reldirs1, "myapp", NULL);
    check(n == 2, "relative entry skipped");
    place(0, n, "/x/myapp/config.toml", 30, CF_FALSE, "only /x");

    n = plan(CF_APP_POSIX, reldirs2, "myapp", NULL);
    place(0, n, "/etc/myapp/config.toml", 30, CF_FALSE, "no absolute entry: /etc");

    n = plan(CF_APP_POSIX, emptyhome, "myapp", NULL);
    place(2, n, "/home/u/.config/myapp/config.toml", 20, CF_FALSE,
          "empty XDG_CONFIG_HOME is unset");

    n = plan(CF_APP_POSIX, four, "myapp", NULL);
    check(n == 6, "four entries: the first three");
    place(4, n, "/c/myapp/config.toml", 36, CF_FALSE, "third file");
    place(5, n, "/c/myapp/conf.d", 34, CF_TRUE, "third drop-in");
    distinct(n, "four: distinct ranks");

    n = plan(CF_APP_POSIX, slash, "myapp", NULL);
    place(2, n, "/h/c/myapp/config.toml", 20, CF_FALSE, "a trailing slash is dropped");
}

static const char* const win1[] = {"ProgramData=C:\\ProgramData",
                                   "appdata=C:\\Users\\u\\AppData\\Roaming", NULL};
static const char* const win2[] = {"APPDATA=relative", "PROGRAMDATA=", NULL};
static const char* const win3[] = {"PROGRAMDATA=\\\\srv\\share", "XDG_CONFIG_DIRS=/a",
                                   "HOME=/home/u", "XDG_CONFIG_HOME=/h", NULL};

static void case_windows(void) {
    size_t n = plan(CF_APP_WINDOWS, win1, "myapp", NULL);

    check(n == 3, "windows: three places");
    place(0, n, "C:\\ProgramData\\myapp\\config.toml", 30, CF_FALSE, "win: file");
    place(1, n, "C:\\ProgramData\\myapp\\conf.d", 28, CF_TRUE, "win: drop-in");
    place(2, n, "C:\\Users\\u\\AppData\\Roaming\\myapp\\config.toml", 20, CF_FALSE,
          "win: user file");
    distinct(n, "win: distinct ranks");

    n = plan(CF_APP_WINDOWS, win2, "myapp", NULL);
    check(n == 0, "windows: relative and empty are ignored");

    n = plan(CF_APP_WINDOWS, win3, "myapp", NULL);
    check(n == 2, "windows: a UNC base, no XDG, no HOME");
    place(0, n, "\\\\srv\\share\\myapp\\config.toml", 30, CF_FALSE, "win: UNC");
}

static const char* const mac1[] = {"HOME=/Users/u", NULL};

static void case_macos(void) {
    size_t n = plan(CF_APP_MACOS, mac1, "myapp", NULL);

    check(n == 3, "macos: three places");
    place(0, n, "/Library/Application Support/myapp/config.toml", 30, CF_FALSE,
          "mac: file");
    place(1, n, "/Library/Application Support/myapp/conf.d", 28, CF_TRUE,
          "mac: drop-in");
    place(2, n, "/Users/u/Library/Application Support/myapp/config.toml", 20, CF_FALSE,
          "mac: user");
    distinct(n, "mac: distinct ranks");

    n = plan(CF_APP_MACOS, none, "myapp", NULL);
    check(n == 2, "macos: no HOME, no user place");
}

static const char* const prof[] = {"XDG_CONFIG_HOME=/h/c", "XDG_CONFIG_DIRS=/a:/b",
                                   NULL};

static void case_profile(void) {
    size_t n = plan(CF_APP_POSIX, prof, "myapp", "prod");

    check(n == 8, "profile: eight places");
    place(0, n, "/a/myapp/config.toml", 30, CF_FALSE, "p: a file");
    place(1, n, "/a/myapp/conf.d", 28, CF_TRUE, "p: a drop-in");
    place(2, n, "/a/myapp/config.prod.toml", 29, CF_FALSE, "p: a profile");
    place(3, n, "/b/myapp/config.toml", 33, CF_FALSE, "p: b file");
    place(4, n, "/b/myapp/conf.d", 31, CF_TRUE, "p: b drop-in");
    place(5, n, "/b/myapp/config.prod.toml", 32, CF_FALSE, "p: b profile");
    place(6, n, "/h/c/myapp/config.toml", 20, CF_FALSE, "p: user file");
    place(7, n, "/h/c/myapp/config.prod.toml", 19, CF_FALSE, "p: user profile");
    distinct(n, "profile: distinct ranks");

    n = plan(CF_APP_POSIX, prof, "myapp", NULL);
    check(n == 5, "no profile: no profile places");
}

static void case_limits(void) {
    static char  big[CF_PATH_MAX + 2];
    static char  buf[1024];
    char         base[CF_PATH_MAX + 32];
    const char*  env1[2];
    cf_arena*    ar;
    size_t       n;
    char* const* e;

    ar = cf_arena_fixed(g_arena, sizeof g_arena);
    check(cfi_app_places(ar, CF_APP_POSIX, mkenv(0, none), "myapp", "toml", NULL, g_pl,
                         CF_APP_PLACES_MAX - 1) == (size_t)-1,
          "a small cap");

    ar = cf_arena_fixed(buf, sizeof buf);
    while (cf_arena_alloc(ar, 64) != NULL) {
    }
    check(cfi_app_places(ar, CF_APP_POSIX, mkenv(0, posix1), "myapp", "toml", NULL,
                         g_pl, CF_APP_PLACES_MAX) == (size_t)-1,
          "no memory");

    memset(big, 'x', CF_PATH_MAX + 1);
    big[CF_PATH_MAX + 1] = '\0';
    n                    = plan(CF_APP_POSIX, none, big, NULL);
    check(n == (size_t)-1, "a name past CF_PATH_MAX");

    strcpy(base, "XDG_CONFIG_HOME=/");
    strcat(base, big);
    env1[0] = base;
    env1[1] = NULL;
    e       = mkenv(1, env1);
    ar      = cf_arena_fixed(g_arena, sizeof g_arena);
    check(cfi_app_places(ar, CF_APP_POSIX, e, "myapp", "toml", NULL, g_pl,
                         CF_APP_PLACES_MAX) == (size_t)-1,
          "a base past CF_PATH_MAX");
}

#if CF_WITH_INI && CF_WITH_DIR

#if CF_PLATFORM_WIN32
#define SEP "\\"
#define PLAT CF_APP_WINDOWS
#else
#define SEP "/"
#define PLAT CF_APP_POSIX
#endif

static char g_e[8][CF_PATH_MAX];

static char* const* fixture_env(const char* sys_dirs, const char* user) {
    static char* v[8];
    int          i = 0;

    if (user != NULL) {
        strcpy(g_e[i], "XDG_CONFIG_HOME=" CF_APPFILES_DIR "/");
        strcat(g_e[i], user);
        v[i] = g_e[i];
        ++i;
        strcpy(g_e[i], "APPDATA=" CF_APPFILES_DIR "/");
        strcat(g_e[i], user);
        v[i] = g_e[i];
        ++i;
    }
    if (sys_dirs != NULL) {
        strcpy(g_e[i], "XDG_CONFIG_DIRS=");
        strcat(g_e[i], sys_dirs);
        v[i] = g_e[i];
        ++i;
    }
    strcpy(g_e[i], "PROGRAMDATA=" CF_APPFILES_DIR "/sys2");
    v[i] = g_e[i];
    ++i;
    v[i] = NULL;
    return v;
}

static cf_config* contract_create(cf_builder* b, cf_error* err) {
    cf_builder_int(b, "server.workers", 1, 1, 64, 0);
    cf_builder_text(b, "server.host", "default", 0);
    cf_builder_text(b, "log.level", "info", 0);
    cf_builder_unknown(b, CF_UNKNOWN_REJECT);
    return cf_builder_create(b, err);
}

static void case_builder(void) {
    static char buf[16384];
#if CF_WITH_REPORT
    static char rep[32768];
#endif
    cf_error     err = CF_ERROR_INIT;
    cf_builder*  b   = cf_build(NULL);
    cf_config*   c;
    char* const* e =
        fixture_env(CF_APPFILES_DIR "/sys1:" CF_APPFILES_DIR "/sys2", "home");

    cf_builder_env(b, "env", CF_RANK_ENV, "MYAPP_", e);
    check(cfi_builder_app_files(b, "myapp", "ini", PLAT, e), "f: app files added");
    c = contract_create(b, &err);
    check(c != NULL, "f: created");
    if (c == NULL) {
        printf("f: %s\n", err.message);
        return;
    }
    check(cf_get_int(c, "server.workers", -1) == 16, "f: the user's file wins");
#if CF_PLATFORM_WIN32
    check_text(cf_get_text(c, "server.host", ""), "sys2", "f: the one base is sys2");
    check_text(cf_get_text(c, "log.level", ""), "info", "f: sys2 has no log level");
#else
    check_text(cf_get_text(c, "server.host", ""), "sys1",
               "f: the first dir beats the second");
    check_text(cf_get_text(c, "log.level", ""), "warn", "f: only sys1 sets it");
#endif
    cf_explain(c, "server.workers", buf, sizeof buf);
    has(buf, "home" SEP "myapp" SEP "config.ini", "f: explain names the user's file");
#if !CF_PLATFORM_WIN32
    /* A target that cannot list a directory reads no drop-in. */
    if (cf_platform_has_dir_list()) {
        has(buf, "10-a.ini", "f: explain names the drop-in it beat");
    }
#endif
    cf_inspect(c, buf, sizeof buf);
    has(buf,
        "note: source '" CF_APPFILES_DIR "/sys2" SEP "myapp" SEP
        "conf.d' supplied nothing",
        "f: a path that held nothing is told");
#if CF_WITH_REPORT
    {
        cf_report_info info = CF_REPORT_INFO_INIT;
        cf_report(c, &info, rep, sizeof rep);
#if CF_PLATFORM_WIN32
        has(rep, "myapp", "f: the report lists the path");
#else
        has(rep, CF_APPFILES_DIR "/sys2/myapp/conf.d", "f: the report lists the path");
#endif
    }
#endif
    cf_config_free(c);
}

static void case_dropin(void) {
    cf_error     err = CF_ERROR_INIT;
    cf_builder*  b   = cf_build(NULL);
    cf_config*   c;
    static char  e0[CF_PATH_MAX];
    static char  e1[CF_PATH_MAX];
    static char* e[3];

    strcpy(e0, "XDG_CONFIG_DIRS=" CF_APPFILES_DIR "/sys1");
    strcpy(e1, "PROGRAMDATA=" CF_APPFILES_DIR "/sys1");
    e[0] = e0;
    e[1] = e1;
    e[2] = NULL;
    cf_builder_env(b, "env", CF_RANK_ENV, "MYAPP_", e);
    check(cfi_builder_app_files(b, "myapp", "ini", PLAT, e), "g: added");
    c = contract_create(b, &err);
    check(c != NULL, "g: created");
    if (c != NULL) {
        check(cf_get_int(c, "server.workers", -1) ==
                  (cf_platform_has_dir_list() ? 4 : 2),
              "g: the drop-in beats the file");
        cf_config_free(c);
    }
}

static void refused(const char* name, const char* format, const char* message,
                    const char* what) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    check(!cf_builder_app_files(b, name, format), what);
    c = cf_builder_create(b, &err);
    check(c == NULL, what);
    has(err.message, message, what);
    if (c != NULL) {
        cf_config_free(c);
    }
    cf_error_clear(&err);
}

static void case_refusals(void) {
    char sixty5[66];

    memset(sixty5, 'a', 65);
    sixty5[65] = '\0';
    refused("my/app", "ini", "is not a program name", "h: a slash");
    refused("..", "ini", "is not a program name", "h: dot dot");
    refused(sixty5, "ini", "is not a program name", "h: 65 bytes");
    refused("", "ini", "is not a program name", "h: empty");
    refused(NULL, "ini", "is not a program name", "h: NULL");
    refused("myapp", "tmol", "this build has no format 'tmol'", "h: a typo");
    check(!cf_builder_app_files(NULL, "myapp", "ini"), "h: a NULL builder");
}

static void case_native(void) {
    static char              buf[16384];
    cf_error                 err = CF_ERROR_INIT;
    cf_builder*              b   = cf_build(NULL);
    cf_config*               c;
    static char              v[5][CF_PATH_MAX];
    static char*             e[6];
    static const char* const names[] = {"XDG_CONFIG_HOME", "XDG_CONFIG_DIRS", "APPDATA",
                                        "PROGRAMDATA", "HOME"};
    int                      i;

    for (i = 0; i < 5; ++i) {
        strcpy(v[i], names[i]);
        strcat(v[i], "=" CF_APPFILES_DIR "/none");
        e[i] = v[i];
    }
    e[5] = NULL;
    cf_builder_env(b, "env", CF_RANK_ENV, "MYAPP_", e);
    check(cf_builder_app_files(b, "myapp", "ini"), "i: added");
    c = cf_builder_create(b, &err);
    check(c != NULL, "i: created with nothing to read");
    if (c != NULL) {
        cf_inspect(c, buf, sizeof buf);
        has(buf, "supplied nothing", "i: told");
        has(buf, "myapp", "i: a path with the name");
        cf_config_free(c);
    }
}

#endif

#endif /* CF_WITH_SEARCH */

int main(void) {
#if CF_WITH_SEARCH
    case_posix();
    case_windows();
    case_macos();
    case_profile();
    case_limits();
#if CF_WITH_INI && CF_WITH_DIR
    case_builder();
    case_dropin();
    case_refusals();
    case_native();
#else
    printf("skipped: no INI or no directory source in this build\n");
#endif
#else
    printf("skipped: a build without CF_WITH_SEARCH\n");
#endif
    return cf_test_done();
}
