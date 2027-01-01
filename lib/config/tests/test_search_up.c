/*
 * test_search_up.c - cf_builder_search_up: a program's file looked for from a
 * directory up to the root of its project (D-298). C89.
 *
 * The directories are CMake's (lib/config/tests/CMakeLists.txt), and the test runs
 * in one of them, p/a/b. The step to a parent, cfi_path_up, is a function of the
 * text, so the paths of every platform are checked on every host.
 */

#if defined(CF_TEST_POSIX)
/* chmod: POSIX, which glibc hides in strict C89. */
#define _POSIX_C_SOURCE 200112L
#include <sys/stat.h>
#include <sys/types.h>
#endif

#include <configforge/cf_platform_file.h>
#include <configforge/configforge.h>

#include <string.h>

#include "cf_test.h"

#if CF_WITH_SEARCH

static void up(cf_app_platform platform, const char* path, const char* want) {
    char         got[128];
    const size_t n = cfi_path_up(platform, path, strlen(path));

    (void)memcpy(got, path, n);
    got[n] = '\0';
    check_text(got, want, path);
}

static void case_paths(void) {
    up(CF_APP_POSIX, "/a/bc", "/a");
    up(CF_APP_POSIX, "/a//bc//", "/a");
    up(CF_APP_POSIX, "/a", "/");
    up(CF_APP_POSIX, "/", "");
    up(CF_APP_POSIX, "a/b", "");
    up(CF_APP_POSIX, "", "");
    up(CF_APP_MACOS, "/a/b\\c", "/a");
    up(CF_APP_WINDOWS, "C:\\a\\b", "C:\\a");
    up(CF_APP_WINDOWS, "C:/a/b/", "C:/a");
    up(CF_APP_WINDOWS, "c:\\a", "c:\\");
    up(CF_APP_WINDOWS, "C:\\", "");
    up(CF_APP_WINDOWS, "C:a", "");
    up(CF_APP_WINDOWS, "\\a", "");
    up(CF_APP_WINDOWS, "\\\\srv\\share\\a\\b", "\\\\srv\\share\\a");
    up(CF_APP_WINDOWS, "\\\\srv\\share\\a", "\\\\srv\\share");
    up(CF_APP_WINDOWS, "\\\\srv\\share", "");
    up(CF_APP_WINDOWS, "\\\\srv\\", "");
    up(CF_APP_WINDOWS, "\\\\srv", "");
    up(CF_APP_WINDOWS, "\\\\\\share", "");
}

#if CF_WITH_INI && !CF_PLATFORM_NONE

#define P CF_SEARCH_DIR "/p"

static const char* const app[]    = {"app.ini", NULL};
static const char* const two[]    = {"app.ini", ".config/app.ini", NULL};
static const char* const nobody[] = {"no-such-marker", NULL};
static cf_error          g_err    = CF_ERROR_INIT;

static cf_config* search(const char* from, const char* const* files,
                         const char* const* roots, unsigned flags) {
    cf_builder* b = cf_build(NULL);

    cf_error_clear(&g_err);
    cf_builder_int(b, "n", 0, 0, 100, 0);
    (void)cf_builder_search_up(b, "project", CF_RANK_USER_FILE, from, files, roots,
                               flags);
    return cf_builder_create(b, &g_err);
}

/* What is found, as the `n` that each file has its own of; 0 for none. */
static void finds(const char* from, const char* const* files, const char* const* roots,
                  long want, const char* what) {
    cf_config* c = search(from, files, roots, CF_OPTIONAL);

    check(c != NULL, what);
    check(cf_get_int(c, "n", -1) == want, what);
    cf_config_free(c);
}

static void refused(const char* from, const char* const* files, int code,
                    const char* says) {
    cf_config* c = search(from, files, NULL, CF_OPTIONAL);

    check(c == NULL && g_err.code == code, says);
    has(g_err.message, says, says);
    cf_config_free(c);
}

static void case_found(void) {
    static const char* const later[] = {"no.ini", "app.ini", NULL};

    finds(P "/c/d", app, NULL, 1, "in the root of the project");
    finds(P "/c/d//", app, NULL, 1, "a slash behind the directory");
    finds(P, app, NULL, 1, "in the directory itself, which is the root");
    finds(P "/a/b", two, NULL, 2, "the nearest directory wins, not the first name");
    finds(P "/a/b", app, NULL, 1, "a name that is not there is passed by");
    finds(P "/c/d", later, NULL, 1, "the second name");
    finds(P "/dir", app, NULL, 1, "a directory of that name is no file");
#if !defined(__wasi__)
    finds(NULL, two, NULL, 2, "from the current directory");
#endif
}

static void case_root(void) {
    static const char* const inner[] = {"b", NULL};

    finds(P "/w/x", app, NULL, 0, "a worktree's .git is a file, and a root");
    finds(P "/a/b", app, inner, 0, "a marker of the program's own");
    finds(P "/a/b", app, nobody, 0, "in no project no parent is read");
    finds(P, app, nobody, 1, "but the directory itself is");
}

static void case_missing(void) {
    cf_config* c = search(P "/w/x", two, NULL, CF_OPTIONAL);
    char       buf[1024];

    check(c != NULL, "missing: created");
    cf_inspect(c, buf, sizeof buf);
    has(buf, "'project' supplied nothing", "missing: told");
    cf_config_free(c);

    c = search(P "/w/x", two, NULL, 0);
    check(c == NULL, "missing and not optional");
    has(g_err.message, "app.ini", "the first name, in the root");
    cf_config_free(c);
}

static void case_named(void) {
    cf_builder* b = cf_build(NULL);
    cf_config*  c;
    char        buf[512];

    cf_builder_int(b, "n", 0, 0, 100, 0);
    check(cf_builder_search_up(b, NULL, CF_RANK_USER_FILE, P "/c", app, NULL, 0),
          "named by its path");
    c = cf_builder_create(b, &g_err);
    cf_explain(c, "n", buf, sizeof buf);
    has(buf, "app.ini", "which explain says");
    cf_config_free(c);
}

static void case_refused(void) {
    static const char* const none[] = {NULL};
    static char              deep[CF_PATH_MAX + 8];
    static char              name[CF_PATH_MAX + 8];
    const char*              names[2];
    cf_builder*              b;

    refused("p/a", app, CF_E_POLICY, "absolute path");
    refused("", app, CF_E_POLICY, "absolute path");
    refused(P "/a/../c", app, CF_E_POLICY, "'..'");
    refused(P "/a/..", app, CF_E_POLICY, "'..'");
    refused(P, none, CF_E_POLICY, "no file to look for");
    refused(P, NULL, CF_E_POLICY, "no file to look for");
    finds(P "/a..b/c", app, NULL, 1, "two dots in a name are a name");

    (void)memset(deep, 'x', sizeof deep - 1u);
    (void)memcpy(deep, P "/", sizeof P);
    refused(deep, app, CF_E_POLICY, "absolute path");
    (void)memset(name, 'y', sizeof name - 1u);
    names[0] = name;
    names[1] = NULL;
    refused(P, names, CF_E_POLICY, "past the limit");

    check(!cf_builder_search_up(NULL, NULL, 0, NULL, app, NULL, 0), "no builder");
    b = cf_build(NULL);
    (void)cf_builder_search_up(b, "x", 0, "rel", app, NULL, 0);
    check(!cf_builder_search_up(b, "x", 0, P, app, NULL, 0), "a failed builder");
    cf_builder_abort(b);
}

/* The path comes first, and a small build's message has room for little more. */
#if CF_MESSAGE_MAX >= 256
#define WRITTEN "written by users other"
#else
#define WRITTEN "cf_search.d"
#endif

#if defined(CF_TEST_POSIX)
static void trusted(unsigned root, unsigned dir, unsigned file, cf_bool ok,
                    const char* what) {
    cf_config* c;

    check(chmod(P, (mode_t)root) == 0 && chmod(P "/a", (mode_t)dir) == 0 &&
              chmod(P "/a/.config", 0755) == 0 &&
              chmod(P "/a/.config/app.ini", (mode_t)file) == 0,
          "modes");
    c = search(P "/a/b", two, NULL, CF_TRUSTED_DIR);
    check((c != NULL) == (ok != CF_FALSE), what);
    if (ok) {
        check(cf_get_int(c, "n", -1) == 2, what);
    } else {
        has(g_err.message, WRITTEN, what);
    }
    cf_config_free(c);
}

static void case_trusted(void) {
    trusted(0755, 0755, 0644, CF_TRUE, "nobody else may write");
    trusted(0755, 0755, 0666, CF_FALSE, "a file that all may write");
    trusted(0755, 0777, 0644, CF_FALSE, "a directory on the way");
    trusted(0777, 0755, 0644, CF_FALSE, "the root");
    trusted(0755, 0755, 0644, CF_TRUE, "and again");
}

#if CF_WITH_JSON && CF_WITH_STREAM
/* Read as a stream or not, it is held to the same, and before it is parsed. */
static void case_streamed(void) {
    static const char* const js[] = {"app.json", NULL};
    cf_config*               c;

    check(spill(P "/app.json", "{\"n\": 5}") && chmod(P "/app.json", 0644) == 0,
          "a file of the user's");
    c = search(P "/a/b", js, NULL, CF_TRUSTED_DIR | CF_STREAM);
    check(c != NULL && cf_get_int(c, "n", -1) == 5, g_err.message);
    cf_config_free(c);
    check(spill(P "/app.json", "{\"n\": ") && chmod(P "/app.json", 0666) == 0,
          "one that all may write");
    c = search(P "/a/b", js, NULL, CF_TRUSTED_DIR | CF_STREAM);
    check(c == NULL, "is refused");
    has(g_err.message, WRITTEN, "for who may write it");
    cf_config_free(c);
    (void)remove(P "/app.json");
}
#endif

#if CF_WITH_JSON && CF_WITH_INCLUDE
/* What a trusted file includes is held to the same. */
static void case_included(void) {
    static const char* const js[] = {"app.cfx.json", NULL};
    cf_config*               c;

    check(spill(P "/app.cfx.json", "{\"$include\": \"part.json\"}") &&
              spill(P "/part.json", "{\"n\": 6}") &&
              chmod(P "/app.cfx.json", 0644) == 0 && chmod(P "/part.json", 0644) == 0,
          "two files of the user's");
    c = search(P "/a/b", js, NULL, CF_TRUSTED_DIR);
    check(c != NULL && cf_get_int(c, "n", -1) == 6, g_err.message);
    cf_config_free(c);
    check(chmod(P "/part.json", 0666) == 0, "one that all may write");
    c = search(P "/a/b", js, NULL, CF_TRUSTED_DIR);
    check(c == NULL, "is refused");
    cf_config_free(c);
    c = search(P "/a/b", js, NULL, 0u);
    check(c != NULL, "and read where nobody asks");
    cf_config_free(c);
    (void)remove(P "/app.cfx.json");
    (void)remove(P "/part.json");
}
#endif

/* A file that is put there between the search and the read is held to the same. */
static void case_appears(void) {
    static const char* const late[] = {"late.ini", NULL};
    cf_builder*              b      = cf_build(NULL);
    cf_config*               c;

    cf_error_clear(&g_err);
    cf_builder_int(b, "n", 0, 0, 100, 0);
    check(cf_builder_search_up(b, "project", CF_RANK_USER_FILE, P "/a/b", late, NULL,
                               CF_OPTIONAL | CF_TRUSTED_DIR),
          "none is there");
    check(spill(P "/late.ini", "n = 9\n") && chmod(P "/late.ini", 0666) == 0,
          "and then one is");
    c = cf_builder_create(b, &g_err);
    check(c == NULL, "that all may write");
    has(g_err.message, WRITTEN, "and it says so");
    cf_config_free(c);
    (void)remove(P "/late.ini");
}
#else
static void case_trusted(void) {
    cf_config* c = search(P, app, NULL, CF_TRUSTED_DIR);

    check((c != NULL) == (cf_platform_has_trusted_dir() != CF_FALSE),
          "refused where the platform cannot say");
    cf_config_free(c);
}
#endif

#endif /* CF_WITH_INI && !CF_PLATFORM_NONE */

#endif /* CF_WITH_SEARCH */

int main(void) {
#if CF_WITH_SEARCH
    case_paths();
#if CF_WITH_INI && !CF_PLATFORM_NONE
    case_found();
    case_root();
    case_missing();
    case_named();
    case_refused();
    case_trusted();
#if defined(CF_TEST_POSIX)
    case_appears();
#if CF_WITH_JSON && CF_WITH_INCLUDE
    case_included();
#endif
#if CF_WITH_JSON && CF_WITH_STREAM
    case_streamed();
#endif
#endif
#endif
#else
    printf("skipped: a build without CF_WITH_SEARCH\n");
#endif
    return cf_test_done();
}
