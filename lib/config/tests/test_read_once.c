/*
 * test_read_once.c - a file is opened once for one reading (P-19).
 *
 * What a second opening would lose is a named pipe's: its writer has written once, and
 * nothing comes the second time. And the ways by which a plain file is read whole or is
 * not: it grows, it is replaced, it is empty, it says it has no size.
 */

#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L /* mkfifo, fork, utimensat */
#endif

#include <configforge/cf_platform.h>
#include <configforge/cf_platform_file.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

#define FIXTURE "cf_once.json"

static cf_arena* arena(void) {
    cf_arena* ar = cf_arena_new(NULL, 0);

    if (ar == NULL) {
        exit(1);
    }
    return ar;
}

static void is_text(const cf_blob* b, const char* want, const char* what) {
    check((b->n == strlen(want)) && (memcmp(b->p, want, b->n) == 0) &&
              (b->p[b->n] == '\0'),
          what);
}

static unsigned moved;

static void grow(void* user) {
    (void)user;
    ++moved;
    if (moved == 1u) {
        (void)spill(FIXTURE, "{\"a\":12345}");
    }
}

static void shrink(void* user) {
    (void)user;
    ++moved;
    if (moved == 1u) {
        (void)spill(FIXTURE, "{}");
    }
}

static void fill(void* user) {
    (void)user;
    ++moved;
    if (moved == 1u) {
        (void)spill(FIXTURE, "[1]");
    }
}

static void empty(void* user) {
    (void)user;
    ++moved;
    if (moved == 1u) {
        (void)spill(FIXTURE, "");
    }
}

static void moving(const char* first, void (*move)(void*), const char* then,
                   const char* what) {
    cf_arena* ar  = arena();
    cf_error  err = CF_ERROR_INIT;
    cf_blob   b;

    (void)memset(&b, 0, sizeof b);
    moved = 0;
    (void)spill(FIXTURE, first);
    check(cf_file_read_stable(&b, ar, FIXTURE, 3u, move, NULL, &err), what);
    is_text(&b, then, what);
#if CF_PLATFORM_NONE
    check(moved == 1u, "a platform that says nothing of a file reads it once");
#else
    check(moved == 2u, "it was read twice, and no more");
#endif
    cf_arena_free(ar);
}

static void plain(const char* text, const char* what) {
    cf_arena* ar  = arena();
    cf_error  err = CF_ERROR_INIT;
    cf_blob   b;

    (void)memset(&b, 0, sizeof b);
    (void)spill(FIXTURE, text);
    check(cf_blob_file(&b, ar, FIXTURE, &err), what);
    is_text(&b, text, what);
    (void)memset(&b, 0, sizeof b);
    check(cf_file_read_stable(&b, ar, FIXTURE, 1u, NULL, NULL, &err), what);
    is_text(&b, text, what);
    cf_arena_free(ar);
}

static void refused(const char* path, const char* message) {
    cf_arena* ar  = arena();
    cf_error  err = CF_ERROR_INIT;
    cf_blob   b;

    check(!cf_blob_file(&b, ar, path, &err) && (err.code == CF_E_SOURCE), message);
    has(err.message, message, "says so");
    cf_error_clear(&err);
    check(!cf_file_read_stable(&b, ar, path, 1u, NULL, NULL, &err) &&
              (err.code == CF_E_SOURCE),
          message);
    has(err.message, message, "says so");
    cf_arena_free(ar);
}

#if CF_PLATFORM_POSIX && !defined(__wasi__)

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* A pipe that was made long ago, and a writer that writes once. */
static void piped(cf_bool stable) {
    static const char pipe_name[] = "cf_once.pipe";
    static const char text[]      = "{\"a\": 7}\n";
    struct timespec   old[2];
    cf_arena*         ar  = arena();
    cf_error          err = CF_ERROR_INIT;
    cf_blob           b;
    pid_t             writer;
    int               status = 0;

    (void)memset(&b, 0, sizeof b);
    (void)unlink(pipe_name);
    if (mkfifo(pipe_name, 0600) != 0) {
        printf("no named pipes here\n");
        cf_arena_free(ar);
        return;
    }
    (void)memset(old, 0, sizeof old);
    old[0].tv_sec = 1000;
    old[1].tv_sec = 1000;
    check(utimensat(AT_FDCWD, pipe_name, old, 0) == 0, "the pipe is old");
    writer = fork();
    if (writer == 0) {
        const int fd = open(pipe_name, O_WRONLY);
        _exit(((fd >= 0) &&
               (write(fd, text, sizeof text - 1u) == (ssize_t)(sizeof text - 1u)) &&
               (close(fd) == 0))
                  ? 0
                  : 1);
    }
    check(writer > 0, "a writer");
    (void)alarm(20); /* a second opening waits for a writer that never comes */
    check(stable ? cf_file_read_stable(&b, ar, pipe_name, 0u, NULL, NULL, &err)
                 : cf_blob_file(&b, ar, pipe_name, &err),
          "a named pipe is read");
    (void)alarm(0);
    is_text(&b, text, "with all that was written");
    check((waitpid(writer, &status, 0) == writer) && WIFEXITED(status) &&
              (WEXITSTATUS(status) == 0),
          "and the writer lost nothing");
    (void)unlink(pipe_name);
    cf_arena_free(ar);
}

static void system_files(void) {
    cf_arena* ar  = arena();
    cf_error  err = CF_ERROR_INIT;
    cf_blob   b;
    FILE*     f = fopen("/proc/self/status", "rb");

    if (f != NULL) { /* a file that says it has no size, and has a text */
        (void)fclose(f);
        check(cf_blob_file(&b, ar, "/proc/self/status", &err) && (b.n > 0u),
              "a file of the system");
    }
    check(cf_blob_file(&b, ar, "/dev/null", &err) && (b.n == 0u), "a device");
    cf_arena_free(ar);
    refused(".", "error while reading");
    piped(CF_FALSE);
    piped(CF_TRUE);
}

#endif

static void test_no_room(void) {
    static char fixed[256];
    static char large[4096];
    cf_arena*   ar  = cf_arena_fixed(fixed, sizeof fixed);
    cf_error    err = CF_ERROR_INIT;
    cf_blob     b;

    (void)memset(large, ' ', sizeof large - 1u);
    (void)spill(FIXTURE, large);
    check((ar != NULL) && !cf_blob_file(&b, ar, FIXTURE, &err) &&
              (err.code == CF_E_MEMORY),
          "a file that the arena has no room for");
}

int main(void) {
    plain("{}", "a small file");
    plain("", "an empty file");
    moving("{}", grow, "{\"a\":12345}", "a file that grows");
    moving("{\"a\":12345}", shrink, "{}", "a file that is cut");
    moving("", fill, "[1]", "an empty file that is written");
    moving("[1]", empty, "", "a file that is emptied");
    test_no_room();
    refused("no-such-directory/none.json", "cannot open");
#if CF_PLATFORM_POSIX && !defined(__wasi__)
    system_files();
#endif
    (void)remove(FIXTURE);
    return cf_test_done();
}
