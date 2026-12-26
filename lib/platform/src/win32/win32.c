/*
 * win32.c - the Windows platform.
 *
 * Written without a Windows machine at first, and the first MSVC build
 * found the first bug: _environ declared by hand collided with the
 * CRT's own declaration. It is built and run under MSVC now, and
 * unit.test_lex.utf8 asserts the non-ASCII argument round trip that the
 * wide-argument path exists for.
 *
 * Paths are UTF-8 at the interface (D-15) and UTF-16 to Windows: every
 * one goes through win32_wide and into a "W" function. The "A"
 * functions this file used at first take the active code page, so a
 * configuration under a user name that page cannot spell could not be
 * opened at all.
 *
 * Guarded once at the top, for the reason given in posix.c.
 */

#include "configforge/cf_platform.h"
#include "../file_prim.h"

#if CF_PLATFORM_WIN32

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
/* Before <windows.h>, whose own <winsock.h> would collide with it. */
#include <winsock2.h>
#include <windows.h>
#include <sddl.h>

/* _environ is MSVC's spelling, and it has to come from <stdlib.h>: the
   CRT defines it as a macro over __p__environ(), so declaring it by
   hand produces a second, conflicting declaration of that function. */

const char* cf_platform_name(void) {
    return "win32";
}

cf_bool cf_platform_has_environ(void) {
    return CF_TRUE;
}

cf_bool cf_platform_has_dir_list(void) {
    return CF_TRUE;
}

cf_bool cf_platform_has_wide_args(void) {
    return CF_TRUE;
}

char* const* cf_platform_environ(void) {
    return (char* const*)_environ;
}

/* One wide argument in code page `cp`; NULL when it does not convert or
   there is no room. */
static char* args_narrow(cf_arena* arena, UINT cp, LPCWSTR wide) {
    int   need = WideCharToMultiByte(cp, 0, wide, -1, NULL, 0, NULL, NULL);
    char* buf  = NULL;

    if (need > 0) {
        buf = (char*)cf_arena_alloc(arena, (size_t)need);
    }
    if (buf != NULL) {
        (void)WideCharToMultiByte(cp, 0, wide, -1, buf, need, NULL, NULL);
    }
    return buf;
}

/* Whether the narrow `arg` is the wide argument: in UTF-8, as `utf8` has
   it, or in the active code page, as the CRT hands it to main. */
static cf_bool args_same(cf_arena* arena, const char* arg, LPCWSTR wide,
                         const char* utf8) {
    const char* ansi;

    if (strcmp(arg, utf8) == 0) {
        return CF_TRUE;
    }
    ansi = args_narrow(arena, CP_ACP, wide);
    return (ansi != NULL && strcmp(arg, ansi) == 0) ? CF_TRUE : CF_FALSE;
}

/* The wide command line rather than a conversion of argv: argv has already
   lost anything the active code page cannot represent, and what is lost
   cannot be converted back. It answers only for an argv that is this
   process's own: the CRT's, or one that holds the last arguments of the
   command line, as an interpreter gives its script. Any other argv is the
   caller's, and is returned as it is (#319). */
char* const* cf_platform_args(int argc, char* const* argv, cf_arena* arena,
                              int* out_argc) {
    LPWSTR* wide;
    int     n = 0;
    int     skip;
    int     i;
    cf_bool crt;
    cf_bool own;
    char**  out;

    *out_argc = argc;
    if (arena == NULL || argv == NULL || argc <= 0) {
        return argv;
    }
    wide = CommandLineToArgvW(GetCommandLineW(), &n);
    if (wide == NULL) {
        return argv;
    }
    crt = ((char* const*)__argv == argv && argc == __argc) ? CF_TRUE : CF_FALSE;
    if (crt) {
        argc = n;
    }
    skip = n - argc;
    out  = NULL;
    own  = (argc > 0 && skip >= 0) ? CF_TRUE : CF_FALSE;
    if (own) {
        out = (char**)cf_arena_alloc(arena, (size_t)(argc + 1) * sizeof(char*));
        own = (out != NULL) ? CF_TRUE : CF_FALSE;
    }
    for (i = 0; own && i < argc; ++i) {
        out[i] = args_narrow(arena, CP_UTF8, wide[skip + i]);
        if (out[i] == NULL) {
            own = CF_FALSE;
        } else if (!crt && !args_same(arena, argv[i], wide[skip + i], out[i])) {
            /* argv[0] is a name, which a caller may choose. */
            if (i == 0) {
                out[i] = argv[i];
            } else {
                own = CF_FALSE;
            }
        }
    }
    LocalFree(wide);
    if (!own) {
        return argv;
    }
    out[argc] = NULL;
    *out_argc = argc;
    return (char* const*)out;
}

/* UTF-8 in, UTF-16 out, refusing a malformed sequence rather than
   substituting for it: a path with a replacement character in it names
   a different file. False when it does not convert or does not fit. */
static cf_bool win32_wide(const char* utf8, wchar_t* out, int cap) {
    if (utf8 == NULL || out == NULL) {
        return CF_FALSE;
    }
    return (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, out, cap) > 0)
               ? CF_TRUE
               : CF_FALSE;
}

/* "<dir>\*", in UTF-16, for FindFirstFileW. */
static cf_bool win32_pattern(const char* dir, wchar_t* out, int cap) {
    size_t n;

    if (!win32_wide(dir, out, cap - 2)) {
        return CF_FALSE;
    }
    n          = wcslen(out);
    out[n]     = L'\\';
    out[n + 1] = L'*';
    out[n + 2] = L'\0';
    return CF_TRUE;
}

/* Two 32-bit halves, joined. A function rather than an expression at
   each site because one shift-and-or spread over two lines is laid out
   differently by every version of clang-format. */
static cf_i64 win32_join(DWORD hi, DWORD lo) {
    cf_i64 v = (cf_i64)hi;
    return (v << 32) | (cf_i64)lo;
}

/* A directory by what it holds. See cf_platform.h for why the
   directory's own time is not enough. */
static void win32_stamp_dir(wchar_t* pattern, cf_stamp* out) {
    const size_t     n = wcslen(pattern);
    WIN32_FIND_DATAW fd;
    HANDLE           h;

    /* The converted path is no longer needed without the wildcard. Keep
       the same bound as win32_pattern's conversion with cap - 2. */
    if (n > CF_PLATFORM_NAME_MAX - 3u) {
        return;
    }
    pattern[n]     = L'\\';
    pattern[n + 1] = L'*';
    pattern[n + 2] = L'\0';
    h              = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        cf_i64 t;
        if (fd.cFileName[0] == L'.') {
            continue;
        }
        t = win32_join(fd.ftLastWriteTime.dwHighDateTime,
                       fd.ftLastWriteTime.dwLowDateTime);
        if (t > out->mtime) {
            out->mtime = t;
        }
        out->size += win32_join(fd.nFileSizeHigh, fd.nFileSizeLow) + 1;
    } while (FindNextFileW(h, &fd) != 0);
    FindClose(h);
}

/* The sidecar lock (D-227): `<dir>/.<base>.cf-lock` beside the file, kept and
   never removed; LockFileEx, exclusive and failing at once, on the byte at
   offset 0, tried again with growing sleeps until the wait is spent. The
   handle is not inheritable (D-190). Nobody reads the sidecar, so a
   mandatory lock on it costs nothing. */
int cf_platform_lock_take(cf_lock* held, const char* path, unsigned long wait_ms,
                          cf_error* err) {
    char          name[CF_PATH_MAX];
    wchar_t       wname[CF_PLATFORM_NAME_MAX];
    HANDLE        h;
    OVERLAPPED    ov;
    DWORD         e     = 0;
    unsigned long spent = 0, step = 1;

    if (held == NULL || path == NULL) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "no file to lock");
        return 0;
    }
    held->handle = -1;
    if (!cfi_file_lock_name(path, name, sizeof name) ||
        !win32_wide(name, wname, CF_PLATFORM_NAME_MAX)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot lock '%s': %s", path,
                           "no name for its lock file");
        return 0;
    }
    h = CreateFileW(wname, GENERIC_READ | GENERIC_WRITE,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                    OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot lock '%s': error %u",
                           path, (unsigned)GetLastError());
        return 0;
    }
    for (;;) {
        unsigned long ms;

        (void)memset(&ov, 0, sizeof ov);
        if (LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0,
                       &ov) != 0) {
            held->handle = (long)(INT_PTR)h;
            return 1;
        }
        e = GetLastError();
        if (e != ERROR_LOCK_VIOLATION || spent >= wait_ms) {
            break;
        }
        ms = (step > 100UL) ? 100UL : step;
        if (ms > wait_ms - spent) {
            ms = wait_ms - spent;
        }
        Sleep((DWORD)ms);
        spent += ms;
        step *= 2UL;
    }
    if (e == ERROR_LOCK_VIOLATION) {
        (void)cf_error_set(err, CF_E_BUSY, NULL, path,
                           "'%s' is busy: another writer holds its lock; try again",
                           path);
    } else {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot lock '%s': error %u",
                           path, (unsigned)e);
    }
    CloseHandle(h);
    return 0;
}

void cf_platform_lock_give(cf_lock* held) {
    if (held != NULL && held->handle != -1) {
        CloseHandle((HANDLE)(INT_PTR)held->handle); /* the lock goes with the handle */
        held->handle = -1;
    }
}

cf_bool cf_platform_stamp(const char* path, cf_stamp* out) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    wchar_t                   wpath[CF_PLATFORM_NAME_MAX];

    if (out == NULL) {
        return CF_FALSE;
    }
    out->mtime   = 0;
    out->size    = 0;
    out->present = CF_FALSE;
    if (!win32_wide(path, wpath, CF_PLATFORM_NAME_MAX) ||
        !GetFileAttributesExW(wpath, GetFileExInfoStandard, &fa)) {
        return CF_FALSE;
    }
    out->mtime =
        win32_join(fa.ftLastWriteTime.dwHighDateTime, fa.ftLastWriteTime.dwLowDateTime);
    out->present = CF_TRUE;
    if ((fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        win32_stamp_dir(wpath, out);
    } else {
        out->size = win32_join(fa.nFileSizeHigh, fa.nFileSizeLow);
    }
    return CF_TRUE;
}

int cf_platform_world_readable(const char* path) {
    (void)path;
    return -1; /* see cf_platform.h */
}

cf_bool cf_platform_has_private_create(void) {
    return CF_TRUE;
}

int cf_platform_create_private(const char* path, cf_error* err) {
    wchar_t             wpath[CF_PLATFORM_NAME_MAX];
    SECURITY_ATTRIBUTES sa;
    HANDLE              h;
    DWORD               code;

    if (path == NULL) {
        cf_error_set(err, CF_E_SOURCE, NULL, NULL, "no file to create");
        return -1;
    }
    if (!win32_wide(path, wpath, CF_PLATFORM_NAME_MAX)) {
        cf_error_set(err, CF_E_SOURCE, NULL, path,
                     "cannot create '%s': not a valid path", path);
        return -1;
    }
    /* Protected (P): nothing is inherited from the directory. One
       access-allowed entry, full access (FA) for OW, whoever owns the file. */
    sa.nLength              = (DWORD)sizeof sa;
    sa.bInheritHandle       = FALSE;
    sa.lpSecurityDescriptor = NULL;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;;FA;;;OW)", SDDL_REVISION_1, &sa.lpSecurityDescriptor, NULL)) {
        cf_error_set(err, CF_E_SOURCE, NULL, path,
                     "cannot create '%s': no access control list (error %u)", path,
                     (unsigned)GetLastError());
        return -1;
    }
    h    = CreateFileW(wpath, GENERIC_WRITE, 0, &sa, CREATE_NEW, FILE_ATTRIBUTE_NORMAL,
                       NULL);
    code = GetLastError();
    LocalFree(sa.lpSecurityDescriptor);
    if (h == INVALID_HANDLE_VALUE) {
        if (code == ERROR_FILE_EXISTS) {
            return 0;
        }
        cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot create '%s': error %u", path,
                     (unsigned)code);
        return -1;
    }
    CloseHandle(h);
    return 1;
}

/* A name in `dir` that does not convert to a slot, named by as much of
   its start as an error message has room for: 60 UTF-16 units are at
   most 180 bytes of UTF-8, and a pair is never cut in half. */
static void win32_name_error(const char* dir, const wchar_t* name, cf_error* err) {
    char head[192];
    int  take = (int)wcslen(name);

    if (take > 60) {
        take = 60;
        if (name[take - 1] >= 0xD800 && name[take - 1] <= 0xDBFF) {
            --take;
        }
    }
    take = WideCharToMultiByte(CP_UTF8, 0, name, take, head, (int)sizeof head - 1, NULL,
                               NULL);
    head[(take > 0) ? take : 0] = '\0';
    cf_error_set(err, CF_E_SOURCE, NULL, dir, "a name in '%s' is too long: '%s...'",
                 dir, head);
}

int cf_platform_dir_list(const char* path, char (*names)[CF_PLATFORM_NAME_MAX], int max,
                         cf_error* err) {
    wchar_t          pattern[CF_PLATFORM_NAME_MAX];
    WIN32_FIND_DATAW fd;
    HANDLE           h;
    int              n = 0;

    if (path == NULL || names == NULL) {
        cf_error_set(err, CF_E_SOURCE, NULL, path, "no directory given");
        return -1;
    }
    if (!win32_pattern(path, pattern, CF_PLATFORM_NAME_MAX)) {
        cf_error_set(err, CF_E_SOURCE, NULL, path,
                     "'%s' is too long, or is not valid UTF-8", path);
        return -1;
    }
    h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot read '%s'", path);
        return -1;
    }
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            continue;
        }
        if (fd.cFileName[0] == L'.') {
            continue;
        }
        if (n >= max) {
            cf_error_set(err, CF_E_SOURCE, NULL, path,
                         "'%s' holds more than %d files, the most a directory may",
                         path, max);
            n = -2;
            break;
        }
        /* Back to UTF-8, which is what every name is above this layer.
           NTFS allows a name whose UTF-8 does not fit a slot - 171 CJK
           characters - and that is an error naming it, not a skip. */
        if (WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, names[n],
                                CF_PLATFORM_NAME_MAX, NULL, NULL) <= 0) {
            win32_name_error(path, fd.cFileName, err);
            n = -2;
            break;
        }
        ++n;
    } while (FindNextFileW(h, &fd) != 0);
    FindClose(h);
    return n;
}

/* Who may write here is an access control list, not a mode, and an
   answer read from one by a rule written for modes would be wrong both
   ways; so this platform does not say (D-83). */
cf_bool cf_platform_cwd(char* out, size_t cap) {
    wchar_t     w[CF_PLATFORM_NAME_MAX];
    const DWORD n = GetCurrentDirectoryW(CF_PLATFORM_NAME_MAX, w);

    if ((out == NULL) || (cap == 0u) || (n == 0) || (n >= CF_PLATFORM_NAME_MAX)) {
        return CF_FALSE;
    }
    return (WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL) > 0)
               ? CF_TRUE
               : CF_FALSE;
}

int cf_platform_path_kind(const char* path) {
    wchar_t wpath[CF_PLATFORM_NAME_MAX];
    DWORD   at;

    if (!win32_wide(path, wpath, CF_PLATFORM_NAME_MAX)) {
        return CF_PATH_NONE;
    }
    at = GetFileAttributesW(wpath);
    if (at == INVALID_FILE_ATTRIBUTES) {
        return CF_PATH_NONE;
    }
    return ((at & FILE_ATTRIBUTE_DIRECTORY) != 0) ? CF_PATH_DIR : CF_PATH_OTHER;
}

cf_bool cf_platform_has_trusted_dir(void) {
    return CF_FALSE;
}

cf_bool cf_platform_file_trusted(const char* dir, const char* path, cf_error* err) {
    (void)dir;
    (void)path;
    (void)err;
    return CF_TRUE; /* cf_platform_has_trusted_dir is false: nobody asks */
}

int cf_platform_dir_list_trusted(const char* path, char (*names)[CF_PLATFORM_NAME_MAX],
                                 int max, cf_error* err) {
    return cf_platform_dir_list(path, names, max, err);
}

/* ------------------------------------------------------------------ *
 * The wait handle
 *
 * One overlapped ReadDirectoryChangesW per directory, all completing
 * into one manual-reset event. One handle is what an event loop wants:
 * FindFirstChangeNotification would have been simpler and handed back
 * a handle per directory, which every caller would then have to wait
 * on as a set.
 *
 * The notifications themselves are never parsed. A completion means
 * "ask now"; which file it named does not change that answer, and a
 * buffer overflow - a completion with no records - means the same.
 * ------------------------------------------------------------------ */

#define WIN32_WAKE_FILTER                                                              \
    (FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |                      \
     FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE |                         \
     FILE_NOTIFY_CHANGE_CREATION)

typedef struct win32_target {
    char       dir[CF_PLATFORM_NAME_MAX];
    HANDLE     h; /* INVALID_HANDLE_VALUE when nothing is open */
    OVERLAPPED ov;
    cf_bool    direct; /* watched itself, rather than through an ancestor */
    /* DWORD, for the alignment ReadDirectoryChangesW requires. */
    DWORD buf[256];
} win32_target;

struct cf_platform_wake {
    const cf_allocator* a;
    HANDLE              ev;
    size_t              n;
    win32_target*       t;
};

static cf_bool win32_is_sep(char c) {
    return (c == '\\' || c == '/') ? CF_TRUE : CF_FALSE;
}

/* One level up, in place. False at the top: ".", "C:\", "\" and "C:"
   have nowhere to go. "C:" is the end of a drive-relative path, and
   was taken for a step up that left it as it was: on a drive that is
   not there, the walk up tried it again for ever. */
static cf_bool win32_up(char* dir) {
    size_t len = strlen(dir);
    size_t top;

    while (len > 1 && win32_is_sep(dir[len - 1]) && dir[len - 2] != ':') {
        dir[--len] = '\0';
    }
    if (len == 0 || (len == 1 && (dir[0] == '.' || win32_is_sep(dir[0]))) ||
        (len == 3 && dir[1] == ':' && win32_is_sep(dir[2]))) {
        return CF_FALSE;
    }
    top = len;
    while (len > 0 && !win32_is_sep(dir[len - 1]) && dir[len - 1] != ':') {
        --len;
    }
    if (len == 0) {
        memcpy(dir, ".", 2);
    } else if (dir[len - 1] == ':' || len == 1 || dir[len - 2] == ':') {
        if (len == top) {
            return CF_FALSE; /* "C:" itself: nothing was taken off */
        }
        dir[len] = '\0'; /* keep "C:", "C:\" and "\" whole */
    } else {
        dir[len - 1] = '\0';
    }
    return CF_TRUE;
}

/* The directory a path lives in, or the path when it is a directory. */
static cf_bool win32_dir_of(const char* path, char* out, size_t cap) {
    size_t  len = strlen(path);
    DWORD   at  = INVALID_FILE_ATTRIBUTES;
    wchar_t wpath[CF_PLATFORM_NAME_MAX];

    if (len + 1 > cap) {
        return CF_FALSE;
    }
    memcpy(out, path, len + 1);
    if (win32_wide(path, wpath, CF_PLATFORM_NAME_MAX)) {
        at = GetFileAttributesW(wpath);
    }
    if (at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return CF_TRUE;
    }
    if (!win32_up(out)) {
        memcpy(out, ".", 2);
    }
    return CF_TRUE;
}

static HANDLE win32_open_dir(const char* dir) {
    wchar_t wdir[CF_PLATFORM_NAME_MAX];

    if (!win32_wide(dir, wdir, CF_PLATFORM_NAME_MAX)) {
        SetLastError(ERROR_INVALID_NAME);
        return INVALID_HANDLE_VALUE;
    }
    return CreateFileW(wdir, FILE_LIST_DIRECTORY,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
                       NULL);
}

/* Stop the read and wait for the kernel to let go of the buffer, which
   it may still be writing into until the cancellation completes.

   GetOverlappedResult alone is not that wait here: it waits on the
   event, the event is shared, and another directory's completion can
   have set it already - so it can return while this read is still in
   flight. The loop asks the overlapped structure itself. */
static void win32_disarm(win32_target* t) {
    DWORD got;

    if (t->h == INVALID_HANDLE_VALUE) {
        return;
    }
    CancelIoEx(t->h, &t->ov);
    while (!HasOverlappedIoCompleted(&t->ov)) {
        GetOverlappedResult(t->h, &t->ov, &got, TRUE);
        if (!HasOverlappedIoCompleted(&t->ov)) {
            Sleep(1);
        }
    }
    CloseHandle(t->h);
    t->h = INVALID_HANDLE_VALUE;
}

static cf_bool win32_issue(cf_platform_wake* w, win32_target* t) {
    memset(&t->ov, 0, sizeof t->ov);
    t->ov.hEvent = w->ev;
    return ReadDirectoryChangesW(t->h, t->buf, (DWORD)sizeof t->buf, FALSE,
                                 WIN32_WAKE_FILTER, NULL, &t->ov, NULL)
               ? CF_TRUE
               : CF_FALSE;
}

/* Watch the target itself, or the nearest ancestor that exists. */
static cf_bool win32_arm(cf_platform_wake* w, win32_target* t, cf_error* err) {
    char dir[CF_PLATFORM_NAME_MAX];

    win32_disarm(t);
    memcpy(dir, t->dir, sizeof dir);
    t->direct = CF_TRUE;
    for (;;) {
        t->h = win32_open_dir(dir);
        if (t->h != INVALID_HANDLE_VALUE) {
            break;
        }
        if (GetLastError() != ERROR_FILE_NOT_FOUND &&
            GetLastError() != ERROR_PATH_NOT_FOUND) {
            return cf_error_set(err, CF_E_CAPABILITY, NULL, dir,
                                "cannot watch '%s': it cannot be opened", dir);
        }
        t->direct = CF_FALSE;
        if (!win32_up(dir)) {
            return cf_error_set(err, CF_E_CAPABILITY, NULL, t->dir,
                                "cannot watch '%s': no part of it exists", t->dir);
        }
    }
    if (!win32_issue(w, t)) {
        win32_disarm(t);
        return cf_error_set(err, CF_E_CAPABILITY, NULL, dir,
                            "cannot watch '%s': ReadDirectoryChangesW refused it", dir);
    }
    return CF_TRUE;
}

cf_bool cf_platform_has_wake(void) {
    return CF_TRUE;
}

cf_platform_wake* cf_platform_wake_open(const char* const* paths, size_t n,
                                        const cf_allocator* a, cf_error* err) {
    cf_platform_wake* w;
    size_t            i;

    if (a == NULL || a->alloc == NULL) {
        cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no allocator to watch with");
        return NULL;
    }
    /* One block: the targets follow the header, whose size is already a
       multiple of the stricter alignment of the two. */
    w = (cf_platform_wake*)a->alloc(a->ctx, sizeof *w + n * sizeof(win32_target));
    if (w == NULL) {
        cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room to watch %u path(s)",
                     (unsigned)n);
        return NULL;
    }
    {
        void* rest = w + 1;
        w->t       = (win32_target*)rest;
    }
    w->a = a;
    w->n = n;
    for (i = 0; i < n; ++i) {
        w->t[i].h = INVALID_HANDLE_VALUE;
    }
    w->ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (w->ev == NULL) {
        cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                     "cannot create an event to wait on");
        a->release(a->ctx, w);
        return NULL;
    }
    for (i = 0; i < n; ++i) {
        if (paths[i] == NULL ||
            !win32_dir_of(paths[i], w->t[i].dir, sizeof w->t[i].dir)) {
            cf_error_set(err, CF_E_CAPABILITY, NULL, paths[i],
                         "cannot watch a path this long");
            cf_platform_wake_close(w);
            return NULL;
        }
        if (!win32_arm(w, &w->t[i], err)) {
            cf_platform_wake_close(w);
            return NULL;
        }
    }
    return w;
}

int cf_platform_wake_fd(const cf_platform_wake* w) {
    (void)w;
    return -1;
}

void* cf_platform_wake_handle(const cf_platform_wake* w) {
    return (w != NULL) ? (void*)w->ev : NULL;
}

cf_bool cf_platform_wake_drain(cf_platform_wake* w) {
    cf_bool ok = CF_TRUE;
    size_t  i;

    if (w == NULL) {
        return CF_FALSE;
    }
    /* Reset first, then look. A read that completes after its check
       sets the event again and the caller simply wakes once more; the
       other order could lose one. */
    ResetEvent(w->ev);
    for (i = 0; i < w->n; ++i) {
        win32_target* t = &w->t[i];
        DWORD         got;
        if (t->h != INVALID_HANDLE_VALUE &&
            !GetOverlappedResult(t->h, &t->ov, &got, FALSE) &&
            GetLastError() == ERROR_IO_INCOMPLETE) {
            continue; /* still waiting, which is the normal case */
        }
        /* Completed, failed, or watched through an ancestor: a fresh
           read either way, and the ancestor case tries for the target
           itself again because the missing level may have appeared. */
        if (t->direct && t->h != INVALID_HANDLE_VALUE && win32_issue(w, t)) {
            continue;
        }
        if (!win32_arm(w, t, NULL)) {
            ok = CF_FALSE;
        }
    }
    return ok;
}

int cf_platform_wake_wait(cf_platform_wake* w, long timeout_ms) {
    DWORD ms = INFINITE;
    DWORD r;

    if (w == NULL) {
        return -1;
    }
    if (timeout_ms >= 0) {
        ms = (DWORD)timeout_ms;
    }
    r = WaitForSingleObject(w->ev, ms);
    if (r == WAIT_TIMEOUT) {
        return 0;
    }
    if (r != WAIT_OBJECT_0) {
        return -1;
    }
    return cf_platform_wake_drain(w) ? 1 : -1;
}

void cf_platform_wake_close(cf_platform_wake* w) {
    size_t i;

    if (w == NULL) {
        return;
    }
    for (i = 0; i < w->n; ++i) {
        win32_disarm(&w->t[i]);
    }
    if (w->ev != NULL) {
        CloseHandle(w->ev);
    }
    w->a->release(w->a->ctx, w);
}

/* ------------------------------------------------------------------ *
 * The Registry
 *
 * One recursive walk, every name through UTF-16 and back. The buffers
 * are sized by RegQueryInfoKeyW for each key and taken from the
 * caller's arena, so a value of any length is read whole, and nothing
 * large sits on the stack of a recursion.
 * ------------------------------------------------------------------ */

cf_bool cf_platform_has_registry(void) {
    return CF_TRUE;
}

typedef struct win32_reg {
    cf_arena*          arena;
    cf_platform_reg_fn fn;
    void*              ctx;
    cf_error*          err;
    const char*        root;
    char               path[CF_PATH_MAX];
    size_t             pathlen;
} win32_reg;

/* The hive a root names, and where the subkey after it starts. */
static HKEY win32_reg_hive(const char* root, const char** rest) {
    static const struct {
        const char* name;
        HKEY        hive;
    } hives[] = {
        {"HKCU", HKEY_CURRENT_USER},   {"HKEY_CURRENT_USER", HKEY_CURRENT_USER},
        {"HKLM", HKEY_LOCAL_MACHINE},  {"HKEY_LOCAL_MACHINE", HKEY_LOCAL_MACHINE},
        {"HKCR", HKEY_CLASSES_ROOT},   {"HKEY_CLASSES_ROOT", HKEY_CLASSES_ROOT},
        {"HKU", HKEY_USERS},           {"HKEY_USERS", HKEY_USERS},
        {"HKCC", HKEY_CURRENT_CONFIG}, {"HKEY_CURRENT_CONFIG", HKEY_CURRENT_CONFIG}};
    size_t i;

    for (i = 0; i < sizeof hives / sizeof hives[0]; ++i) {
        size_t n = strlen(hives[i].name);
        if (_strnicmp(root, hives[i].name, n) == 0 &&
            (root[n] == '\0' || root[n] == '\\')) {
            *rest = root + n + (root[n] == '\\' ? 1 : 0);
            return hives[i].hive;
        }
    }
    return NULL;
}

/* UTF-16 of known length to UTF-8 in the arena, NUL-terminated; the
   length written goes to *out_len. Embedded NULs are kept, which is
   what a REG_MULTI_SZ is. */
static char* win32_reg_utf8(cf_arena* arena, const wchar_t* w, int wn,
                            size_t* out_len) {
    int need =
        (wn > 0) ? WideCharToMultiByte(CP_UTF8, 0, w, wn, NULL, 0, NULL, NULL) : 0;
    char* out = (char*)cf_arena_alloc(arena, (size_t)need + 1);

    if (out == NULL) {
        return NULL;
    }
    if (need > 0) {
        WideCharToMultiByte(CP_UTF8, 0, w, wn, out, need, NULL, NULL);
    }
    out[need] = '\0';
    *out_len  = (size_t)need;
    return out;
}

static int win32_reg_fail(win32_reg* w, LONG rc, const char* what) {
    cf_error_set(w->err, CF_E_SOURCE, NULL, w->root, "%s\\%s: %s failed (error %d)",
                 w->root, w->path, what, (int)rc);
    return -1;
}

/* One value, as the platform-neutral record the callback reads. */
static int win32_reg_value(win32_reg* w, const wchar_t* name, DWORD namelen, DWORD type,
                           const BYTE* data, DWORD datalen) {
    cf_platform_reg_value v;
    size_t                n = 0;

    memset(&v, 0, sizeof v);
    v.path = w->path;
    v.name = win32_reg_utf8(w->arena, name, (int)namelen, &n);
    if (v.name == NULL) {
        return win32_reg_fail(w, ERROR_OUTOFMEMORY, "reading a value name");
    }
    if (type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ) {
        const wchar_t* s  = (const wchar_t*)(const void*)data;
        int            wn = (int)(datalen / sizeof(wchar_t));
        int            k;

        /* Trailing NULs: one ends a string, two end a list. */
        while (wn > 0 && s[wn - 1] == L'\0') {
            --wn;
        }
        v.text = win32_reg_utf8(w->arena, s, wn, &v.textlen);
        if (v.text == NULL) {
            return win32_reg_fail(w, ERROR_OUTOFMEMORY, "reading a value");
        }
        if (type == REG_MULTI_SZ) {
            v.kind  = CF_REG_LIST;
            v.items = (wn > 0) ? 1 : 0;
            for (k = 0; k < wn; ++k) {
                if (s[k] == L'\0') {
                    ++v.items;
                }
            }
        } else {
            v.kind = CF_REG_TEXT;
        }
    } else if (type == REG_DWORD && datalen >= sizeof(DWORD)) {
        DWORD d;
        memcpy(&d, data, sizeof d);
        v.kind = CF_REG_INT;
        v.i    = (cf_i64)d;
    } else if (type == REG_QWORD && datalen >= sizeof(cf_i64)) {
        memcpy(&v.i, data, sizeof v.i);
        v.kind = CF_REG_INT;
    } else {
        v.kind = CF_REG_OTHER;
    }
    return w->fn(w->ctx, &v) ? 0 : -1;
}

static int win32_reg_key(win32_reg* w, HKEY h, int depth) {
    DWORD    nsub = 0, maxsub = 0, nval = 0, maxname = 0, maxdata = 0, i;
    wchar_t* wname;
    wchar_t* wsub;
    BYTE*    data;
    LONG     rc;

    rc = RegQueryInfoKeyW(h, NULL, NULL, NULL, &nsub, &maxsub, NULL, &nval, &maxname,
                          &maxdata, NULL, NULL);
    if (rc != ERROR_SUCCESS) {
        return win32_reg_fail(w, rc, "RegQueryInfoKeyW");
    }
    wname = (wchar_t*)cf_arena_alloc(w->arena, (maxname + 1) * sizeof(wchar_t));
    wsub  = (wchar_t*)cf_arena_alloc(w->arena, (maxsub + 1) * sizeof(wchar_t));
    data  = (BYTE*)cf_arena_alloc(w->arena, maxdata + sizeof(wchar_t) * 2);
    if (wname == NULL || wsub == NULL || data == NULL) {
        return win32_reg_fail(w, ERROR_OUTOFMEMORY, "allocating");
    }
    for (i = 0; i < nval; ++i) {
        DWORD namelen = maxname + 1, datalen = maxdata, type = 0;
        rc = RegEnumValueW(h, i, wname, &namelen, NULL, &type, data, &datalen);
        if (rc != ERROR_SUCCESS) {
            return win32_reg_fail(w, rc, "RegEnumValueW");
        }
        if (win32_reg_value(w, wname, namelen, type, data, datalen) != 0) {
            return -1;
        }
    }
    for (i = 0; i < nsub; ++i) {
        DWORD  sublen = maxsub + 1;
        HKEY   child;
        size_t keep = w->pathlen, n = 0;
        char*  name;
        int    r;

        rc = RegEnumKeyExW(h, i, wsub, &sublen, NULL, NULL, NULL, NULL);
        if (rc != ERROR_SUCCESS) {
            return win32_reg_fail(w, rc, "RegEnumKeyExW");
        }
        if (depth + 1 >= CF_MAX_DEPTH) {
            cf_error_set(w->err, CF_E_SOURCE, NULL, w->root,
                         "%s\\%s: deeper than %d keys", w->root, w->path, CF_MAX_DEPTH);
            return -1;
        }
        name = win32_reg_utf8(w->arena, wsub, (int)sublen, &n);
        if (name == NULL || keep + n + 2 > sizeof w->path) {
            return win32_reg_fail(w, ERROR_BUFFER_OVERFLOW, "naming a subkey");
        }
        if (keep > 0) {
            w->path[w->pathlen++] = '\\';
        }
        memcpy(w->path + w->pathlen, name, n);
        w->pathlen += n;
        w->path[w->pathlen] = '\0';

        rc = RegOpenKeyExW(h, wsub, 0, KEY_READ, &child);
        if (rc != ERROR_SUCCESS) {
            return win32_reg_fail(w, rc, "RegOpenKeyExW");
        }
        r = win32_reg_key(w, child, depth + 1);
        RegCloseKey(child);
        if (r != 0) {
            return r;
        }
        w->pathlen          = keep;
        w->path[w->pathlen] = '\0';
    }
    return 0;
}

int cf_platform_registry_walk(const char* root, cf_arena* arena, cf_platform_reg_fn fn,
                              void* ctx, cf_error* err) {
    wchar_t*    wide;
    win32_reg*  w;
    const char* rest = NULL;
    HKEY        hive = (root != NULL) ? win32_reg_hive(root, &rest) : NULL;
    HKEY        h;
    LONG        rc;
    int         r;

    if (hive == NULL) {
        cf_error_set(err, CF_E_SOURCE, NULL, root,
                     "'%s' does not start with a hive: HKCU, HKLM, HKCR, HKU or HKCC",
                     (root != NULL) ? root : "");
        return -1;
    }
    /* From the arena, not static: two configurations may be built at
       once on two threads (D-14). */
    wide = (wchar_t*)cf_arena_alloc(arena, CF_PATH_MAX * sizeof(wchar_t));
    if (wide == NULL || !win32_wide(rest, wide, CF_PATH_MAX)) {
        cf_error_set(err, CF_E_SOURCE, NULL, root,
                     "'%s' is not valid UTF-8, or too long", root);
        return -1;
    }
    w = (win32_reg*)cf_arena_calloc(arena, sizeof *w);
    if (w == NULL) {
        cf_error_set(err, CF_E_MEMORY, NULL, root, "no room to read '%s'", root);
        return -1;
    }
    w->arena = arena;
    w->fn    = fn;
    w->ctx   = ctx;
    w->err   = err;
    w->root  = root;

    rc = RegOpenKeyExW(hive, wide, 0, KEY_READ, &h);
    if (rc == ERROR_FILE_NOT_FOUND) {
        return 1;
    }
    if (rc != ERROR_SUCCESS) {
        cf_error_set(err, CF_E_SOURCE, NULL, root, "cannot open '%s' (error %d)", root,
                     (int)rc);
        return -1;
    }
    r = win32_reg_key(w, h, 0);
    RegCloseKey(h);
    return r;
}

/* A descriptor (D-123, D-229, C-10c-m): a connected stream socket, AF_UNIX
   (Windows 10 and later) or TCP. The int holds the SOCKET value: Windows keeps
   32 bits of a kernel handle significant, in 64-bit processes too, so the
   conversion loses nothing, and -1 is none. The program that accepted the
   connection has called WSAStartup; the library never does (D-101). */
static SOCKET win32_socket(int fd) {
    return fd == -1 ? INVALID_SOCKET : (SOCKET)(unsigned)fd;
}

/* WSAPoll's wait: negative waits for ever; what an int cannot hold is the
   longest it can. */
static INT win32_poll_ms(long timeout_ms) {
    if (timeout_ms < 0) {
        return -1;
    }
    return timeout_ms > (long)INT_MAX ? INT_MAX : (INT)timeout_ms;
}

/* The same for WaitForSingleObject, whose INFINITE is the longest wait. */
static DWORD win32_wait_ms(long timeout_ms) {
    if (timeout_ms < 0) {
        return INFINITE;
    }
    return timeout_ms > 0x7fffffffL ? (DWORD)0x7fffffffUL : (DWORD)timeout_ms;
}

cf_bool cf_platform_has_fd_io(void) {
    return CF_TRUE;
}

cf_bool cf_platform_fd_is_socket(int fd) {
    SOCKET s    = win32_socket(fd);
    int    type = 0;
    int    len  = (int)sizeof type;
    if (s == INVALID_SOCKET) {
        return CF_FALSE;
    }
    return getsockopt(s, SOL_SOCKET, SO_TYPE, (char*)&type, &len) == 0 ? CF_TRUE
                                                                       : CF_FALSE;
}

/* Windows cannot read a socket's blocking mode back, so the mode is left as
   it is and reported as clear: nothing is restored, and the read and the
   write below are bounded by their own waits whatever the mode is. */
int cf_platform_fd_nonblock(int fd, int on) {
    (void)fd;
    (void)on;
    return 0;
}

/* WSAPoll says when recv will not wait; a blocking socket's recv then returns
   what has arrived. */
long cf_platform_fd_read(int fd, void* buf, size_t cap, long timeout_ms) {
    SOCKET s    = win32_socket(fd);
    int    want = cap > (size_t)INT_MAX ? INT_MAX : (int)cap;
    for (;;) {
        WSAPOLLFD p;
        int       r;
        int       n;
        p.fd      = s;
        p.events  = POLLRDNORM;
        p.revents = 0;
        r         = WSAPoll(&p, 1, win32_poll_ms(timeout_ms));
        if (r < 0) {
            return -1;
        }
        if (r == 0) {
            return -2;
        }
        n = recv(s, (char*)buf, want, 0);
        if (n >= 0) {
            return (long)n;
        }
        r = WSAGetLastError();
        if (r != WSAEWOULDBLOCK && r != WSAEINTR) {
            return -1;
        }
    }
}

/* Readiness alone does not bound a send on a blocking socket, which waits
   until all of it is taken; overlapped I/O does not either, since a socket
   made without WSA_FLAG_OVERLAPPED ignores it and a cancel is a request. So
   every send is bounded by the kernel: SO_SNDTIMEO, which Windows reads back,
   is `timeout_ms` for the call and restored after it, and a non-blocking
   socket's WSAEWOULDBLOCK waits in WSAPoll. No I/O is left pending. The
   socket has the overlapped attribute (socket(), accept() and WSASocket
   with WSA_FLAG_OVERLAPPED give it): on one without it SO_SNDTIMEO does
   not take effect, and a blocking send may wait past `timeout_ms`. After a
   timeout Winsock calls the socket's state indeterminate: false is
   returned, and the caller closes it. */
cf_bool cf_platform_fd_write(int fd, const void* buf, size_t n, long timeout_ms) {
    SOCKET      s     = win32_socket(fd);
    const char* p     = (const char*)buf;
    cf_bool     ok    = CF_TRUE;
    DWORD       saved = 0;
    DWORD limit = timeout_ms < 0 ? 0 : win32_wait_ms(timeout_ms == 0 ? 1 : timeout_ms);
    int   size  = (int)sizeof saved;

    if (n == 0) {
        return CF_TRUE;
    }
    if (getsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (char*)&saved, &size) != 0 ||
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&limit,
                   (int)sizeof limit) != 0) {
        errno = EIO;
        return CF_FALSE;
    }
    while (n > 0) {
        WSAPOLLFD ready;
        int       want = n > (size_t)INT_MAX ? INT_MAX : (int)n;
        int       sent;
        int       r;

        ready.fd      = s;
        ready.events  = POLLWRNORM;
        ready.revents = 0;
        r             = WSAPoll(&ready, 1, win32_poll_ms(timeout_ms));
        if (r == 0) {
            ok = CF_FALSE; /* a timeout: nothing more is sent, errno untouched */
            break;
        }
        sent = r < 0 ? SOCKET_ERROR : send(s, p, want, 0);
        if (sent > 0) {
            p += sent;
            n -= (size_t)sent;
            continue;
        }
        r = sent == 0 ? 0 : WSAGetLastError();
        if (r == WSAEWOULDBLOCK || r == WSAEINTR) {
            continue;
        }
        if (r != WSAETIMEDOUT) {
            errno = EIO; /* the peer went away: no signal on Windows */
        }
        ok = CF_FALSE;
        break;
    }
    (void)setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&saved,
                     (int)sizeof saved);
    return ok;
}

/* No user defaults are read here, and a source that read none would
   look like an empty domain. */
cf_bool cf_platform_has_preferences(void) {
    return CF_FALSE;
}

int cf_platform_preferences_walk(const char* domain, cf_arena* arena,
                                 cf_platform_pref_fn fn, void* ctx, cf_error* err) {
#if CF_WITH_PREFERENCES
    static const char says[] =
        "'%s' is in macOS's user defaults, which exist only on macOS";
#else
    static const char says[] = "'%s' is in macOS's user defaults, and this build was "
                               "compiled without CF_WITH_PREFERENCES";
#endif
    (void)arena;
    (void)fn;
    (void)ctx;
    cf_error_set(err, CF_E_CAPABILITY, NULL, domain, says,
                 (domain != NULL) ? domain : "");
    return -1;
}

/* ------------------------------------------------------------------ *
 * A shared, read-only object for a child process (D-195)
 *
 * An unnamed section filled through a writable view, then a duplicate of
 * its handle with FILE_MAP_READ access only, inheritable so that the
 * program can list it in PROC_THREAD_ATTRIBUTE_HANDLE_LIST; the section's
 * own handle is closed. Never a named object: a name is something any
 * process of the session can open.
 * ------------------------------------------------------------------ */

#if CF_WITH_IMAGE_SHARE

static HANDLE win32_share_handle(long handle) {
    return (HANDLE)(INT_PTR)handle;
}

cf_bool cf_platform_share_create(const void* bytes, size_t n, long* handle,
                                 cf_error* err) {
    HANDLE section;
    HANDLE reader = NULL;
    void*  view;
    DWORD  code;

    if (handle == NULL || bytes == NULL || n == 0) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot share the image: there is nothing to share");
    }
    section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
                                 (DWORD)(((cf_u64)n >> 32) & 0xFFFFFFFFu),
                                 (DWORD)((cf_u64)n & 0xFFFFFFFFu), NULL);
    if (section == NULL) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot share the image: error %u",
                            (unsigned)GetLastError());
    }
    view = MapViewOfFile(section, FILE_MAP_WRITE, 0, 0, n);
    if (view == NULL) {
        code = GetLastError();
        (void)CloseHandle(section);
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot share the image: error %u", (unsigned)code);
    }
    memcpy(view, bytes, n);
    (void)UnmapViewOfFile(view);
    if (!DuplicateHandle(GetCurrentProcess(), section, GetCurrentProcess(), &reader,
                         FILE_MAP_READ, TRUE, 0)) {
        code = GetLastError();
        (void)CloseHandle(section);
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot share the image: error %u", (unsigned)code);
    }
    (void)CloseHandle(section);
    *handle = (long)(INT_PTR)reader;
    return CF_TRUE;
}

cf_bool cf_platform_share_map(long handle, const char** base, size_t* n,
                              cf_error* err) {
    MEMORY_BASIC_INFORMATION info;
    void*                    view;

    if (base == NULL || n == NULL || handle == 0 || handle == -1) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot map image handle %I: not a handle", (cf_i64)handle);
    }
    /* A handle that can map a writable view is refused: the child is
       given nothing it could change. */
    view = MapViewOfFile(win32_share_handle(handle), FILE_MAP_WRITE, 0, 0, 0);
    if (view != NULL) {
        (void)UnmapViewOfFile(view);
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot map image handle %I: it can be written",
                            (cf_i64)handle);
    }
    view = MapViewOfFile(win32_share_handle(handle), FILE_MAP_READ, 0, 0, 0);
    if (view == NULL) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot map image handle %I: error %u", (cf_i64)handle,
                            (unsigned)GetLastError());
    }
    if (VirtualQuery(view, &info, sizeof info) == 0) {
        DWORD code = GetLastError();

        (void)UnmapViewOfFile(view);
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot map image handle %I: error %u", (cf_i64)handle,
                            (unsigned)code);
    }
    /* The view's size, a whole number of pages: the image says its own
       length, and cf_image_open takes a buffer at least that long. */
    *base = (const char*)view;
    *n    = (size_t)info.RegionSize;
    return CF_TRUE;
}

void cf_platform_share_unmap(const char* base, size_t n) {
    (void)n;
    if (base != NULL) {
        (void)UnmapViewOfFile(base);
    }
}

void cf_platform_share_close(long handle) {
    if (handle != 0 && handle != -1) {
        (void)CloseHandle(win32_share_handle(handle));
    }
}

#else /* !CF_WITH_IMAGE_SHARE */

static const char win32_no_share[] =
    "an image shared with a child process, and this build was compiled without "
    "CF_WITH_IMAGE_SHARE";

cf_bool cf_platform_share_create(const void* bytes, size_t n, long* handle,
                                 cf_error* err) {
    (void)bytes;
    (void)n;
    if (handle != NULL) {
        *handle = -1L; /* a refusal leaves no handle to close */
    }
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "%s", win32_no_share);
}

cf_bool cf_platform_share_map(long handle, const char** base, size_t* n,
                              cf_error* err) {
    (void)handle;
    if (base != NULL) {
        *base = NULL; /* a refusal maps nothing */
    }
    if (n != NULL) {
        *n = 0;
    }
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "%s", win32_no_share);
}

void cf_platform_share_unmap(const char* base, size_t n) {
    (void)base;
    (void)n;
}

void cf_platform_share_close(long handle) {
    (void)handle;
}

#endif /* CF_WITH_IMAGE_SHARE */

#endif /* CF_PLATFORM_WIN32 */
