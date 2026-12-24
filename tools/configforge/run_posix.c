/*
 * run_posix.c - finds configforge-<command> and replaces this program
 * with it.
 *
 * Beside this program first, then on the PATH. When argv[0] has no `/`
 * the shell found this program on the PATH, and the same search finds
 * its siblings installed beside it. The current directory is searched
 * only where the PATH names it: an empty entry is skipped.
 *
 * The PATH is searched here rather than by execvp, which answers
 * EACCES for a command that is not there when one directory it passed
 * could not be read (a mounted foreign file system does), and "not a
 * command" and "cannot run it" would then be told apart by luck.
 */

/* Before any header: glibc hides execv, access and realpath in strict C89. */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1 /* realpath with room of its own */
#endif
#define _XOPEN_SOURCE 700 /* NOLINT(bugprone-reserved-identifier) */

#include "configforge/cf_platform.h"

#if CF_PLATFORM_POSIX

#include "front.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int out_of_memory(void) {
    fputs("configforge: out of memory\n", stderr);
    return 2;
}

/* A file that may be executed, and is not a directory. */
static int runnable(const char* path) {
    struct stat st;
    if (access(path, X_OK) != 0) {
        return 0;
    }
    if (stat(path, &st) != 0) {
        return 0;
    }
    return S_ISDIR(st.st_mode) ? 0 : 1;
}

/* `<dir>/<program>` in `path`, which holds `cap` bytes, for the `n` bytes
   of `dir`: 1 when it fits, which it does by the size the caller gave it. */
static int join(char* path, size_t cap, const char* dir, size_t n, const char* program,
                size_t plen) {
    if (n >= cap || cap - n < plen + 2) {
        return 0;
    }
    memcpy(path, dir, n);
    path[n] = '/';
    memcpy(path + n + 1, program, plen + 1);
    return 1;
}

static const char* g_self = "";

void front_self(const char* argv0) {
    g_self = argv0;
}

/* The places a program may be in: beside this one, then each directory of the PATH.
   Where the next one is looked for. */
typedef struct search {
    const char* path; /* the PATH's, what is left of it */
    int         beside;
    char*       at; /* the candidate, `cap` bytes */
    size_t      cap;
} search;

static int search_start(search* s, const char* program) {
    const char* env = getenv("PATH");

    s->path   = (env != NULL) ? env : "/usr/bin:/bin";
    s->beside = 1;
    /* Room for the longest directory the PATH or argv[0] can name. */
    s->cap = strlen(s->path) + strlen(g_self) + strlen(program) + 3u;
    s->at  = (char*)malloc(s->cap);
    return (s->at != NULL) ? 1 : 0;
}

/* The next file that may be run, in s->at: 1, or 0 when there is none. */
static int search_next(search* s, const char* program) {
    const size_t plen  = strlen(program);
    const char*  slash = strrchr(g_self, '/');

    if (s->beside) {
        s->beside = 0;
        if (slash != NULL &&
            join(s->at, s->cap, g_self, (size_t)(slash - g_self), program, plen) &&
            runnable(s->at)) {
            return 1;
        }
    }
    while (*s->path != '\0') {
        const char*  dir = s->path;
        const size_t n   = strcspn(dir, ":");

        s->path = dir + n + ((dir[n] == ':') ? 1 : 0);
        if (n > 0 && join(s->at, s->cap, dir, n, program, plen) && runnable(s->at)) {
            return 1;
        }
    }
    return 0;
}

int front_has(const char* program) {
    search s;
    int    found;

    if (!search_start(&s, program)) {
        return 0;
    }
    found = search_next(&s, program);
    free(s.at);
    return found;
}

int front_run(const char* program, char** saved, int n, int first, int argc,
              char** argv) {
    const size_t plen = strlen(program);
    search       s;
    char**       args;
    char*        name;
    int          failed = 0;
    int          at     = 0;
    int          i;

    /* program, the saved ones, argv[first] to argv[argc - 1], NULL. */
    args = (char**)malloc(((size_t)argc + (size_t)n + 2u) * sizeof *args);
    name = (char*)malloc(plen + 1);
    if (args == NULL || name == NULL || !search_start(&s, program)) {
        free((void*)args);
        free(name);
        return out_of_memory();
    }
    memcpy(name, program, plen + 1);
    args[at++] = name;
    for (i = 0; i < n; i++) {
        args[at++] = saved[i];
    }
    for (i = first; i < argc; i++) {
        args[at++] = argv[i];
    }
    args[at] = NULL;

    while (search_next(&s, program)) {
        /* The name was checked against D-99's rule; the directory is the
           program's own location or comes from the PATH, as in git. */
        execv(s.at, args); /* NOLINT(clang-analyzer-optin.taint.GenericTaint) */
        failed = 1;
    }

    /* Here only when nothing was run. */
    if (failed) {
        fprintf(stderr, "configforge: cannot run %s\n", program);
    } else {
        fprintf(stderr, "configforge: '%s' is not a configforge command ",
                program + 12);
        fprintf(stderr, "(no %s beside this program or on the PATH); ", program);
        fputs("configforge help lists them\n", stderr);
    }
    free((void*)args);
    free(name);
    free(s.at);
    return 2;
}

/* ------------------------------------------------------------------ *
 * The file of aliases
 * ------------------------------------------------------------------ */

/* Below the directory a program of the library finds the user's configuration in
   (D-52): $XDG_CONFIG_HOME or ~/.config, and on macOS ~/Library/Application
   Support. A relative one is not used: it would be of the directory the program
   runs in. malloc'd, with `more` bytes after it to use; NULL when there is none. */
static char* alias_path(size_t more) {
    static const char file[] = "/configforge/aliases";
    const char*       home   = getenv("HOME");
    const char*       below  = "";
    const char*       dir;
    char*             path;
    size_t            n;
    size_t            nb;

#if defined(__APPLE__)
    dir   = home;
    below = "/Library/Application Support";
#else
    dir = getenv("XDG_CONFIG_HOME");
    if (dir == NULL || dir[0] != '/') {
        dir   = home;
        below = "/.config";
    }
#endif
    if (dir == NULL || dir[0] != '/') {
        return NULL;
    }
    n    = strlen(dir);
    nb   = strlen(below);
    path = (char*)malloc(n + nb + sizeof file + more);
    if (path != NULL) {
        memcpy(path, dir, n);
        memcpy(path + n, below, nb);
        memcpy(path + n + nb, file, sizeof file);
    }
    return path;
}

FILE* front_alias_open(int* none) {
    char* path = alias_path(0);
    FILE* f    = (path != NULL) ? fopen(path, "rb") : NULL;

    *none =
        (f == NULL && (path == NULL || errno == ENOENT || errno == ENOTDIR)) ? 1 : 0;

    free(path);
    return f;
}

/* The directories above the file at `path`, those that are not there. */
static void make_dirs(char* path) {
    char* p;

    for (p = path + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            (void)mkdir(path, 0700); /* what is there already is no error */
            *p = '/';
        }
    }
}

/* The file at `path` past every link, malloc'd, or NULL when it is not there; one that
   a link names, which is not there yet, is made, and where it cannot be, `*lost`: the
   link is not to be written over. */
static char* alias_real(const char* path, int* lost) {
    struct stat st;
    char*       real = realpath(path, NULL);

    *lost = 0;

    if (real == NULL && lstat(path, &st) == 0 && S_ISLNK(st.st_mode)) {
        const int fd = open(path, O_WRONLY | O_CREAT, 0600);

        if (fd >= 0) {
            (void)close(fd);
            real = realpath(path, NULL);
        }
        *lost = (real == NULL) ? 1 : 0;
    }
    return real;
}

/* The file at `made`, new, with the permissions and the owner of the one at `real`; of
   none, the user's alone, for an argument may be a secret. A group that cannot be kept
   is not given to another. */
static FILE* alias_new(const char* made, const char* real) {
    struct stat st;
    const int   was  = (stat(real, &st) == 0) ? 1 : 0;
    mode_t      mode = (was != 0) ? (st.st_mode & 0777) : 0600;
    FILE*       f    = NULL;
    int         fd;

    (void)remove(made); /* what an earlier run that was stopped left */
    fd = open(made, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd >= 0) {
        if (was != 0 && fchown(fd, st.st_uid, st.st_gid) != 0 &&
            fchown(fd, (uid_t)-1, st.st_gid) != 0) {
            mode &= (mode_t)~070;
        }
        f = (fchmod(fd, mode) == 0) ? fdopen(fd, "wb") : NULL;
        if (f == NULL) {
            (void)close(fd);
            (void)remove(made);
        }
    }
    return f;
}

int front_alias_write(const char* text, size_t n) {
    static const char suffix[] = ".new";
    char*             path     = alias_path(0);
    char*             real     = NULL;
    char*             made     = NULL;
    FILE*             f        = NULL;
    int               ok       = 0;
    int               lost     = 0;
    size_t            to;

    if (path == NULL) {
        fputs("configforge: neither HOME nor XDG_CONFIG_HOME says where aliases are "
              "kept\n",
              stderr);
        return 0;
    }
    make_dirs(path);
    /* A link to the file, as those who keep their dot files in one place have it,
       stays one. */
    real = alias_real(path, &lost);
    if (real == NULL) {
        real = path;
        path = NULL;
    }
    to   = strlen(real);
    made = (lost == 0) ? (char*)malloc(to + sizeof suffix) : NULL;
    if (made != NULL) {
        memcpy(made, real, to);
        memcpy(made + to, suffix, sizeof suffix);
        f = alias_new(made, real);
    }
    if (f != NULL) {
        ok = (fwrite(text, 1u, n, f) == n) ? 1 : 0;
        ok = (fclose(f) == 0 && ok && rename(made, real) == 0) ? 1 : 0;
        if (!ok) {
            (void)remove(made);
        }
    }
    if (!ok) {
        fprintf(stderr, "configforge: cannot write %s\n", real);
    }
    free(made);
    free(real);
    free(path);
    return ok;
}

#else

typedef int front_run_posix_unused;

#endif /* CF_PLATFORM_POSIX */
