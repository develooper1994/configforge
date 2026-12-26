/*
 * posix.c - the POSIX platform. C89 plus the POSIX calls that C89 has
 * no answer for.
 *
 * The whole body is guarded once at the top. That guard is not a
 * scattered #ifdef: the build normally compiles only this file, and the
 * guard exists so the amalgamation - one translation unit, no build to
 * choose for it - can carry every platform and let the preprocessor
 * select.
 */

/* Before any header, because it decides what the headers declare.
   lstat and getpwuid_r (D-83), and kqueue's timeout, a struct timespec,
   are what glibc hides in strict C89; on Linux kqueue exists only as
   libkqueue - which is how the BSD path is built and tested without a
   BSD. Real BSDs and macOS declare all three unconditionally and never
   take this branch. */
#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
/* A feature-test macro is the one reserved name a program is meant to
   define, which bugprone-reserved-identifier cannot know. */
#define _POSIX_C_SOURCE 200809L /* NOLINT(bugprone-reserved-identifier) */
/* flock (the sidecar lock, D-227) is what glibc hides under a strict
   _POSIX_C_SOURCE: its default feature set shows it. */
#define _DEFAULT_SOURCE 1 /* NOLINT(bugprone-reserved-identifier) */
#endif

#include "configforge/cf_platform.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_lock.h"
#include "configforge/cf_platform_file.h"
#include "../file_prim.h"
#include "configforge/cf_port.h"

#if CF_PLATFORM_POSIX

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#if !defined(__wasi__)
#include <poll.h>
#include <pwd.h>
#include <sys/file.h>
#include <sys/socket.h>
#endif
#include <sys/stat.h>
#include <sys/types.h>
#include <string.h>
#include <unistd.h>

/* The sticky bit: XSI's name, which _POSIX_C_SOURCE alone does not
   show, and 01000 on every system that has it. */
#ifndef S_ISVTX
#define S_ISVTX 01000
#endif

/* The wait handle: inotify on Linux, kqueue on macOS and the BSDs, and
   on any other POSIX system a plain statement that there is none, where
   polling cf_changed works exactly as before.

   CF_WAKE_KQUEUE takes the kqueue path on Linux too, through libkqueue.
   That is what lets the BSD implementation be compiled and run on every
   commit by a machine that is not a BSD; it is a test build, not a
   recommendation. */
#if defined(CF_WAKE_KQUEUE) && CF_WAKE_KQUEUE
#define CF_POSIX_WAKE 2
#elif defined(__linux__)
#define CF_POSIX_WAKE 1
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__NetBSD__) ||             \
    defined(__OpenBSD__) || defined(__DragonFly__)
#define CF_POSIX_WAKE 2
#else
#define CF_POSIX_WAKE 0
#endif

#if CF_POSIX_WAKE == 1
#include <sys/inotify.h>
#elif CF_POSIX_WAKE == 2
#include <errno.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/event.h>
#include <time.h>
#include <unistd.h>
#endif

/* Not C89, which is the whole reason this file exists. Declared here
   rather than pulled in from unistd.h so the translation unit stays
   readable about exactly what it is reaching for. */
extern char** environ;

const char* cf_platform_name(void) {
    return "posix";
}

cf_bool cf_platform_has_environ(void) {
    return CF_TRUE;
}

cf_bool cf_platform_has_dir_list(void) {
    return CF_TRUE;
}

cf_bool cf_platform_has_wide_args(void) {
    /* Arguments are already UTF-8 here, so there is nothing to widen
       and nothing that could have been lost. */
    return CF_FALSE;
}

char* const* cf_platform_environ(void) {
    return (char* const*)environ;
}

/* A descriptor (D-123). A connected stream socket the program's own loop
   accepted; wasi has neither poll nor sockets. */
#if !defined(__wasi__)

cf_bool cf_platform_has_fd_io(void) {
    return CF_TRUE;
}

cf_bool cf_platform_fd_is_socket(int fd) {
    int       type = 0;
    socklen_t len  = (socklen_t)sizeof type;
    return (getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &len) == 0) ? CF_TRUE : CF_FALSE;
}

int cf_platform_fd_nonblock(int fd, int on) {
    int flags = fcntl(fd, F_GETFL, 0);
    int was;
    if (flags < 0) {
        return -1;
    }
    was = ((flags & O_NONBLOCK) != 0) ? 1 : 0;
    if (was != ((on != 0) ? 1 : 0)) {
        flags = (on != 0) ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK);
        if (fcntl(fd, F_SETFL, flags) < 0) {
            return -1;
        }
    }
    return was;
}

/* poll's wait in milliseconds: negative waits for ever, and what an int
   cannot hold is the longest it can. */
static int fd_wait_ms(long timeout_ms) {
    if (timeout_ms < 0) {
        return -1;
    }
    return (timeout_ms > 2147483647L) ? 2147483647 : (int)timeout_ms;
}

/* 1 when `events` came, 0 on timeout, -1 on failure. */
static int fd_wait(int fd, short events, long timeout_ms) {
    struct pollfd p;
    int           r;
    p.fd      = fd;
    p.events  = events;
    p.revents = 0;
    do {
        r = poll(&p, 1, fd_wait_ms(timeout_ms));
    } while ((r < 0) && (errno == EINTR));
    if (r < 0) {
        return -1;
    }
    return (r == 0) ? 0 : 1;
}

long cf_platform_fd_read(int fd, void* buf, size_t cap, long timeout_ms) {
    for (;;) {
        int  w = fd_wait(fd, POLLIN, timeout_ms);
        long n;
        if (w < 0) {
            return -1;
        }
        if (w == 0) {
            return -2;
        }
        n = (long)read(fd, buf, cap);
        if (n >= 0) {
            return n;
        }
        if ((errno != EINTR) && (errno != EAGAIN)) {
            return -1;
        }
    }
}

cf_bool cf_platform_fd_write(int fd, const void* buf, size_t n, long timeout_ms) {
    const char* p = (const char*)buf;
#if !defined(MSG_NOSIGNAL) && defined(SO_NOSIGPIPE)
    int one = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, (socklen_t)sizeof one);
#endif
    while (n > 0u) {
        int     w = fd_wait(fd, POLLOUT, timeout_ms);
        ssize_t k;
        if (w <= 0) {
            return CF_FALSE;
        }
#if defined(MSG_NOSIGNAL)
        k = send(fd, p, n, MSG_NOSIGNAL);
#else
        k = send(fd, p, n, 0);
#endif
        if (k < 0) {
            if ((errno == EINTR) || (errno == EAGAIN)) {
                continue;
            }
            return CF_FALSE;
        }
        p += k;
        n -= (size_t)k;
    }
    return CF_TRUE;
}

#else /* wasi */

cf_bool cf_platform_has_fd_io(void) {
    return CF_FALSE;
}

cf_bool cf_platform_fd_is_socket(int fd) {
    (void)fd;
    return CF_FALSE;
}

int cf_platform_fd_nonblock(int fd, int on) {
    (void)fd;
    (void)on;
    return -1;
}

long cf_platform_fd_read(int fd, void* buf, size_t cap, long timeout_ms) {
    (void)fd;
    (void)buf;
    (void)cap;
    (void)timeout_ms;
    return -1;
}

cf_bool cf_platform_fd_write(int fd, const void* buf, size_t n, long timeout_ms) {
    (void)fd;
    (void)buf;
    (void)n;
    (void)timeout_ms;
    return CF_FALSE;
}

#endif /* wasi */

char* const* cf_platform_args(int argc, char* const* argv, cf_arena* arena,
                              int* out_argc) {
    (void)arena;
    *out_argc = argc;
    return argv;
}

/* A directory by what it holds. See cf_platform.h for why the
   directory's own time is not enough. */
static void posix_stamp_dir(const char* path, cf_stamp* out) {
    DIR*           d = opendir(path);
    struct dirent* e;
    char           full[CF_PLATFORM_NAME_MAX];
    struct stat    st;

    if (d == NULL) {
        return;
    }
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') {
            continue;
        }
        if ((cf_fmt(full, sizeof full, "%s/%s", path, e->d_name) >= sizeof full) ||
            (stat(full, &st) != 0)) {
            continue;
        }
        if ((cf_i64)st.st_mtime > out->mtime) {
            out->mtime = (cf_i64)st.st_mtime;
        }
        out->size += (cf_i64)st.st_size + 1;
    }
    (void)closedir(d);
}

cf_bool cf_platform_stamp(const char* path, cf_stamp* out) {
    struct stat st;

    if (out == NULL) {
        return CF_FALSE;
    }
    out->mtime   = 0;
    out->size    = 0;
    out->present = CF_FALSE;
    if ((path == NULL) || (stat(path, &st) != 0)) {
        return CF_FALSE;
    }
    out->mtime   = (cf_i64)st.st_mtime;
    out->present = CF_TRUE;
    if (S_ISDIR(st.st_mode)) {
        posix_stamp_dir(path, out);
    } else {
        out->size = (cf_i64)st.st_size;
    }
    return CF_TRUE;
}

cf_bool cf_platform_cwd(char* out, size_t cap) {
    if ((out == NULL) || (cap == 0u)) {
        return CF_FALSE;
    }
    /* Linux gives "(unreachable)/..." for a directory outside the root. */
    return ((getcwd(out, cap) != NULL) && (out[0] == '/')) ? CF_TRUE : CF_FALSE;
}

int cf_platform_path_kind(const char* path) {
    struct stat st;

    if ((path == NULL) || (stat(path, &st) != 0)) {
        return CF_PATH_NONE;
    }
    return S_ISDIR(st.st_mode) ? CF_PATH_DIR : CF_PATH_OTHER;
}

/* There is no registry here, and a source that read none would look
   like an empty one. */
cf_bool cf_platform_has_registry(void) {
    return CF_FALSE;
}

int cf_platform_registry_walk(const char* root, cf_arena* arena, cf_platform_reg_fn fn,
                              void* ctx, cf_error* err) {
    (void)arena;
    (void)fn;
    (void)ctx;
    (void)cf_error_set(err, CF_E_CAPABILITY, NULL, root,
                       "'%s' is in the Windows Registry, which exists only on Windows",
                       (root != NULL) ? root : "");
    return -1;
}

#if defined(__APPLE__) && CF_WITH_PREFERENCES

/* macOS's user defaults, through CoreFoundation: the current user's
   values on any host, the ones `defaults read <domain>` shows (D-87).
   Apple's headers are not C89, so with this option on macOS the build
   compiles this file as C99 and links the framework (CMakeLists.txt). */
#include <CoreFoundation/CoreFoundation.h>

cf_bool cf_platform_has_preferences(void) {
    return CF_TRUE;
}

typedef struct mac_prefs {
    cf_arena*           arena;
    cf_platform_pref_fn fn;
    void*               ctx;
    cf_error*           err;
    const char*         domain;
} mac_prefs;

static int mac_prefs_room(const mac_prefs* w) {
    cf_error_set(w->err, CF_E_MEMORY, NULL, w->domain, "no room to read '%s'",
                 w->domain);
    return -1;
}

/* A CFString as UTF-8 in the arena; NULL when there is no room. */
static char* mac_prefs_utf8(cf_arena* arena, CFStringRef s, size_t* out_len) {
    CFIndex cap =
        CFStringGetMaximumSizeForEncoding(CFStringGetLength(s), kCFStringEncodingUTF8) +
        1;
    char* out = (cap > 0) ? (char*)cf_arena_alloc(arena, (size_t)cap) : NULL;

    if (out == NULL || !CFStringGetCString(s, out, cap, kCFStringEncodingUTF8)) {
        return NULL;
    }
    *out_len = strlen(out);
    return out;
}

/* `parent` and `leaf` joined by '/' in the arena; `leaf` alone under the
   domain. Paths live here and not in the recursion's frames. */
static const char* mac_prefs_path(cf_arena* arena, const char* parent, const char* leaf,
                                  size_t leaflen) {
    size_t pn  = strlen(parent);
    char*  out = (char*)cf_arena_alloc(arena, pn + leaflen + 2);

    if (out == NULL) {
        return NULL;
    }
    memcpy(out, parent, pn);
    if (pn > 0) {
        out[pn++] = '/';
    }
    memcpy(out + pn, leaf, leaflen);
    out[pn + leaflen] = '\0';
    return out;
}

static int mac_prefs_emit(const mac_prefs* w, const cf_platform_pref_event* e) {
    return w->fn(w->ctx, e) ? 0 : -1;
}

static int mac_prefs_value(const mac_prefs* w, CFTypeRef v, const char* name,
                           size_t namelen, const char* path, int depth);

/* An array's members in order, each named in its path by its index. */
static int mac_prefs_array(const mac_prefs* w, CFArrayRef a, const char* path,
                           int depth) {
    CFIndex n = CFArrayGetCount(a), i;

    for (i = 0; i < n; ++i) {
        char        idx[24];
        size_t      k  = cf_fmt(idx, sizeof idx, "%U", (cf_u64)i);
        const char* at = mac_prefs_path(w->arena, path, idx, k);

        if (at == NULL) {
            return mac_prefs_room(w);
        }
        if (mac_prefs_value(w, CFArrayGetValueAtIndex(a, i), NULL, 0, at, depth) != 0) {
            return -1;
        }
    }
    return 0;
}

/* A dictionary's members by name, in byte order: the events, and the
   keys a test sees, do not depend on CFDictionary's order. An insertion
   sort over the arena's copies; a dictionary in configuration is small. */
static int mac_prefs_dict(const mac_prefs* w, CFDictionaryRef d, const char* path,
                          int depth) {
    CFIndex      n = CFDictionaryGetCount(d), i, j;
    const void** keys;
    const void** vals;
    const char** names;
    size_t*      lens;

    if (n <= 0) {
        return 0;
    }
    keys  = (const void**)cf_arena_alloc(w->arena, (size_t)n * sizeof *keys);
    vals  = (const void**)cf_arena_alloc(w->arena, (size_t)n * sizeof *vals);
    names = (const char**)cf_arena_alloc(w->arena, (size_t)n * sizeof *names);
    lens  = (size_t*)cf_arena_alloc(w->arena, (size_t)n * sizeof *lens);
    if (keys == NULL || vals == NULL || names == NULL || lens == NULL) {
        return mac_prefs_room(w);
    }
    CFDictionaryGetKeysAndValues(d, keys, vals);
    for (i = 0; i < n; ++i) {
        if (CFGetTypeID(keys[i]) != CFStringGetTypeID()) {
            cf_error_set(w->err, CF_E_KEY, NULL, w->domain,
                         "defaults %s %s: a key that is not a string", w->domain, path);
            return -1;
        }
        names[i] = mac_prefs_utf8(w->arena, (CFStringRef)keys[i], &lens[i]);
        if (names[i] == NULL) {
            return mac_prefs_room(w);
        }
    }
    for (i = 1; i < n; ++i) {
        const char* nm = names[i];
        size_t      ln = lens[i];
        const void* vv = vals[i];

        for (j = i; j > 0 && strcmp(names[j - 1], nm) > 0; --j) {
            names[j] = names[j - 1];
            lens[j]  = lens[j - 1];
            vals[j]  = vals[j - 1];
        }
        names[j] = nm;
        lens[j]  = ln;
        vals[j]  = vv;
    }
    for (i = 0; i < n; ++i) {
        const char* at = mac_prefs_path(w->arena, path, names[i], lens[i]);

        if (at == NULL) {
            return mac_prefs_room(w);
        }
        if (mac_prefs_value(w, vals[i], names[i], lens[i], at, depth) != 0) {
            return -1;
        }
    }
    return 0;
}

/* One value as an event; a dictionary or an array as its begin, its
   members one level down, and its end. */
static int mac_prefs_value(const mac_prefs* w, CFTypeRef v, const char* name,
                           size_t namelen, const char* path, int depth) {
    cf_platform_pref_event e;
    CFTypeID               t = CFGetTypeID(v);
    int                    r;

    memset(&e, 0, sizeof e);
    e.name    = name;
    e.namelen = namelen;
    e.path    = path;
    if (t == CFDictionaryGetTypeID() || t == CFArrayGetTypeID()) {
        if (depth >= CF_MAX_DEPTH) {
            cf_error_set(w->err, CF_E_SOURCE, NULL, w->domain,
                         "defaults %s: nests deeper than %d levels", w->domain,
                         CF_MAX_DEPTH);
            return -1;
        }
        e.kind =
            (t == CFDictionaryGetTypeID()) ? CF_PREF_BEGIN_DICT : CF_PREF_BEGIN_ARRAY;
        r = mac_prefs_emit(w, &e);
        if (r == 0 && e.kind == CF_PREF_BEGIN_DICT) {
            r = mac_prefs_dict(w, (CFDictionaryRef)v, path, depth + 1);
        } else if (r == 0) {
            r = mac_prefs_array(w, (CFArrayRef)v, path, depth + 1);
        }
        if (r != 0) {
            return r;
        }
        memset(&e, 0, sizeof e);
        e.kind = CF_PREF_END;
        e.path = path;
        return mac_prefs_emit(w, &e);
    }
    if (t == CFStringGetTypeID()) {
        e.kind = CF_PREF_TEXT;
        e.text = mac_prefs_utf8(w->arena, (CFStringRef)v, &e.textlen);
        if (e.text == NULL) {
            return mac_prefs_room(w);
        }
    } else if (t == CFNumberGetTypeID() && CFNumberIsFloatType((CFNumberRef)v)) {
        e.kind = CF_PREF_REAL;
        (void)CFNumberGetValue((CFNumberRef)v, kCFNumberDoubleType, &e.r);
    } else if (t == CFNumberGetTypeID()) {
        e.kind = CF_PREF_INT;
        (void)CFNumberGetValue((CFNumberRef)v, kCFNumberSInt64Type, &e.i);
    } else if (t == CFBooleanGetTypeID()) {
        e.kind = CF_PREF_BOOL;
        e.b    = CFBooleanGetValue((CFBooleanRef)v) ? CF_TRUE : CF_FALSE;
    } else {
        e.kind = CF_PREF_OTHER;
        if (t == CFDateGetTypeID()) {
            e.text = "a date";
        } else if (t == CFDataGetTypeID()) {
            e.text = "data";
        } else {
            e.text = "of another type";
        }
        e.textlen = strlen(e.text);
    }
    return mac_prefs_emit(w, &e);
}

int cf_platform_preferences_walk(const char* domain, cf_arena* arena,
                                 cf_platform_pref_fn fn, void* ctx, cf_error* err) {
    CFStringRef     app;
    CFArrayRef      keys;
    CFDictionaryRef all;
    mac_prefs       w;
    int             r;

    w.arena  = arena;
    w.fn     = fn;
    w.ctx    = ctx;
    w.err    = err;
    w.domain = (domain != NULL) ? domain : "";
    app      = (domain != NULL) ? CFStringCreateWithCString(kCFAllocatorDefault, domain,
                                                            kCFStringEncodingUTF8)
                                : NULL;
    if (app == NULL) {
        cf_error_set(err, CF_E_SOURCE, NULL, w.domain,
                     "'%s' is not a domain: it is not UTF-8", w.domain);
        return -1;
    }
    /* So that values another process wrote, `defaults` among them, are
       seen and not this process's cached copy. */
    (void)CFPreferencesAppSynchronize(app);
    keys =
        CFPreferencesCopyKeyList(app, kCFPreferencesCurrentUser, kCFPreferencesAnyHost);
    if (keys == NULL || CFArrayGetCount(keys) == 0) {
        if (keys != NULL) {
            CFRelease(keys);
        }
        CFRelease(app);
        return 1;
    }
    all = CFPreferencesCopyMultiple(keys, app, kCFPreferencesCurrentUser,
                                    kCFPreferencesAnyHost);
    CFRelease(keys);
    CFRelease(app);
    if (all == NULL) {
        cf_error_set(err, CF_E_SOURCE, NULL, w.domain,
                     "defaults %s: its values could not be read", w.domain);
        return -1;
    }
    r = mac_prefs_value(&w, all, NULL, 0, "", 0);
    CFRelease(all);
    return r;
}

#else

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
    (void)cf_error_set(err, CF_E_CAPABILITY, NULL, domain, says,
                       (domain != NULL) ? domain : "");
    return -1;
}

#endif /* user defaults */

int cf_platform_world_readable(const char* path) {
    struct stat st;

    if ((path == NULL) || (stat(path, &st) != 0)) {
        return -1;
    }
    return ((st.st_mode & S_IROTH) != 0u) ? 1 : 0;
}

/* The sidecar lock (D-227): `<dir>/.<base>.cf-lock` beside the file, kept and
   never removed, never followed through a link, taken exclusively and
   without blocking, and tried again with growing sleeps until the wait is
   spent.

   One protocol per platform, chosen when this file is built, never two:
   flock where LOCK_EX is defined (Linux, the BSDs, macOS, musl: it excludes
   descriptors opened separately in one process, survives an unrelated close
   and dies with the process), else an open-file-description lock where
   F_OFD_SETLK is defined, else the classic F_SETLK on the whole file. The
   classic lock has two faults: closing any descriptor of the file drops
   the process's locks on it, and threads of one process do not exclude each
   other (D-187). Where none exists (WASI) the lock is refused with
   CF_E_CAPABILITY. */
#if defined(__wasi__)
#define CF_LOCK_PROTO 0
#elif defined(LOCK_EX)
#define CF_LOCK_PROTO 1
#elif defined(F_OFD_SETLK)
#define CF_LOCK_PROTO 2
#elif defined(F_SETLK)
#define CF_LOCK_PROTO 3
#else
#define CF_LOCK_PROTO 0
#endif

#if CF_LOCK_PROTO != 0
/* 1 held, 0 held by another, -1 the call failed (errno says why). */
static int posix_lock_try(int fd) {
    int rc;

#if CF_LOCK_PROTO == 1
    do {
        rc = flock(fd, LOCK_EX | LOCK_NB);
    } while ((rc != 0) && (errno == EINTR));
#else
    struct flock fl;

    (void)memset(&fl, 0, sizeof fl);
    fl.l_type   = F_WRLCK;
    fl.l_whence = SEEK_SET;
    do {
#if CF_LOCK_PROTO == 2
        rc = fcntl(fd, F_OFD_SETLK, &fl);
#else
        rc = fcntl(fd, F_SETLK, &fl);
#endif
    } while (rc != 0 && errno == EINTR);
#endif
    if (rc == 0) {
        return 1;
    }
    if (errno == EAGAIN
#if EWOULDBLOCK != EAGAIN
        || errno == EWOULDBLOCK
#endif
#if CF_LOCK_PROTO == 3
        || errno == EACCES
#endif
    ) {
        return 0;
    }
    return -1;
}

/* The sidecar opened: its descriptor, or -1 with err set. */
static int posix_lock_open(const char* path, cf_error* err) {
    char        name[CF_PATH_MAX];
    struct stat st;
    mode_t      mode  = 0666;
    int         flags = O_RDWR | O_CREAT;
    int         fd;

    if (!cfi_file_lock_name(path, name, sizeof name)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot lock '%s': %s", path,
                           "no name for its lock file");
        return -1;
    }
    if (lstat(name, &st) == 0) {
        if (S_ISLNK(st.st_mode)) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "'%s' is a symbolic link",
                               name);
            return -1;
        }
        if (!S_ISREG(st.st_mode)) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, path,
                               "'%s' is not a regular file", name);
            return -1;
        }
    }
    /* Whoever may write the file may lock it. */
    if (stat(path, &st) == 0) {
        mode = (mode_t)(st.st_mode & 0666u);
    }
#if defined(O_CLOEXEC)
    flags |= O_CLOEXEC;
#endif
#if defined(O_NOFOLLOW)
    flags |= O_NOFOLLOW;
#endif
    fd = open(name, flags, mode);
    if (fd < 0) {
        const int code = errno;
        char      why[CFI_ERRNO_TEXT_MAX];

        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot lock '%s': %s", path,
                           cfi_errno_text(code, why, sizeof why));
        return -1;
    }
#if !defined(O_CLOEXEC)
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
    return fd;
}
#endif /* CF_LOCK_PROTO != 0 */

int cf_platform_lock_take(cf_lock* held, const char* path, unsigned long wait_ms,
                          cf_error* err) {
#if CF_LOCK_PROTO == 0
    (void)held;
    (void)wait_ms;
    (void)cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                       "this build has no files to lock");
    return 0;
#else
    unsigned long spent = 0, step = 1;
    int           fd, r;

    if ((held == NULL) || (path == NULL)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "no file to lock");
        return 0;
    }
    held->handle = -1;
    fd           = posix_lock_open(path, err);
    if (fd < 0) {
        return 0;
    }
    for (;;) {
        unsigned long ms;

        r = posix_lock_try(fd);
        if ((r != 0) || (spent >= wait_ms)) {
            break;
        }
        ms = (step > 100UL) ? 100UL : step;
        if (ms > (wait_ms - spent)) {
            ms = wait_ms - spent;
        }
        (void)poll(NULL, 0, (int)ms);
        spent += ms;
        step *= 2UL;
    }
    if (r == 1) {
        held->handle = (long)fd;
        return 1;
    }
    if (r == 0) {
        (void)cf_error_set(err, CF_E_BUSY, NULL, path,
                           "'%s' is busy: another writer holds its lock; try again",
                           path);
    } else {
        const int code = errno;
        char      why[CFI_ERRNO_TEXT_MAX];

        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot lock '%s': %s", path,
                           cfi_errno_text(code, why, sizeof why));
    }
    (void)close(fd);
    return 0;
#endif
}

void cf_platform_lock_give(cf_lock* held) {
#if CF_LOCK_PROTO != 0
    if ((held != NULL) && (held->handle >= 0)) {
        (void)close((int)held->handle); /* the lock goes with the descriptor */
    }
#endif
    if (held != NULL) {
        held->handle = -1;
    }
}

cf_bool cf_platform_has_private_create(void) {
    return CF_TRUE;
}

int cf_platform_create_private(const char* path, cf_error* err) {
    int fd;

    if (path == NULL) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL, "no file to create");
        return -1;
    }
    /* The mode goes in with the creation: a chmod afterwards leaves a
       window in which the file has the umask's mode. */
    fd = open(path,
              O_WRONLY | O_CREAT | O_EXCL
#ifdef O_CLOEXEC
                  | O_CLOEXEC
#endif
              ,
              0600);
    if (fd < 0) {
        const int code = errno;
        char      why[CFI_ERRNO_TEXT_MAX];

        if (code == EEXIST) {
            return 0;
        }
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot create '%s': %s", path,
                           cfi_errno_text(code, why, sizeof why));
        return -1;
    }
#ifndef O_CLOEXEC
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
    (void)close(fd);
    return 1;
}

#if !defined(__wasi__)
/* Who may change what a directory hands over (D-83). A mode is printed
   by its three octal digits, since cf_fmt has no %o. */
static const char posix_writable[] =
    "'%s' can be written by users other than its owner and root (mode "
    "0%u%u%u); a %s read as configuration must not be, or CF_ANY_WRITER "
    "must say it may";
static const char posix_stranger[] =
    "'%s' belongs to user %U, in a directory others can write to; only "
    "root, the directory's owner and this program's user (%U) may put a "
    "file there, or CF_ANY_WRITER must say anyone may";

/* Whether `gid` is the private group of user `uid`: the group of that
   user's entry in the password database. A user with no entry has no
   group of their own, and neither has one whose entry is too long for
   the buffer (ERANGE): it is not known to be the user's own. The buffer
   is in this frame, not the listing's, which already holds a path. */
static cf_bool posix_own_group(uid_t uid, gid_t gid) {
    struct passwd  pw;
    struct passwd* found = NULL;
    char           buf[512];

    if ((getpwuid_r(uid, &pw, buf, sizeof buf, &found) != 0) || (found == NULL)) {
        return CF_FALSE;
    }
    return (found->pw_gid == gid) ? CF_TRUE : CF_FALSE;
}

/* Whether a group that is not its owner's own may write to it. */
static cf_bool posix_group_writes(const struct stat* st) {
    if ((st->st_mode & S_IWGRP) == 0u) {
        return CF_FALSE;
    }
    return posix_own_group(st->st_uid, st->st_gid) ? CF_FALSE : CF_TRUE;
}

/* The refusal of a directory or a file others may write to: -2. */
static int posix_refuse(const char* path, const struct stat* st, const char* what,
                        cf_error* err) {
    unsigned mode = (unsigned)st->st_mode;

    (void)cf_error_set(err, CF_E_SOURCE, NULL, path, posix_writable, path,
                       (mode >> 6) & 7u, (mode >> 3) & 7u, mode & 7u, what);
    return -2;
}
#endif /* !__wasi__ */

/* The listing, and with `trusted` the check of D-83 in the same pass,
   so that nothing is listed once and checked again:
   1. the directory is refused when others, or a group that is not its
      owner's own, may write to it and it is not sticky;
   2. in a sticky directory they may write to, each entry as lstat
      sees it (the link, for a link) must belong to root, to the
      directory's owner or to the program's user: there nobody can
      replace another's entry;
   3. each file as stat sees it - what a link names - is refused when
      others may write to it, or a group that is not its owner's own.
   The directories on the way to a link's target are not checked. */
static int posix_dir_list(const char* path, char (*names)[CF_PLATFORM_NAME_MAX],
                          int max, cf_bool trusted, cf_error* err) {
    DIR*           d;
    struct dirent* e;
    char           full[CF_PLATFORM_NAME_MAX];
    struct stat    st;
#if !defined(__wasi__)
    struct stat lst;
    uid_t       owner  = 0;
    cf_bool     shared = CF_FALSE;
#endif
    int n = 0;

    if ((path == NULL) || (names == NULL)) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "no directory given");
        return -1;
    }
#if defined(__wasi__)
    /* No users, no pwd.h: nothing to check, as on Windows. */
    (void)trusted;
#else
    if (trusted != CF_FALSE) {
        if (stat(path, &st) != 0) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot read '%s'", path);
            return -1;
        }
        /* Shared: others, or a group that is not its owner's own, may
           write here. Sticky, that is rule 2's to judge by each entry. */
        shared = ((st.st_mode & S_IWOTH) != 0u) ? CF_TRUE : posix_group_writes(&st);
        if (shared && ((st.st_mode & S_ISVTX) == 0u)) {
            return posix_refuse(path, &st, "directory", err);
        }
        owner = st.st_uid;
    }
#endif
    d = opendir(path);
    if (d == NULL) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot read '%s'", path);
        return -1;
    }
    while ((e = readdir(d)) != NULL) {
        size_t len;
        if (e->d_name[0] == '.') {
            /* Skips . and .. and, deliberately, dotfiles: an editor's
               .swp and a package manager's .dpkg-new both land in a
               drop-in directory and neither is configuration. */
            continue;
        }
        len = strlen(e->d_name);
        if (((len + 1u) > CF_PLATFORM_NAME_MAX) ||
            (cf_fmt(full, sizeof full, "%s/%s", path, e->d_name) >= sizeof full)) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, path,
                               "a path in '%s' is too long: '%s'", path, e->d_name);
            n = -2;
            break;
        }
#if !defined(__wasi__)
        /* Rule 2: the entry itself, the link and not what it names. */
        if (shared != CF_FALSE) {
            uid_t me = geteuid();
            if (lstat(full, &lst) != 0) {
                (void)cf_error_set(err, CF_E_SOURCE, NULL, full, "cannot read '%s'",
                                   full);
                n = -2;
                break;
            }
            if ((lst.st_uid != 0u) && (lst.st_uid != owner) && (lst.st_uid != me)) {
                (void)cf_error_set(err, CF_E_SOURCE, NULL, full, posix_stranger, full,
                                   (cf_u64)lst.st_uid, (cf_u64)me);
                n = -2;
                break;
            }
        }
#endif
        /* stat, not lstat: a Kubernetes mount is links to files, and
           what counts is what a link names. Asked before anything opens
           it, because opening a FIFO waits for a writer. */
        if (stat(full, &st) != 0) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, full, "cannot read '%s'", full);
            n = -2;
            break;
        }
        if (S_ISDIR(st.st_mode)) {
            continue; /* as on Windows: a subdirectory is not a file of it */
        }
        if (!S_ISREG(st.st_mode)) {
            (void)cf_error_set(
                err, CF_E_SOURCE, NULL, full,
                "'%s' is not a file, and everything in the directory is read "
                "as one",
                full);
            n = -2;
            break;
        }
#if !defined(__wasi__)
        /* Rule 3: the file, as what a link names. */
        if (trusted && (((st.st_mode & S_IWOTH) != 0u) || posix_group_writes(&st))) {
            n = posix_refuse(full, &st, "file", err);
            break;
        }
#endif
        if (n >= max) {
            (void)cf_error_set(
                err, CF_E_SOURCE, NULL, path,
                "'%s' holds more than %d files, the most a directory may", path, max);
            n = -2;
            break;
        }
        (void)memcpy(names[n], e->d_name, len + 1u);
        ++n;
    }
    (void)closedir(d);
    return n;
}

int cf_platform_dir_list(const char* path, char (*names)[CF_PLATFORM_NAME_MAX], int max,
                         cf_error* err) {
    return posix_dir_list(path, names, max, CF_FALSE, err);
}

#if !defined(__wasi__)
/* D-83's rules on one entry `full` of the directory `up` describes: rule 2
   when others may write there, then what it names. */
static cf_bool posix_entry_trusted(const char* full, struct stat* up, cf_error* err) {
    const uid_t me = geteuid();
    struct stat st;

    if (((up->st_mode & S_IWOTH) != 0u) || posix_group_writes(up)) {
        if (lstat(full, &st) != 0) {
            return cf_error_set(err, CF_E_SOURCE, NULL, full, "cannot read '%s'", full);
        }
        if ((st.st_uid != 0u) && (st.st_uid != up->st_uid) && (st.st_uid != me)) {
            return cf_error_set(err, CF_E_SOURCE, NULL, full, posix_stranger, full,
                                (cf_u64)st.st_uid, (cf_u64)me);
        }
    }
    if (stat(full, &st) != 0) {
        return cf_error_set(err, CF_E_SOURCE, NULL, full, "cannot read '%s'", full);
    }
    if ((((st.st_mode & S_IWOTH) != 0u) || posix_group_writes(&st)) &&
        !(S_ISDIR(st.st_mode) && ((st.st_mode & S_ISVTX) != 0u))) {
        (void)posix_refuse(full, &st, S_ISDIR(st.st_mode) ? "directory" : "file", err);
        return CF_FALSE;
    }
    *up = st;
    return CF_TRUE;
}
#endif

cf_bool cf_platform_file_trusted(const char* dir, const char* path, cf_error* err) {
#if defined(__wasi__)
    (void)dir;
    (void)path;
    (void)err;
    return CF_TRUE;
#else
    const char* top = (dir[0] == '\0') ? "." : dir;
    size_t      at  = strlen(dir);
    size_t      n   = strlen(path);
    char        full[CF_PLATFORM_NAME_MAX];
    struct stat up;

    if (n >= sizeof full) {
        return cf_error_set(err, CF_E_SOURCE, NULL, path, "'%s' is too long a path",
                            path);
    }
    if (stat(top, &up) != 0) {
        return cf_error_set(err, CF_E_SOURCE, NULL, top, "cannot read '%s'", top);
    }
    while (at < n) {
        while (path[at] == '/') {
            ++at;
        }
        while ((at < n) && (path[at] != '/')) {
            ++at;
        }
        (void)memcpy(full, path, at);
        full[at] = '\0';
        if (!posix_entry_trusted(full, &up, err)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
#endif
}

cf_bool cf_platform_has_trusted_dir(void) {
#if defined(__wasi__)
    return CF_FALSE;
#else
    return CF_TRUE;
#endif
}

int cf_platform_dir_list_trusted(const char* path, char (*names)[CF_PLATFORM_NAME_MAX],
                                 int max, cf_error* err) {
#if defined(__wasi__)
    return posix_dir_list(path, names, max, CF_FALSE, err);
#else
    return posix_dir_list(path, names, max, CF_TRUE, err);
#endif
}

/* ------------------------------------------------------------------ *
 * The wait handle
 * ------------------------------------------------------------------ */

#if CF_POSIX_WAKE

typedef struct posix_target {
    char    path[CF_PLATFORM_NAME_MAX]; /* as the configuration named it */
    char    dir[CF_PLATFORM_NAME_MAX];  /* the directory that holds it */
    cf_bool direct; /* watched itself, rather than through an ancestor */
} posix_target;

struct cf_platform_wake {
    const cf_allocator* a;
    int                 fd; /* the inotify or kqueue descriptor */
    size_t              n;
    posix_target*       t;
    /* kqueue only: one open descriptor per watched directory and file,
       because a kqueue watches what it has open rather than a name. */
    int*   vfd;
    size_t nvfd;
    size_t capvfd;
};

/* One level up, in place. False at the top, where there is nowhere to
   go. "a/b" becomes "a", "a" becomes ".", "/a" becomes "/". */
static cf_bool posix_up(char* dir) {
    size_t len = strlen(dir);

    if ((len == 0u) || ((len == 1u) && ((dir[0] == '/') || (dir[0] == '.')))) {
        return CF_FALSE;
    }
    while ((len > 0u) && (dir[len - 1u] != '/')) {
        --len;
    }
    if (len == 0u) {
        (void)memcpy(dir, ".", 2);
    } else if (len == 1u) {
        dir[1] = '\0';
    } else {
        dir[len - 1u] = '\0';
    }
    return CF_TRUE;
}

/* The directory a path lives in, or the path when it is a directory. */
static cf_bool posix_dir_of(const char* path, char* out, size_t cap) {
    struct stat st;
    size_t      len = strlen(path);

    if ((len + 1u) > cap) {
        return CF_FALSE;
    }
    (void)memcpy(out, path, len + 1u);
    if ((stat(path, &st) == 0) && S_ISDIR(st.st_mode)) {
        return CF_TRUE;
    }
    if (!posix_up(out)) {
        (void)memcpy(out, ".", 2);
    }
    return CF_TRUE;
}

#endif /* CF_POSIX_WAKE */

#if CF_POSIX_WAKE == 1

/* Everything that can make a watched path different: written, replaced
   by a rename, created, removed, or the directory itself going away. */
#define POSIX_WAKE_MASK                                                                \
    (IN_CLOSE_WRITE | IN_MODIFY | IN_ATTRIB | IN_CREATE | IN_DELETE | IN_MOVED_FROM |  \
     IN_MOVED_TO | IN_DELETE_SELF | IN_MOVE_SELF)

static const char* posix_why(int e) {
    switch (e) {
    case ENOSPC:
        return "the inotify watch limit is reached";
    case EACCES:
        return "permission denied";
    case ENOMEM:
        return "the kernel is out of memory";
    default:
        return "inotify refused it";
    }
}

/* Watch the target itself, or the nearest ancestor that exists. */
static cf_bool posix_arm(cf_platform_wake* w, posix_target* t, cf_error* err) {
    char dir[CF_PLATFORM_NAME_MAX];
    int  e;

    if (inotify_add_watch(w->fd, t->dir, POSIX_WAKE_MASK) >= 0) {
        t->direct = CF_TRUE;
        return CF_TRUE;
    }
    e = errno;
    if ((e != ENOENT) && (e != ENOTDIR)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, t->dir, "cannot watch '%s': %s",
                            t->dir, posix_why(e));
    }
    t->direct = CF_FALSE;
    (void)memcpy(dir, t->dir, sizeof dir);
    while (posix_up(dir) != CF_FALSE) {
        if (inotify_add_watch(w->fd, dir, POSIX_WAKE_MASK) >= 0) {
            return CF_TRUE;
        }
        e = errno;
        if ((e != ENOENT) && (e != ENOTDIR)) {
            return cf_error_set(err, CF_E_CAPABILITY, NULL, dir,
                                "cannot watch '%s': %s", dir, posix_why(e));
        }
    }
    return cf_error_set(err, CF_E_CAPABILITY, NULL, t->dir,
                        "cannot watch '%s': no part of it exists", t->dir);
}

cf_bool cf_platform_has_wake(void) {
    return CF_TRUE;
}

cf_platform_wake* cf_platform_wake_open(const char* const* paths, size_t n,
                                        const cf_allocator* a, cf_error* err) {
    cf_platform_wake* w;
    size_t            i;

    if ((a == NULL) || (a->alloc == NULL)) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no allocator to watch with");
        return NULL;
    }
    /* One block: the targets follow the header, whose size is already a
       multiple of the stricter alignment of the two. */
    w = (cf_platform_wake*)a->alloc(a->ctx, sizeof *w + (n * sizeof(posix_target)));
    if (w == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room to watch %u path(s)",
                           (unsigned)n);
        return NULL;
    }
    {
        void* rest = w + 1;
        w->t       = (posix_target*)rest;
    }
    w->a      = a;
    w->n      = n;
    w->vfd    = NULL;
    w->nvfd   = 0;
    w->capvfd = 0;
    w->fd     = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (w->fd < 0) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                           "inotify is unavailable: %s", posix_why(errno));
        a->release(a->ctx, w);
        return NULL;
    }
    for (i = 0; i < n; ++i) {
        if ((paths[i] == NULL) ||
            !posix_dir_of(paths[i], w->t[i].dir, sizeof w->t[i].dir)) {
            (void)cf_error_set(err, CF_E_CAPABILITY, NULL, paths[i],
                               "cannot watch a path this long");
            cf_platform_wake_close(w);
            return NULL;
        }
        if (!posix_arm(w, &w->t[i], err)) {
            cf_platform_wake_close(w);
            return NULL;
        }
    }
    return w;
}

int cf_platform_wake_fd(const cf_platform_wake* w) {
    return (w != NULL) ? w->fd : -1;
}

void* cf_platform_wake_handle(const cf_platform_wake* w) {
    (void)w;
    return NULL;
}

/* Linux's NAME_MAX, the longest name an inotify record carries. Spelled
   out because <limits.h> declares it only under POSIX feature macros,
   which a strict C89 compile does not set. */
#define CF_INOTIFY_NAME_MAX 255

cf_bool cf_platform_wake_drain(cf_platform_wake* w) {
    /* Aligned for the event records the kernel writes into it, and room
       for two of the largest: the loop below reads until the queue is
       empty however small the buffer, as long as one record fits, so
       anything larger is stack spent to save a system call on a path
       that runs once per change. */
    union {
        struct inotify_event e;
        char b[2 * (sizeof(struct inotify_event) + CF_INOTIFY_NAME_MAX + 1)];
    } buf;
    cf_bool lost = CF_FALSE;
    cf_bool ok   = CF_TRUE;
    size_t  i;

    if (w == NULL) {
        return CF_FALSE;
    }
    for (;;) {
        ssize_t got = read(w->fd, buf.b, sizeof buf.b);
        size_t  at  = 0;
        if (got <= 0) {
            break; /* EAGAIN: nothing left, which is the point */
        }
        /* A watch the kernel dropped - its directory was removed or
           renamed - has to be re-armed, and the event does not say
           which target it belonged to. Re-arming is idempotent for the
           ones still watched, so all of them are. */
        while ((at + sizeof(struct inotify_event)) <= (size_t)got) {
            struct inotify_event ev;
            (void)memcpy(&ev, buf.b + at, sizeof ev);
            if ((ev.mask & (IN_IGNORED | IN_Q_OVERFLOW)) != 0u) {
                lost = CF_TRUE;
            }
            at += sizeof(struct inotify_event) + ev.len;
        }
    }
    /* A target watched through an ancestor tries for itself again: the
       level that was missing may be what just appeared. */
    for (i = 0; i < w->n; ++i) {
        if (lost || !w->t[i].direct) {
            if (!posix_arm(w, &w->t[i], NULL)) {
                ok = CF_FALSE;
            }
        }
    }
    return ok;
}

int cf_platform_wake_wait(cf_platform_wake* w, long timeout_ms) {
    struct pollfd p;
    int           ms = -1;
    int           r;

    if (w == NULL) {
        return -1;
    }
    if (timeout_ms >= 0) {
        ms = (timeout_ms > 0x7fffffffL) ? 0x7fffffff : (int)timeout_ms;
    }
    p.fd      = w->fd;
    p.events  = POLLIN;
    p.revents = 0;
    r         = poll(&p, 1, ms);
    if (r < 0) {
        /* A signal is not a failure: nothing was seen, ask again. */
        return (errno == EINTR) ? 0 : -1;
    }
    if (r == 0) {
        return 0;
    }
    return cf_platform_wake_drain(w) ? 1 : -1;
}

void cf_platform_wake_close(cf_platform_wake* w) {
    if (w == NULL) {
        return;
    }
    if (w->fd >= 0) {
        (void)close(w->fd);
    }
    w->a->release(w->a->ctx, w);
}

#elif CF_POSIX_WAKE == 2

/* kqueue watches what it has open, not a name, which shapes everything
   below. A directory's events say an entry was added, removed or
   renamed - never that a file in it was rewritten in place - so each
   file is watched as well as its directory. And a descriptor follows
   the file it was opened on: after an editor renames a new file over
   the old one, the descriptor watches the old one in the bin. So every
   drain closes everything and opens it again by name, which is a few
   system calls per watched file and is the only way to be watching what
   the names now mean.

   A change in the gap while that happens is not lost: drain, then ask,
   and cf_changed compares against the files themselves. */

/* NOTE_LINK because a directory created inside a watched one changes
   its link count, and that is how the missing level of a path arrives. */
#define KQ_VNODE_EVENTS                                                                \
    (NOTE_WRITE | NOTE_DELETE | NOTE_RENAME | NOTE_EXTEND | NOTE_ATTRIB | NOTE_LINK)

static const char* kq_why(int e) {
    switch (e) {
    case EMFILE:
    case ENFILE:
        return "too many open files: kqueue holds one per watched file";
    case EACCES:
        return "permission denied";
    case ENOMEM:
        return "the kernel is out of memory";
    default:
        return "kqueue refused it";
    }
}

/* Deleted before it is closed. A real kqueue drops a descriptor's events
   when it is closed; libkqueue cannot see a close, keeps the event, and
   attaches the next descriptor to reuse the number to the old file's
   watch - so the second drain watched nothing it named. Saying it
   explicitly is correct on both. */
static void kq_close_all(cf_platform_wake* w) {
    size_t i;
    for (i = 0; i < w->nvfd; ++i) {
        struct kevent ev;
        EV_SET(&ev, (uintptr_t)w->vfd[i], EVFILT_VNODE, EV_DELETE, 0, 0, NULL);
        (void)kevent(w->fd, &ev, 1, NULL, 0, NULL);
        close(w->vfd[i]);
    }
    w->nvfd = 0;
}

/* 1 watched, 0 absent, -1 failed with `err` set. */
static int kq_add(cf_platform_wake* w, const char* path, cf_error* err) {
    struct kevent ev;
    int           flags = O_RDONLY;
    int           fd;

#ifdef O_EVTONLY
    /* macOS: an event-only descriptor, which does not keep the volume
       it is on from being unmounted. */
    flags = O_EVTONLY;
#endif
#ifdef O_CLOEXEC
    flags |= O_CLOEXEC;
#endif
    /* Without O_NONBLOCK, opening a FIFO in conf.d waits for a writer,
       and the watch with it. It changes nothing for a file or a
       directory. No O_NOFOLLOW: a Kubernetes mount is links, and the
       watch is on what they name. */
    flags |= O_NONBLOCK;
    fd = open(path, flags);
    if (fd < 0) {
        int e = errno;
        if (e == ENOENT || e == ENOTDIR) {
            return 0;
        }
        cf_error_set(err, CF_E_CAPABILITY, NULL, path, "cannot watch '%s': %s", path,
                     kq_why(e));
        return -1;
    }
    {
        /* Only files and directories are watched. Anything else is left
           as if absent: the listing refuses it by name when the
           directory is read, which is where it is reported. */
        struct stat st;
        if (fstat(fd, &st) != 0 || (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode))) {
            close(fd);
            return 0;
        }
    }
    if (w->nvfd == w->capvfd) {
        size_t ncap = (w->capvfd < 8) ? 8 : w->capvfd * 2;
        int*   nv   = (int*)w->a->alloc(w->a->ctx, ncap * sizeof(int));
        if (nv == NULL) {
            close(fd);
            cf_error_set(err, CF_E_MEMORY, NULL, path, "no room to watch '%s'", path);
            return -1;
        }
        if (w->nvfd > 0) {
            memcpy(nv, w->vfd, w->nvfd * sizeof(int));
        }
        if (w->vfd != NULL) {
            w->a->release(w->a->ctx, w->vfd);
        }
        w->vfd    = nv;
        w->capvfd = ncap;
    }
    EV_SET(&ev, (uintptr_t)fd, EVFILT_VNODE, EV_ADD | EV_CLEAR, KQ_VNODE_EVENTS, 0,
           NULL);
    if (kevent(w->fd, &ev, 1, NULL, 0, NULL) < 0) {
        int e = errno;
        close(fd);
        cf_error_set(err, CF_E_CAPABILITY, NULL, path, "cannot watch '%s': %s", path,
                     kq_why(e));
        return -1;
    }
    w->vfd[w->nvfd++] = fd;
    return 1;
}

/* Every file in a directory, as well as the directory: an edit in place
   inside conf.d moves nothing the directory's own events can see. */
static cf_bool kq_add_entries(cf_platform_wake* w, const char* dir, cf_error* err) {
    DIR*           d = opendir(dir);
    struct dirent* e;
    char           full[CF_PLATFORM_NAME_MAX];
    cf_bool        ok = CF_TRUE;

    if (d == NULL) {
        return CF_TRUE; /* gone since it was opened; the next drain sees why */
    }
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') {
            continue; /* skipped as the listing skips it */
        }
        if (cf_fmt(full, sizeof full, "%s/%s", dir, e->d_name) >= sizeof full) {
            continue;
        }
        if (kq_add(w, full, err) < 0) {
            ok = CF_FALSE;
            break;
        }
    }
    closedir(d);
    return ok;
}

/* Watch the target's directory, or the nearest ancestor that exists,
   and - when the directory itself is there - the target too. */
static cf_bool kq_arm(cf_platform_wake* w, posix_target* t, cf_error* err) {
    char        dir[CF_PLATFORM_NAME_MAX];
    struct stat st;
    int         r;

    memcpy(dir, t->dir, sizeof dir);
    t->direct = CF_TRUE;
    for (;;) {
        r = kq_add(w, dir, err);
        if (r < 0) {
            return CF_FALSE;
        }
        if (r > 0) {
            break;
        }
        t->direct = CF_FALSE;
        if (!posix_up(dir)) {
            return cf_error_set(err, CF_E_CAPABILITY, NULL, t->dir,
                                "cannot watch '%s': no part of it exists", t->dir);
        }
    }
    if (!t->direct || stat(t->path, &st) != 0) {
        return CF_TRUE; /* the file's arrival is the directory's event */
    }
    if (S_ISDIR(st.st_mode)) {
        return kq_add_entries(w, t->path, err);
    }
    return (kq_add(w, t->path, err) < 0) ? CF_FALSE : CF_TRUE;
}

static cf_bool kq_arm_all(cf_platform_wake* w, cf_error* err) {
    size_t  i;
    cf_bool ok = CF_TRUE;

    kq_close_all(w);
    for (i = 0; i < w->n; ++i) {
        if (!kq_arm(w, &w->t[i], err)) {
            ok  = CF_FALSE;
            err = NULL; /* the first failure is the useful one */
        }
    }
    return ok;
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
    w = (cf_platform_wake*)a->alloc(a->ctx, sizeof *w + n * sizeof(posix_target));
    if (w == NULL) {
        cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room to watch %u path(s)",
                     (unsigned)n);
        return NULL;
    }
    {
        void* rest = w + 1;
        w->t       = (posix_target*)rest;
    }
    w->a      = a;
    w->n      = n;
    w->vfd    = NULL;
    w->nvfd   = 0;
    w->capvfd = 0;
    w->fd     = kqueue();
    /* kqueue takes no flags on macOS: the descriptor is marked after (D-190). */
    if (w->fd >= 0 && fcntl(w->fd, F_SETFD, FD_CLOEXEC) != 0) {
        close(w->fd);
        w->fd = -1;
    }
    if (w->fd < 0) {
        cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "kqueue is unavailable: %s",
                     kq_why(errno));
        a->release(a->ctx, w);
        return NULL;
    }
    for (i = 0; i < n; ++i) {
        size_t len = (paths[i] != NULL) ? strlen(paths[i]) : 0;
        if (paths[i] == NULL || len + 1 > sizeof w->t[i].path ||
            !posix_dir_of(paths[i], w->t[i].dir, sizeof w->t[i].dir)) {
            cf_error_set(err, CF_E_CAPABILITY, NULL, paths[i],
                         "cannot watch a path this long");
            cf_platform_wake_close(w);
            return NULL;
        }
        memcpy(w->t[i].path, paths[i], len + 1);
    }
    if (!kq_arm_all(w, err)) {
        cf_platform_wake_close(w);
        return NULL;
    }
    return w;
}

/* On macOS and the BSDs a kqueue descriptor is readable when an event
   is pending, so it goes into an event loop like any other. libkqueue's
   is not, which is why cf_platform_wake_wait asks kevent rather than
   poll - and why the test build cannot vouch for this one call. */
int cf_platform_wake_fd(const cf_platform_wake* w) {
    return (w != NULL) ? w->fd : -1;
}

void* cf_platform_wake_handle(const cf_platform_wake* w) {
    (void)w;
    return NULL;
}

cf_bool cf_platform_wake_drain(cf_platform_wake* w) {
    struct kevent   ev[8];
    struct timespec zero;

    if (w == NULL) {
        return CF_FALSE;
    }
    zero.tv_sec  = 0;
    zero.tv_nsec = 0;
    while (kevent(w->fd, NULL, 0, ev, 8, &zero) > 0) {
    }
    return kq_arm_all(w, NULL);
}

int cf_platform_wake_wait(cf_platform_wake* w, long timeout_ms) {
    struct kevent   ev;
    struct timespec ts;
    int             r;

    if (w == NULL) {
        return -1;
    }
    if (timeout_ms >= 0) {
        ts.tv_sec  = (time_t)(timeout_ms / 1000);
        ts.tv_nsec = (long)(timeout_ms % 1000) * 1000000L;
    }
    r = kevent(w->fd, NULL, 0, &ev, 1, (timeout_ms >= 0) ? &ts : NULL);
    if (r < 0) {
        /* A signal is not a failure: nothing was seen, ask again. */
        return (errno == EINTR) ? 0 : -1;
    }
    if (r == 0) {
        return 0;
    }
    return cf_platform_wake_drain(w) ? 1 : -1;
}

void cf_platform_wake_close(cf_platform_wake* w) {
    if (w == NULL) {
        return;
    }
    kq_close_all(w);
    if (w->vfd != NULL) {
        w->a->release(w->a->ctx, w->vfd);
    }
    if (w->fd >= 0) {
        close(w->fd);
    }
    w->a->release(w->a->ctx, w);
}

#else /* no wait handle on this POSIX system */

cf_bool cf_platform_has_wake(void) {
    return CF_FALSE;
}

cf_platform_wake* cf_platform_wake_open(const char* const* paths, size_t n,
                                        const cf_allocator* a, cf_error* err) {
    (void)paths;
    (void)n;
    (void)a;
    cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                 "this platform has no change handle yet; poll cf_changed instead");
    return NULL;
}

int cf_platform_wake_fd(const cf_platform_wake* w) {
    (void)w;
    return -1;
}

void* cf_platform_wake_handle(const cf_platform_wake* w) {
    (void)w;
    return NULL;
}

cf_bool cf_platform_wake_drain(cf_platform_wake* w) {
    (void)w;
    return CF_FALSE;
}

int cf_platform_wake_wait(cf_platform_wake* w, long timeout_ms) {
    (void)w;
    (void)timeout_ms;
    return -1;
}

void cf_platform_wake_close(cf_platform_wake* w) {
    (void)w;
}

#endif /* CF_POSIX_WAKE == ... */

/* ------------------------------------------------------------------ *
 * A shared, read-only object for a child process (D-195)
 * ------------------------------------------------------------------ */

#if CF_WITH_IMAGE_SHARE && !defined(__wasi__)

#include <sys/mman.h>
#if defined(__linux__)
#include <sys/syscall.h>
#endif

/* Linux and FreeBSD 13+: an anonymous memfd and its seals. glibc and musl
   declare memfd_create, and define F_ADD_SEALS, only under _GNU_SOURCE,
   which this file does not ask for (it would change strerror_r and more),
   so on Linux the call is made by number and the constants are the
   kernel's own, as fcntl(2) and memfd_create(2) give them. FreeBSD
   declares both in its default namespace. */
#if defined(__linux__)
#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001u
#endif
#ifndef MFD_ALLOW_SEALING
#define MFD_ALLOW_SEALING 0x0002u
#endif
#ifndef F_ADD_SEALS
#define F_ADD_SEALS 1033 /* F_LINUX_SPECIFIC_BASE + 9 */
#define F_GET_SEALS 1034 /* F_LINUX_SPECIFIC_BASE + 10 */
#endif
#ifndef F_SEAL_SEAL
#define F_SEAL_SEAL 0x0001
#define F_SEAL_SHRINK 0x0002
#define F_SEAL_GROW 0x0004
#define F_SEAL_WRITE 0x0008
#endif
#if defined(SYS_memfd_create)
#define CF_SHARE_MEMFD 1
static int share_memfd(void) {
    return (int)syscall(SYS_memfd_create, "configforge",
                        MFD_CLOEXEC | MFD_ALLOW_SEALING);
}
#endif
#elif defined(__FreeBSD__) && defined(F_ADD_SEALS) && defined(MFD_ALLOW_SEALING)
#define CF_SHARE_MEMFD 1
static int share_memfd(void) {
    return memfd_create("configforge", MFD_CLOEXEC | MFD_ALLOW_SEALING);
}
#endif
#ifndef CF_SHARE_MEMFD
#define CF_SHARE_MEMFD 0
#endif

#if CF_SHARE_MEMFD
#define CF_SHARE_SEALS (F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE)
#else
/* The shm_open name's counter: process-wide, so two shares of one process
   at one millisecond differ; a clash between threads is the EEXIST the
   loop retries. */
static cf_refcount g_share_counter;
#endif

/* The object sized to `n` and filled through a writable shared mapping,
   which works on every system here (macOS's shared memory takes no
   write(2)); the mapping is gone before any seal, since F_SEAL_WRITE
   refuses while one exists. 0, or the errno. */
static int share_fill(int fd, const void* bytes, size_t n) {
    void* p;

    if (ftruncate(fd, (off_t)n) != 0) {
        return errno;
    }
    p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) {
        return errno;
    }
    memcpy(p, bytes, n);
    (void)munmap(p, n);
    return 0;
}

static cf_bool share_fail(cf_error* err, int code) {
    char why[CFI_ERRNO_TEXT_MAX];

    return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "cannot share the image: %s",
                        cfi_errno_text(code, why, sizeof why));
}

cf_bool cf_platform_share_create(const void* bytes, size_t n, long* handle,
                                 cf_error* err) {
    int fd;
    int code;

    if (handle == NULL || bytes == NULL || n == 0) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot share the image: there is nothing to share");
    }
#if CF_SHARE_MEMFD
    fd = share_memfd();
    if (fd < 0) {
        return share_fail(err, errno);
    }
    code = share_fill(fd, bytes, n);
    if (code == 0 && fcntl(fd, F_ADD_SEALS, CF_SHARE_SEALS) != 0) {
        code = errno;
    }
    if (code != 0) {
        (void)close(fd);
        return share_fail(err, code);
    }
#else
    {
        char     name[32];
        int      writer = -1;
        unsigned tries;

        for (tries = 0; tries < 8u && writer < 0; ++tries) {
            (void)cf_fmt(name, sizeof name, "/cf-%x-%x-%x",
                         (unsigned)((unsigned long)getpid() & 0xFFFFFFFFUL),
                         (unsigned)cf_ref_inc(&g_share_counter),
                         (unsigned)(cf_platform_now_ms() & 0xFFFFFFFFUL));
            writer = shm_open(name, O_CREAT | O_EXCL | O_RDWR, 0600);
            if (writer < 0 && errno != EEXIST) {
                return share_fail(err, errno);
            }
        }
        if (writer < 0) {
            return share_fail(err, EEXIST);
        }
        code = share_fill(writer, bytes, n);
        /* The handle is a second, read-only descriptor of the object, and
           the name goes at once: nobody can open it again, and the child
           has no way to write. */
        fd = (code == 0) ? shm_open(name, O_RDONLY, 0) : -1;
        if (code == 0 && fd < 0) {
            code = errno;
        }
        (void)shm_unlink(name);
        (void)close(writer);
        if (code != 0) {
            return share_fail(err, code);
        }
    }
#endif
    *handle = (long)fd;
    return CF_TRUE;
}

cf_bool cf_platform_share_map(long handle, const char** base, size_t* n,
                              cf_error* err) {
    struct stat st;
    char        why[CFI_ERRNO_TEXT_MAX];
    void*       p;
    int         fd;

    if (base == NULL || n == NULL || handle < 0 || handle > 0x7FFFFFFFL) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot map image handle %I: not a descriptor",
                            (cf_i64)handle);
    }
    fd = (int)handle;
    if (fstat(fd, &st) != 0) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot map image handle %I: %s", (cf_i64)handle,
                            cfi_errno_text(errno, why, sizeof why));
    }
#if CF_SHARE_MEMFD
    /* A read-only descriptor alone is not enough: /proc/<pid>/fd reopens
       it for writing. Only the seals say nobody can change it. */
    {
        int seals = fcntl(fd, F_GET_SEALS);

        if (seals < 0 || (seals & CF_SHARE_SEALS) != CF_SHARE_SEALS) {
            return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                                "cannot map image handle %I: it is not a sealed image",
                                (cf_i64)handle);
        }
    }
#else
    {
        int flags = fcntl(fd, F_GETFL);

        if (flags < 0 || (flags & O_ACCMODE) != O_RDONLY) {
            return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                                "cannot map image handle %I: it can be written",
                                (cf_i64)handle);
        }
    }
#endif
    if (st.st_size <= 0) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot map image handle %I: it is empty", (cf_i64)handle);
    }
    p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "cannot map image handle %I: %s", (cf_i64)handle,
                            cfi_errno_text(errno, why, sizeof why));
    }
    *base = (const char*)p;
    *n    = (size_t)st.st_size;
    return CF_TRUE;
}

void cf_platform_share_unmap(const char* base, size_t n) {
    /* munmap takes a void*, the mapping is read-only: a union says so
       without a cast that drops const. */
    union {
        const char* in;
        void*       out;
    } p;

    if (base != NULL && n > 0) {
        p.in = base;
        (void)munmap(p.out, n);
    }
}

void cf_platform_share_close(long handle) {
    if (handle >= 0 && handle <= 0x7FFFFFFFL) {
        (void)close((int)handle);
    }
}

#else /* !CF_WITH_IMAGE_SHARE, or WASI, which has no shared mapping */

#if CF_WITH_IMAGE_SHARE
static const char posix_no_share[] =
    "this platform cannot share an image; write it to a private file "
    "(cf_platform_create_private) and pass the path";
#else
static const char posix_no_share[] =
    "an image shared with a child process, and this build was compiled without "
    "CF_WITH_IMAGE_SHARE";
#endif

cf_bool cf_platform_share_create(const void* bytes, size_t n, long* handle,
                                 cf_error* err) {
    (void)bytes;
    (void)n;
    if (handle != NULL) {
        *handle = -1L; /* a refusal leaves no handle to close */
    }
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "%s", posix_no_share);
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
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL, "%s", posix_no_share);
}

void cf_platform_share_unmap(const char* base, size_t n) {
    (void)base;
    (void)n;
}

void cf_platform_share_close(long handle) {
    (void)handle;
}

#endif /* CF_WITH_IMAGE_SHARE */

#endif /* CF_PLATFORM_POSIX */
