/*
 * test_share.c - a configuration's image shared with a child process
 * (Y-13-m, D-195).
 *
 * (a) the parent shares its configuration's image and a child it starts
 * maps the handle and reads the parent's keys through the source; (b) on
 * Linux and FreeBSD a memfd without seals is refused; (c) a writable
 * descriptor is refused; (d) flags other than 0 are refused; (e) on a
 * platform with none of this, and in a build without CF_WITH_IMAGE_SHARE,
 * the create refuses and says what to do instead.
 *
 * The child is a fork on POSIX. On Windows the test starts itself with
 * "child <handle>" and passes the handle in PROC_THREAD_ATTRIBUTE_HANDLE_LIST.
 */

/* fork, waitpid and mmap are POSIX; syscall, for (b), is in glibc's
   default feature set. Not _GNU_SOURCE: it turns on glibc's C23 names,
   and glibc 2.43 makes strstr a _Generic macro there, which -pedantic
   in C89 refuses inside cf_test.h. The memfd is made through syscall,
   as the library makes it (posix.c), so no GNU declaration is needed. */
#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200112L /* NOLINT(bugprone-reserved-identifier) */
#define _DEFAULT_SOURCE 1       /* NOLINT(bugprone-reserved-identifier) */
#endif

#include <configforge/configforge.h>
#include <configforge/cf_image.h>
#include <configforge/cf_image_share.h>
#include <configforge/cf_platform_file.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

/* CF_PLATFORM_NONE is 0 or 1 (cf_platform_file.h), and 1 only when the
   build asked for no operating system. */
#if CF_WITH_IMAGE_SHARE && CF_WITH_IMAGE &&                                            \
    !(defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE) && !defined(__wasi__)
#define SHARE_TEST 1
#else
#define SHARE_TEST 0
#endif

#if SHARE_TEST
#include "cf_oom.h"
#if defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/syscall.h>
#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001u
#endif
#ifndef MFD_ALLOW_SEALING
#define MFD_ALLOW_SEALING 0x0002u
#endif
#endif
#endif
#endif

/* The definitions both processes are built with: the image does not carry
   them. */
static cf_builder* defined_builder(void) {
    cf_builder* b = cf_build(NULL);

    cf_builder_int(b, "a.b", 0, 0, 1000, 0);
    cf_builder_text(b, "a.c", "", 0);
    return b;
}

#if SHARE_TEST

static cf_config* parent_config(void) {
    static const char text[] = "[a]\nb = 7\nc = \"from the parent\"\n";
    cf_error          err    = CF_ERROR_INIT;
    cf_builder*       b      = defined_builder();
    cf_config*        c;

    cf_builder_document(b, "parent.toml", CF_RANK_USER_FILE, text, sizeof text - 1u,
                        "toml", 0);
    c = cf_builder_create(b, &err);
    if (c == NULL) {
        printf("  %s\n", err.message);
    }
    cf_error_clear(&err);
    return c;
}

/* The child's part: map the handle, read the keys through the source. 0
   when both are the parent's. */
static int child_reads(long handle) {
    cf_image_share s   = CF_IMAGE_SHARE_INIT;
    cf_error       err = CF_ERROR_INIT;
    union {
        cf_i64 align;
        char   b[1024];
    } state;
    cf_source   src;
    cf_builder* b;
    cf_config*  c;
    int         rc = 1;

    if (!cf_image_share_map(&s, handle, &err)) {
        printf("child: %s\n", err.message);
        cf_error_clear(&err);
        return 2;
    }
    b = defined_builder();
    if (cf_source_image_state_size() > sizeof state.b ||
        !cf_image_share_source(&src, "shared", CF_RANK_SYS_FILE, &s, state.b,
                               sizeof state.b)) {
        printf("child: no source over the share\n");
        rc = 4;
    } else {
        (void)cf_builder_source(b, &src);
    }
    /* cf_builder_create takes the builder whether or not it succeeds. */
    c = cf_builder_create(b, &err);
    if (c != NULL) {
        const char* t = cf_get_text(c, "a.c", "");

        if (rc == 1) {
            rc = (cf_get_int(c, "a.b", 0) == 7 && strcmp(t, "from the parent") == 0)
                     ? 0
                     : 3;
        }
        cf_config_free(c);
    } else {
        printf("child: %s\n", err.message);
    }
    cf_error_clear(&err);
    cf_image_share_close(&s);
    return rc;
}

#if defined(_WIN32)

static int run_child(long handle) {
    static wchar_t               cmd[600];
    wchar_t                      self[512];
    STARTUPINFOEXW               si;
    PROCESS_INFORMATION          pi;
    SIZE_T                       size = 0;
    LPPROC_THREAD_ATTRIBUTE_LIST list;
    HANDLE                       h    = (HANDLE)(INT_PTR)handle;
    DWORD                        code = 1;

    if (GetModuleFileNameW(NULL, self, 512) == 0) {
        return 1;
    }
    swprintf(cmd, 600, L"\"%ls\" child %ld", self, handle);
    (void)InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    list = (LPPROC_THREAD_ATTRIBUTE_LIST)malloc(size);
    if (list == NULL || !InitializeProcThreadAttributeList(list, 1, 0, &size) ||
        !UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &h,
                                   sizeof h, NULL, NULL)) {
        free(list);
        return 1;
    }
    memset(&si, 0, sizeof si);
    si.StartupInfo.cb  = sizeof si;
    si.lpAttributeList = list;
    if (!CreateProcessW(NULL, cmd, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT, NULL,
                        NULL, &si.StartupInfo, &pi)) {
        DeleteProcThreadAttributeList(list);
        free(list);
        return 1;
    }
    (void)WaitForSingleObject(pi.hProcess, INFINITE);
    (void)GetExitCodeProcess(pi.hProcess, &code);
    (void)CloseHandle(pi.hThread);
    (void)CloseHandle(pi.hProcess);
    DeleteProcThreadAttributeList(list);
    free(list);
    return (int)code;
}

#else

static int run_child(long handle) {
    int   status = 0;
    pid_t pid    = fork();

    if (pid == 0) {
        _exit(child_reads(handle));
    }
    if (pid < 0 || waitpid(pid, &status, 0) != pid || !WIFEXITED(status)) {
        return 1;
    }
    return WEXITSTATUS(status);
}

#endif

static void test_child_reads_the_parent(void) {
    cf_image_share s   = CF_IMAGE_SHARE_INIT;
    cf_error       err = CF_ERROR_INIT;
    cf_config*     c   = parent_config();

    check(c != NULL, "the parent's configuration builds");
    if (c == NULL) {
        return;
    }
    check(cf_image_share_create(c, 0u, &s, &err), "the image is shared");
    if (s.handle == -1L) {
        printf("  %s\n", err.message);
        cf_config_free(c);
        cf_error_clear(&err);
        return;
    }
    check(s.n > 0u && s.base == NULL, "the share says its size and maps nothing yet");
    check(run_child(s.handle) == 0,
          "a child maps the handle and reads the parent's keys");
    cf_image_share_close(&s);
    check(s.handle == -1L && s.base == NULL, "closed");
    cf_config_free(c);
    cf_error_clear(&err);
}

/* The allocation sweep (K-9b): the image's buffer comes from the
   configuration's allocator, which refuses the nth block. */
static int try_share(void* ctx, const cf_allocator* a, cf_u64* digest, cf_error* err) {
    static const char text[] = "[a]\nb = 7\nc = \"from the parent\"\n";
    cf_image_share    s      = CF_IMAGE_SHARE_INIT;
    cf_builder*       b;
    cf_config*        c;
    cf_bool           ok;

    (void)ctx;
    cf_oom_pause(a);
    b = cf_build(a);
    cf_builder_int(b, "a.b", 0, 0, 1000, 0);
    cf_builder_text(b, "a.c", "", 0);
    cf_builder_document(b, "parent.toml", CF_RANK_USER_FILE, text, sizeof text - 1u,
                        "toml", 0);
    c = cf_builder_create(b, err);
    cf_oom_resume(a);
    if (c == NULL) {
        return CF_OOM_BAD;
    }
    ok = cf_image_share_create(c, 0u, &s, err);
    if (ok) {
        *digest = (cf_u64)s.n;
        cf_image_share_close(&s);
    }
    cf_config_free(c); /* releases only */
    return ok ? CF_OOM_DONE : CF_OOM_FAILED;
}

static void test_sweep(void) {
    (void)cf_oom_sweep("cf_image_share_create", try_share, NULL);
}

static void test_flags(void) {
    cf_image_share s   = CF_IMAGE_SHARE_INIT;
    cf_error       err = CF_ERROR_INIT;
    cf_config*     c   = parent_config();

    check(!cf_image_share_create(c, 1u, &s, &err) && err.code == CF_E_CAPABILITY,
          "flags 1 is refused");
    has(err.message, "unknown flags 0x1", "and named");
    check(s.handle == -1L, "and nothing is written");
    cf_config_free(c);
    cf_error_clear(&err);
}

#if !defined(_WIN32)

/* (b) and (c): what the child is given and must refuse. */
static void refused(int fd, const char* says, const char* what) {
    cf_image_share s   = CF_IMAGE_SHARE_INIT;
    cf_error       err = CF_ERROR_INIT;

    check(!cf_image_share_map(&s, (long)fd, &err), what);
    has(err.message, says, what);
    check(s.base == NULL && s.handle == -1L, "nothing mapped");
    cf_error_clear(&err);
}

static void test_refusals(void) {
    char        path[] = "cf_share_writable.bin";
    static char page[4096];
    int         fd;
#if defined(__linux__) || defined(__FreeBSD__)
    const char* writable = "is not a sealed image";
#else
    const char* writable = "it can be written";
#endif

#if (defined(__linux__) && defined(SYS_memfd_create)) ||                               \
    (defined(__FreeBSD__) && defined(MFD_ALLOW_SEALING))
    /* (b) a memfd made here, written and not sealed */
#if defined(__linux__)
    fd = (int)syscall(SYS_memfd_create, "unsealed", MFD_CLOEXEC | MFD_ALLOW_SEALING);
#else
    fd = memfd_create("unsealed", MFD_CLOEXEC | MFD_ALLOW_SEALING);
#endif
    check(fd >= 0, "a memfd for the test");
    if (fd >= 0) {
        memset(page, 'x', sizeof page);
        check(write(fd, page, sizeof page) == (ssize_t)sizeof page, "written");
        refused(fd, "is not a sealed image", "a memfd without seals is refused");
        (void)close(fd);
    }
#endif
    /* (c) a file the test opens for writing */
    fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
    check(fd >= 0, "a writable file for the test");
    if (fd >= 0) {
        memset(page, 'y', sizeof page);
        check(write(fd, page, sizeof page) == (ssize_t)sizeof page, "written");
        refused(fd, writable, "a writable descriptor is refused");
        (void)close(fd);
        (void)remove(path);
    }
    refused(-1, "not a descriptor", "a negative handle is refused");
}

#else

/* (c) on Windows: a section handle that can write. */
static void test_refusals(void) {
    cf_image_share s   = CF_IMAGE_SHARE_INIT;
    cf_error       err = CF_ERROR_INIT;
    HANDLE         h =
        CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, NULL);

    check(h != NULL, "a writable section for the test");
    if (h != NULL) {
        check(!cf_image_share_map(&s, (long)(INT_PTR)h, &err),
              "a writable handle is refused");
        has(err.message, "it can be written", "and says why");
        (void)CloseHandle(h);
    }
    cf_error_clear(&err);
}

#endif

int main(int argc, char** argv) {
    if (argc == 3 && strcmp(argv[1], "child") == 0) {
        return child_reads(strtol(argv[2], NULL, 10));
    }
    test_child_reads_the_parent();
    test_flags();
    test_refusals();
    test_sweep();
    return cf_test_done();
}

#else /* !SHARE_TEST */

/* (e): no sharing in this build or on this platform, said so. */
int main(void) {
    cf_image_share s   = CF_IMAGE_SHARE_INIT;
    cf_error       err = CF_ERROR_INIT;
    cf_builder*    b   = defined_builder();
    cf_config*     c   = cf_builder_create(b, &err);

    check(!cf_image_share_create(c, 0u, &s, &err) && err.code == CF_E_CAPABILITY,
          "the create refuses");
#if !CF_WITH_IMAGE_SHARE
    has(err.message, "CF_WITH_IMAGE_SHARE", "and names the option");
#elif !CF_WITH_IMAGE
    has(err.message, "CF_WITH_IMAGE", "and names the option it needs");
#else
    has(err.message, "write it to a private file",
        "and gives the private file's recipe");
#endif
    cf_config_free(c);
    cf_error_clear(&err);
    printf("skipped: no image share\n");
    return cf_test_done();
}

#endif /* SHARE_TEST */
