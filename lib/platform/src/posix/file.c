/*
 * file.c (posix) - opening a file by a UTF-8 path, and replacing one whole
 * or not at all (D-224, D-127), on POSIX. C89 plus the POSIX calls.
 *
 * Apart from posix.c so that the serialization library, which opens
 * files and calls nothing else of the platform, carries this file
 * without it (docs/Architecture.md, "Layers").
 *
 * Guarded once at the top, for the reason given in posix.c.
 */

/* Before any header, because it decides what the headers declare: lstat,
   fdopen, fileno, fchmod, fchown and clock_gettime are what glibc hides in strict
   C89 (the reason is posix.c's). O_CLOEXEC is not among them, and
   file_core asks FD_CLOEXEC of the descriptor when it is missing. */
#if (defined(__linux__) || defined(__wasi__)) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* NOLINT(bugprone-reserved-identifier) */
#endif

#include "configforge/cf_alloc.h"
#include "configforge/cf_platform_file.h"

#if CF_PLATFORM_POSIX

#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_file.h"
#include "configforge/cf_port.h"
#include "../file_prim.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* open, then fdopen, so that the descriptor is close-on-exec from its birth
   (D-190): a child another thread starts while the file is open does not
   inherit it. The mode maps as C says: r, w or a, a + for read and write,
   b ignored. Where O_CLOEXEC is not defined the flag is set by fcntl right
   after the open, and a window of two calls remains. */
void* cf_platform_fopen(const char* path, const char* mode) {
    int   flags;
    int   fd;
    FILE* f;

    /* Paths are bytes here, and UTF-8 bytes are a path like any other. */
    if ((path == NULL) || (mode == NULL)) {
        return NULL;
    }
    switch (mode[0]) {
    case 'r':
        flags = O_RDONLY;
        break;
    case 'w':
        flags = O_WRONLY | O_CREAT | O_TRUNC;
        break;
    case 'a':
        flags = O_WRONLY | O_CREAT | O_APPEND;
        break;
    default:
        return NULL;
    }
    if (strchr(mode, '+') != NULL) {
        flags = (flags & ~(O_RDONLY | O_WRONLY)) | O_RDWR;
    }
#if defined(O_CLOEXEC)
    flags |= O_CLOEXEC;
#endif
    fd = open(path, flags, 0666);
    if (fd < 0) {
        return NULL;
    }
#if !defined(O_CLOEXEC)
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
    f = fdopen(fd, mode);
    if (f == NULL) {
        (void)close(fd);
    }
    return f;
}

cf_bool cf_platform_has_files(void) {
    return CF_TRUE;
}

/* The stamp of an open file that has a size. A pipe, a device and what /proc makes
   have none, and are read as a stream. */
static cf_bool slurp_stamp(int fd, cf_stamp* out, cf_bool* steady) {
    struct stat st;

    *steady = ((fstat(fd, &st) == 0) && S_ISREG(st.st_mode)) ? CF_TRUE : CF_FALSE;
    if ((*steady == CF_FALSE) || (st.st_size <= 0)) {
        return CF_FALSE;
    }
    out->mtime   = (cf_i64)st.st_mtime;
    out->size    = (cf_i64)st.st_size;
    out->present = CF_TRUE;
    return CF_TRUE;
}

/* At most `cap` bytes, fewer at the end of the file; -1 for an error. */
static long slurp_read(int fd, char* buf, size_t size, size_t cap) {
    size_t len = 0u;

    /* A read asks for one byte more than the size, so one that gives the size
       has seen the end. */
    while ((len < cap) && (len != size)) {
        const ssize_t got = read(fd, &buf[len], cap - len);

        if (got > 0) {
            len += (size_t)got;
        } else if (got == 0) {
            break;
        } else if (errno != EINTR) {
            return -1;
        } else {
            /* a signal: again */
        }
    }
    return (long)len;
}

cf_bool cfi_platform_slurp(const char* path, cf_arena* ar, void (*between)(void* user),
                           void* user, cfi_slurp* out) {
    /* A size beyond it is left to the stream: a read of more than 2 GiB is cut. */
    const cf_i64 most  = 0x3FFFFFFF;
    int          flags = O_RDONLY;
    cf_bool      ok    = CF_FALSE;
    cf_bool      begun = CF_FALSE;
    int          fd;

    out->rest   = NULL;
    out->steady = CF_FALSE;

#if defined(O_CLOEXEC)
    flags |= O_CLOEXEC;
#endif
    fd = (path != NULL) ? open(path, flags) : -1;
    if (fd < 0) {
        return CF_FALSE;
    }
#if !defined(O_CLOEXEC)
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
    if ((slurp_stamp(fd, &out->before, &out->steady) != CF_FALSE) &&
        (out->before.size <= most)) {
        const size_t size = (size_t)out->before.size;
        char*        buf  = (char*)cf_arena_alloc(ar, size + 2u);

        if (between != NULL) {
            between(user);
        }
        if (buf != NULL) {
            const long got = slurp_read(fd, buf, size, size + 1u);

            begun = CF_TRUE;
            if (got >= 0) {
                buf[got] = '\0';
                out->p   = buf;
                out->n   = (size_t)got;
                ok       = slurp_stamp(fd, &out->after, &out->steady);
                if (out->n > size) {
                    out->after.size = -1; /* it grew, whatever the stamp says */
                }
            }
        }
    }
    if (begun == CF_FALSE) {
        out->rest = (void*)fdopen(fd, "rb");
    }
    if (out->rest == NULL) {
        (void)close(fd);
    }
    return ok;
}

unsigned long cf_platform_now_ms(void) {
#if defined(CLOCK_MONOTONIC)
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        return ((unsigned long)ts.tv_sec * 1000UL) +
               (unsigned long)(ts.tv_nsec / 1000000L);
    }
#endif
    return (unsigned long)-1;
}

/* The one sync of a file's bytes, for a replace's temporary and for
   cf_file_writer_sync (F-6). On macOS fsync leaves the bytes in the
   drive's cache, and F_FULLFSYNC is what reaches the medium; a file system
   that does not implement it gets fsync. Other errors are returned to
   the caller so a failed flush cannot be reported as a successful one.
   Elsewhere fsync. The directory sync after rename is unchanged.

   No fdatasync: the card kept it only at 10% faster than fsync, and it
   measured within the noise (docs/Maintaining.md, "Measured"). A
   replace's temporary is a new file whose size changes, and a size change
   makes fdatasync commit the metadata as fsync does, so nothing was there
   to save. */
cf_bool cfi_file_sync(void* stream) {
    int fd = fileno((FILE*)stream);

#if defined(__APPLE__) && defined(F_FULLFSYNC)
    if (fcntl(fd, F_FULLFSYNC) == 0) {
        return CF_TRUE;
    }
    /* Match XNU's unsupported-ioctl cases for sync commands. In
       particular, do not let a second call hide EIO or ENOSPC. */
    if (errno != ENOTTY && errno != ENOTSUP && errno != EINVAL
#if EOPNOTSUPP != ENOTSUP
        && errno != EOPNOTSUPP
#endif
    ) {
        return CF_FALSE;
    }
#endif
    return (fsync(fd) == 0) ? CF_TRUE : CF_FALSE;
}

cf_bool cfi_file_sync_dir(const char* dir, char* why, size_t cap) {
    int         fd;
    int         ok;
    struct stat st;
    int         flags = O_RDONLY | O_NONBLOCK;

#ifdef O_DIRECTORY
    flags |= O_DIRECTORY;
#endif
#if defined(O_CLOEXEC)
    flags |= O_CLOEXEC;
#endif
    fd = open(dir, flags);
    if (fd < 0) {
        (void)cfi_file_why(why, cap);
        return CF_FALSE;
    }
#if !defined(O_CLOEXEC)
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
    if (fstat(fd, &st) != 0) {
        (void)cfi_file_why(why, cap);
        (void)close(fd);
        return CF_FALSE;
    }
    if (!S_ISDIR(st.st_mode)) {
        (void)cf_fmt(why, cap, "not a directory");
        (void)close(fd);
        return CF_FALSE;
    }
    ok = (fsync(fd) == 0) ? 1 : 0;
    if (!ok) {
        (void)cfi_file_why(why, cap);
    }
    (void)close(fd);
    return ok ? CF_TRUE : CF_FALSE;
}

const char* cfi_file_why(char* buf, size_t cap) {
    return cfi_file_why_stdio(buf, cap);
}

unsigned cf_platform_write_steps(void) {
    return 6u;
}

/* What file_core has made so far, for its one exit that undoes it. */
typedef struct replace_state {
    FILE* fp;      /* the temporary's stream while it is open */
    int   made;    /* the temporary exists */
    int   raw;     /* `why` is the whole message, not the reason of a "cannot write" */
    int   changed; /* the guard found the file no longer as it was read */
    const cfi_file_guard* guard; /* NULL: no check */
    char                  tmp[CF_PATH_MAX];
    char why[256]; /* a reason, or a message that names the path (cut to fit: the error
                      carries the path whole) */
} replace_state;

/* A step that was told to fail. */
static int file_injected(replace_state* x, unsigned step) {
    (void)cf_fmt(x->why, sizeof x->why, "injected failure at step %u", step);
    return 0;
}

/* A step whose system call failed: errno says why. */
static int file_failed(replace_state* x) {
    (void)cfi_file_why(x->why, sizeof x->why);
    return 0;
}

/* The guard's answer: the file is absent (no `expect`) or holds `expect`. */
static int file_unchanged(const cfi_file_guard* g, const char* path) {
    struct stat st;

    if (g->between != NULL) {
        g->between(g->user);
    }
    if (g->expect == NULL) {
        return ((lstat(path, &st) != 0) && (errno == ENOENT)) ? 1 : 0;
    }
    return cfi_file_holds(path, g->expect, g->expect_size) ? 1 : 0;
}

/* The file's name given to the temporary. Where no file is expected, only if
   no entry has that name (link): the guard's check leaves a gap that this
   closes. No hard links (FAT, some mounts; for the test, `fail_at` one past
   the last step) is a failure to a caller that asked for a new file only,
   and a rename after the check to the others. */
static int file_publish(replace_state* x, const char* path, unsigned fail_at) {
    if ((x->guard != NULL) && (x->guard->expect == NULL)) {
        int rc = -1;

        errno = EPERM;
        if (fail_at != 7u) {
            rc = link(x->tmp, path);
        }
        if (rc == 0) {
            (void)unlink(x->tmp);
            return 1;
        }
        if (errno == EEXIST) {
            x->changed = 1;
            return 0;
        }
        if (x->guard->only_new) {
            return file_failed(x);
        }
    }
    return (rename(x->tmp, path) == 0) ? 1 : file_failed(x);
}

/* fchown: WASI has none, and glibc hides it when the program that compiles
   this file asked for a POSIX before 2008. */
#if !defined(__wasi__) &&                                                              \
    (!defined(__linux__) || (defined(_POSIX_C_SOURCE) && _POSIX_C_SOURCE >= 200809L))
#define FILE_GIVES 1
#else
#define FILE_GIVES 0
#endif

static cf_bool file_give(int fd, uid_t uid, gid_t gid) {
#if FILE_GIVES
    return (fchown(fd, uid, gid) == 0) ? CF_TRUE : CF_FALSE;
#else
    (void)fd;
    (void)uid;
    (void)gid;
    return CF_FALSE;
#endif
}

/* fchmod: WASI has none either, nor a mode to change. */
static int file_mode(int fd, mode_t mode) {
#if defined(__wasi__)
    (void)fd;
    (void)mode;
    return 0;
#else
    return fchmod(fd, mode);
#endif
}

/* The temporary given the original's group, mode and owner, in that order: once
   it is another's, only CAP_FOWNER may change its mode, and a program may have
   CAP_CHOWN without it. A program that may not give the file away keeps it as
   its own, and then the bits that were someone else's are not passed on: the
   group's when the group differs, and set-user-ID when the owner does. */
static CF_NOINLINE int file_as_original(int fd, const struct stat* old) {
    const mode_t special = (mode_t)(S_ISUID | S_ISGID);
    mode_t       mode    = old->st_mode & 07777u;
    struct stat  now;

    if (fstat(fd, &now) != 0) {
        return -1;
    }
    if ((now.st_gid != old->st_gid) && !file_give(fd, (uid_t)-1, old->st_gid)) {
        mode &= ~(mode_t)(S_IRWXG | S_ISGID);
    }
    if (now.st_uid == old->st_uid) {
        return file_mode(fd, mode);
    }
    if (file_mode(fd, mode & ~(mode_t)S_ISUID) != 0) {
        return -1;
    }
    /* A new owner clears both bits; who may not set them again leaves them off. */
    if (file_give(fd, old->st_uid, (gid_t)-1) && ((mode & special) != 0u)) {
        (void)file_mode(fd, mode);
    }
    return 0;
}

/* Whether the owner may read and write the file, made so where it is not: a file
   system that has no modes says it is, and is not asked to change one. */
static int file_owner_rw(int fd) {
    const mode_t own = S_IRUSR | S_IWUSR;
    struct stat  st;
    int          ok = (fstat(fd, &st) == 0) ? 1 : 0;

    if ((ok != 0) && ((st.st_mode & own) != own)) {
        ok = (file_mode(fd, own) == 0) ? 1 : 0;
    }
    return ok;
}

/* The temporary made, written, synced, given the original's mode and put in
   place: 1, or 0 with x->why set and whatever it holds still to be undone.
   Steps 1 to 6 are numbered as `fail_at` counts them. */
static int file_steps(replace_state* x, const char* path, const void* data, size_t size,
                      int use_sync, const struct stat* old, int exists,
                      unsigned fail_at) {
    unsigned k;
    int      fd    = -1;
    int      flags = O_WRONLY | O_CREAT | O_EXCL;
    int      rc;
    /* The mode is the temporary's from its birth: nobody opens it between. */
    const int narrow = (exists || ((x->guard != NULL) && x->guard->owner_only)) ? 1 : 0;

    /* 1: the temporary, exclusively, so that nobody else's is ever touched */
    if (fail_at == 1u) {
        return file_injected(x, 1u);
    }
#if defined(O_CLOEXEC)
    flags |= O_CLOEXEC;
#endif
    for (k = 0u; k < 100u; ++k) {
        if (!cfi_file_temp_name(path, k, x->tmp, sizeof x->tmp)) {
            (void)cf_fmt(x->why, sizeof x->why, "'%s' is not a regular file", path);
            x->raw = 1;
            return 0;
        }
        fd = open(x->tmp, flags, (mode_t)(narrow ? 0600 : 0666));
        if ((fd >= 0) || (errno != EEXIST)) {
            break;
        }
    }
    if (fd < 0) {
        if (errno == EEXIST) {
            (void)cf_fmt(x->why, sizeof x->why,
                         "no temporary name is free next to '%s'", path);
            x->raw = 1;
            return 0;
        }
        return file_failed(x);
    }
    x->made = 1;
#if !defined(O_CLOEXEC)
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
#endif
    /* An umask that takes the owner's own bits would leave a file its owner cannot
       open; an existing file's mode is set in step 4. */
    x->fp = (exists || !narrow || file_owner_rw(fd)) ? fdopen(fd, "wb") : NULL;
    if (x->fp == NULL) {
        rc = errno;
        (void)close(fd);
        errno = rc;
        return file_failed(x);
    }

    /* 2: every byte, and out of the stream's buffer */
    if (fail_at == 2u) {
        return file_injected(x, 2u);
    }
    if (((size > 0u) && (fwrite(data, 1u, size, x->fp) != size)) ||
        (fflush(x->fp) != 0)) {
        return file_failed(x);
    }

    /* 3: the sync the options ask for (the step counts when they ask for none) */
    if (fail_at == 3u) {
        return file_injected(x, 3u);
    }
    if (use_sync && !cfi_file_sync(x->fp)) {
        return file_failed(x);
    }

    /* 4: the original's owner and mode (trivially done when there is no original) */
    if (fail_at == 4u) {
        return file_injected(x, 4u);
    }
    if (exists && (file_as_original(fileno(x->fp), old) != 0)) {
        return file_failed(x);
    }

    /* 5: the close, whose result is checked: a full disk may say so only here */
    rc    = fclose(x->fp);
    x->fp = NULL;
    if (fail_at == 5u) {
        return file_injected(x, 5u);
    }
    if (rc != 0) {
        return file_failed(x);
    }

    /* Not a step: the file is still what the caller read (D-186), checked now
       that the temporary is complete and the rename is next. */
    if ((x->guard != NULL) && !file_unchanged(x->guard, path)) {
        x->changed = 1;
        return 0;
    }

    /* 6: one rename, and the file is the new one or the old one */
    if (fail_at == 6u) {
        return file_injected(x, 6u);
    }
    if (!file_publish(x, path, fail_at)) {
        return 0;
    }
    x->made = 0;
    return 1;
}

/* After the rename, and not a step: the directory's own entry made durable.
   Every failure is ignored - the file is in place, and saying otherwise would
   tell the caller that nothing changed. `dir` is the caller's scratch (the
   temporary's name, no longer needed), so that the core's frame holds one
   path buffer, not two, under the minimal build's stack budget. */
static void file_sync_directory(const char* path, char* dir, size_t cap) {
    const char* slash = strrchr(path, '/');
    int         fd;

    if (slash == NULL) {
        dir[0] = '.';
        dir[1] = '\0';
    } else {
        size_t n = (slash == path) ? 1u : (size_t)(slash - path);
        if (n >= cap) {
            return;
        }
        (void)memcpy(dir, path, n);
        dir[n] = '\0';
    }
    fd = open(dir, O_RDONLY);
    if (fd >= 0) {
        (void)fsync(fd);
        (void)close(fd);
    }
}

/* What a replace reads of its options, kept out of file_core's frame,
   which the minimal build's stack budget holds to 1024 bytes: 1 to sync
   before the rename, 0 not, -1 refused. */
static CF_NOINLINE int file_policy(const cf_file_options* o, const char* path,
                                   cf_error* err) {
    cf_file_options r;

    if (!cfi_file_options(o, &r, path, err)) {
        return -1;
    }
    /* The layer's own is a sync before the rename; one write makes "every"
       and "each" the same as it. */
    return (r.sync != CF_SYNC_PLATFORM) ? 1 : 0;
}

/* The static core of cf_platform_write_file_with and ..._if_with: 1, 0, or -1
   when the guard found the file changed. */
static int file_core(const char* path, const void* data, size_t size,
                     const cf_file_options* o, unsigned fail_at,
                     const cfi_file_guard* guard, cf_bool defer, cf_error* err) {
    replace_state x;
    struct stat   st;
    int           exists = 0;
    int           use_sync;

    cf_error_clear(err);
    if ((path == NULL) || (path[0] == '\0') || ((data == NULL) && (size > 0u))) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "no file to write");
        return 0;
    }
    use_sync = file_policy(o, path, err);
    if (use_sync < 0) {
        return 0;
    }

    /* What is there: a link is the caller's to follow, a directory or a
       device is not ours to replace, and no file at all is fine. */
    if (lstat(path, &st) == 0) {
        if (S_ISLNK(st.st_mode)) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, path,
                               "'%s' is a symbolic link; write the file it points to",
                               path);
            return 0;
        }
        if (!S_ISREG(st.st_mode)) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, path,
                               "'%s' is not a regular file", path);
            return 0;
        }
        exists = 1;
    } else if (errno != ENOENT) {
        (void)cfi_file_why(x.why, sizeof x.why);
        (void)cfi_file_fail(err, path, x.why);
        return 0;
    } else {
        /* every other case needs nothing */
    }

    x.fp      = NULL;
    x.made    = 0;
    x.raw     = 0;
    x.changed = 0;
    x.guard   = guard;
    x.tmp[0]  = '\0';
    x.why[0]  = '\0';
    if (file_steps(&x, path, data, size, use_sync, &st, exists, fail_at)) {
        if (use_sync && !defer) {
            file_sync_directory(path, x.tmp, sizeof x.tmp);
        }
        return 1;
    }

    /* Undo: the stream, then the temporary; the old file was never touched. */
    if (x.fp != NULL) {
        (void)fclose(x.fp);
    }
    if (x.made) {
        (void)unlink(x.tmp);
    }
    if (x.changed) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path,
                           "'%s' changed while it was written", path);
        return -1;
    }
    if (x.raw) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "%s", x.why);
    } else {
        (void)cfi_file_fail(err, path, x.why);
    }
    return 0;
}

int cf_platform_write_file_with(const char* path, const void* data, size_t size,
                                const cf_file_options* o, unsigned  fail_at,
                                void (*on_retry)(void* user), void* user,
                                cf_error* err) {
    /* The retry of the rename is Windows's: a rename over an open file
       succeeds here. */
    (void)on_retry;
    (void)user;
    return file_core(path, data, size, o, fail_at, NULL, CF_FALSE, err);
}

cf_bool cfi_file_replace_deferred(const char* path, const void* data, size_t size,
                                  const cf_file_options* o, cf_error* err) {
    return (file_core(path, data, size, o, 0u, NULL, CF_TRUE, err) == 1) ? CF_TRUE
                                                                         : CF_FALSE;
}

int cf_platform_write_file_if_with(const char* path, const void* data, size_t size,
                                   const void* expect, size_t expect_size,
                                   const cf_file_options* o, cf_bool owner_only,
                                   unsigned fail_at, void (*between)(void* user),
                                   void* user, cf_error* err) {
    cfi_file_guard g;

    g.expect      = expect;
    g.expect_size = expect_size;
    g.between     = between;
    g.user        = user;
    g.only_new    = 0;
    g.owner_only  = owner_only;
    return file_core(path, data, size, o, fail_at, &g, CF_FALSE, err);
}

int cf_platform_write_file_new(const char* path, const void* data, size_t size,
                               const cf_file_options* o, unsigned fail_at,
                               cf_error* err) {
    cfi_file_guard g;

    g.expect      = NULL;
    g.expect_size = 0u;
    g.between     = NULL;
    g.user        = NULL;
    g.only_new    = 1;
    g.owner_only  = CF_FALSE;
    return file_core(path, data, size, o, fail_at, &g, CF_FALSE, err);
}

int cfi_file_write_private(const char* path, const void* data, size_t size,
                           const cf_file_options* o, cf_bool only_new, cf_error* err) {
    cfi_file_guard g;
    struct stat    st;
    int            done = -1;

    g.expect      = NULL;
    g.expect_size = 0u;
    g.between     = NULL;
    g.user        = NULL;
    g.only_new    = (only_new != CF_FALSE) ? 1 : 0;
    g.owner_only  = CF_TRUE;
    if ((only_new != CF_FALSE) || (stat(path, &st) != 0)) {
        done = file_core(path, data, size, o, 0u, &g, CF_FALSE, err);
    }
    if ((done == -1) && (only_new == CF_FALSE)) {
        /* There, or made by another since: its mode is its own. */
        done = file_core(path, data, size, o, 0u, NULL, CF_FALSE, err);
    }
    return done;
}

#endif /* CF_PLATFORM_POSIX */
