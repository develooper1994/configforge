/*
 * search.c - a program's file looked for from a directory up to the root of
 * the project it is in (D-298). C89.
 *
 * What a directory's path is above it is a function of the text and the
 * platform alone, cfi_path_up, so that every platform's paths are tested on
 * every host. The search asks the platform layer three things: the current
 * directory, whether a path is there, and - when the program asks - who may
 * change it.
 */

#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_platform.h"
#include "configforge/cf_platform_file.h"
#include "configforge/cf_port.h"
#include "configforge/cf_source.h"

#include <string.h>

#if CF_WITH_SEARCH

#if CF_PLATFORM_WIN32
#define SEARCH_PLATFORM CF_APP_WINDOWS
#define SEARCH_SEP '\\'
#else
#define SEARCH_PLATFORM CF_APP_POSIX
#define SEARCH_SEP '/'
#endif

static cf_bool search_sep(cf_app_platform platform, char c) {
    return ((c == '/') || ((platform == CF_APP_WINDOWS) && (c == '\\'))) ? CF_TRUE
                                                                         : CF_FALSE;
}

/* The end of one name of a path, from `at`. */
static size_t search_name(cf_app_platform platform, const char* path, size_t at) {
    while ((path[at] != '\0') && !search_sep(platform, path[at])) {
        ++at;
    }
    return at;
}

/* How much of `path` no parent is above: "/", "C:\", "\\server\share"; 0 for a
   path that is not absolute. */
static size_t search_top(cf_app_platform platform, const char* path) {
    size_t server;
    size_t share;

    if (platform != CF_APP_WINDOWS) {
        return (path[0] == '/') ? 1u : 0u;
    }
    if ((((path[0] >= 'A') && (path[0] <= 'Z')) ||
         ((path[0] >= 'a') && (path[0] <= 'z'))) &&
        (path[1] == ':') && search_sep(platform, path[2])) {
        return 3;
    }
    if (!search_sep(platform, path[0]) || !search_sep(platform, path[1])) {
        return 0;
    }
    server = search_name(platform, path, 2);
    if ((server == 2u) || (path[server] == '\0')) {
        return 0;
    }
    share = search_name(platform, path, server + 1u);
    return (share == (server + 1u)) ? 0u : share;
}

size_t cfi_path_up(cf_app_platform platform, const char* path, size_t n) {
    const size_t top = search_top(platform, path);

    if ((top == 0u) || (n <= top)) {
        return 0;
    }
    while ((n > top) && search_sep(platform, path[n - 1u])) {
        --n;
    }
    while ((n > top) && !search_sep(platform, path[n - 1u])) {
        --n;
    }
    while ((n > top) && search_sep(platform, path[n - 1u])) {
        --n;
    }
    return n;
}

/* A `..` in a path: what is above it is then not in its text. */
static cf_bool search_climbs(const char* path) {
    size_t at = 0;

    while (path[at] != '\0') {
        const size_t end = search_name(SEARCH_PLATFORM, path, at);

        if (((end - at) == 2u) && (path[at] == '.') && (path[at + 1u] == '.')) {
            return CF_TRUE;
        }
        at = (path[end] == '\0') ? end : (end + 1u);
    }
    return CF_FALSE;
}

/* `name` in the directory dir[0..n), in `buf`. */
static cf_bool search_join(char* buf, const char* dir, size_t n, const char* name) {
    const size_t len = strlen(name);

    (void)memcpy(buf, dir, n);
    if (!search_sep(SEARCH_PLATFORM, buf[n - 1u])) {
        buf[n] = SEARCH_SEP;
        ++n;
    }
    if ((n + len) >= (size_t)CF_PATH_MAX) {
        return CF_FALSE;
    }
    (void)memcpy(buf + n, name, len + 1u);
    return CF_TRUE;
}

/* The first of `names` that is in the directory dir[0..n): its place in the
   list, the list's length for none. A name too long for a path is not there. */
static size_t search_in(char* buf, const char* dir, size_t n, const char* const* names,
                        cf_bool dirs) {
    size_t i;

    for (i = 0; names[i] != NULL; ++i) {
        if (search_join(buf, dir, n, names[i]) != CF_FALSE) {
            const int kind = cf_platform_path_kind(buf);

            if ((kind == CF_PATH_OTHER) || (dirs && (kind == CF_PATH_DIR))) {
                break;
            }
        }
    }
    return i;
}

/* The directory to begin with, in `buf`: its length, 0 for a refusal. */
static size_t search_from(const char* from, char* buf, cf_error* err) {
    size_t n;

    if (from == NULL) {
        if (!cf_platform_cwd(buf, CF_PATH_MAX)) {
            (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                               "cf_builder_search_up: the current directory is not "
                               "known; name one to search from");
            return 0;
        }
    } else {
        n = strlen(from);
        if ((search_top(SEARCH_PLATFORM, from) == 0u) || search_climbs(from) ||
            (n >= (size_t)CF_PATH_MAX)) {
            (void)cf_error_set(err, CF_E_POLICY, NULL, from,
                               "cf_builder_search_up: a search begins at an absolute "
                               "path with no '..' in it");
            return 0;
        }
        (void)memcpy(buf, from, n + 1u);
    }
    n = strlen(buf);
    while ((n > search_top(SEARCH_PLATFORM, buf)) &&
           search_sep(SEARCH_PLATFORM, buf[n - 1u])) {
        --n;
    }
    return n;
}

/* The directory above the root: the root's own entry there and everything from it down
   to the file is held to the rules of a drop-in directory (D-83) when it is read. */
static cf_bool search_trusted(cf_arena* ar, const char* path, size_t root,
                              const char** above, cf_error* err) {
    size_t n = cfi_path_up(SEARCH_PLATFORM, path, root);

    if (!cf_platform_has_trusted_dir()) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                            "'%s': this platform cannot say who may write to a "
                            "directory, which CF_TRUSTED_DIR asks",
                            path);
    }
    if (n == 0u) {
        n = root;
    }
    *above = cf_arena_dup(ar, path, n);
    if (*above == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, path, "no memory for '%s'", path);
    }
    return CF_TRUE;
}

cf_bool cfi_search_up(cf_arena* ar, const char* from, const char* const* files,
                      const char* const* roots, unsigned flags, char* buf,
                      const char** above, cf_error* err) {
    static const char* const git[] = {".git", NULL};
    const char*              dir; /* where it begins; each parent is a start of it */
    size_t                   start;
    size_t                   n;
    size_t                   found = 0; /* the directory with the file, its length */
    size_t                   which = 0;

    *above = NULL;
    if ((files == NULL) || (files[0] == NULL)) {
        return cf_error_set(err, CF_E_POLICY, NULL, NULL,
                            "cf_builder_search_up: no file to look for");
    }
    if (roots == NULL) {
        roots = git;
    }
    start = search_from(from, buf, err);
    if (start == 0u) {
        return CF_FALSE;
    }
    dir = cf_arena_dup(ar, buf, start);
    if (dir == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL,
                            "cf_builder_search_up: no memory for a path");
    }
    n = start;
    while (n != 0u) {
        if (found == 0u) {
            const size_t i = search_in(buf, dir, n, files, CF_FALSE);

            if (files[i] != NULL) {
                found = n;
                which = i;
            }
        }
        if (roots[search_in(buf, dir, n, roots, CF_TRUE)] != NULL) {
            break;
        }
        n = cfi_path_up(SEARCH_PLATFORM, dir, n);
    }
    if (n == 0u) {
        /* In no project: nobody said how far up a file is the program's. */
        n = start;
        if (found != start) {
            found = 0;
            which = 0;
        }
    }
    if (!search_join(buf, dir, (found != 0u) ? found : n, files[which])) {
        return cf_error_set(err, CF_E_POLICY, NULL, files[which],
                            "cf_builder_search_up: a path past the limit, to '%s'",
                            files[which]);
    }
    if ((flags & (unsigned)CF_TRUSTED_DIR) != 0u) {
        return search_trusted(ar, buf, n, above, err);
    }
    return CF_TRUE;
}

#else /* !CF_WITH_SEARCH */

size_t cfi_path_up(cf_app_platform platform, const char* path, size_t n) {
    (void)platform;
    (void)path;
    (void)n;
    return 0;
}

cf_bool cfi_search_up(cf_arena* ar, const char* from, const char* const* files,
                      const char* const* roots, unsigned flags, char* buf,
                      const char** above, cf_error* err) {
    (void)ar;
    (void)from;
    (void)files;
    (void)roots;
    (void)flags;
    (void)buf;
    *above = NULL;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                        "cf_builder_search_up: this build was compiled without "
                        "CF_WITH_SEARCH");
}

#endif /* CF_WITH_SEARCH */
