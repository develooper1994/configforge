/*
 * out_file.c - the file a tool's --out names (out_file.h). C89.
 */
#if !defined(_WIN32) && !defined(CF_PLATFORM_NONE)
#define _POSIX_C_SOURCE 200112L /* NOLINT(bugprone-reserved-identifier) */
#define OUT_POSIX 1
#endif

#include "out_file.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#if defined(OUT_POSIX)
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#elif defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <windows.h>
#endif

/* The room cf_file_replace's temporary name needs beside the path. */
#define OUT_TEMP_ROOM (sizeof "..cf-tmp-99")

/* `path` into the `room` bytes at `to`, when a temporary name has room beside
   it too. */
static int out_fits(const char* path, char* to, size_t room) {
    const size_t n = strlen(path);

    if (n + OUT_TEMP_ROOM > room) {
        return 0;
    }
    memcpy(to, path, n + 1u);
    return 1;
}

#if defined(OUT_POSIX)

/* The file `path` stands for, in `to`: 1 to replace it, 0 to write through
   `path` as it is. A name under /proc or /dev/fd is an open descriptor, which
   is written and not replaced: /dev/stdout leads to one. */
static int out_target(const char* path, char* to) {
    char        link[CF_PATH_MAX];
    struct stat st;
    int         hop;

    if (!out_fits(path, to, CF_PATH_MAX)) {
        return 0;
    }
    for (hop = 0; hop < 40; ++hop) {
        const char* slash;
        size_t      dir;
        ssize_t     got;

        if (strncmp(to, "/proc/", 6) == 0 || strncmp(to, "/dev/fd/", 8) == 0) {
            return 0;
        }
        if (lstat(to, &st) != 0) {
            return errno == ENOENT;
        }
        if (!S_ISLNK(st.st_mode)) {
            return S_ISREG(st.st_mode) ? 1 : 0;
        }
        got = readlink(to, link, sizeof link - 1u);
        if (got <= 0 || (size_t)got >= sizeof link - 1u) {
            return 0;
        }
        /* a relative target starts in the link's directory */
        slash     = strrchr(to, '/');
        dir       = (link[0] == '/' || slash == NULL) ? 0u : (size_t)(slash - to) + 1u;
        link[got] = '\0';
        if (!out_fits(link, to + dir, CF_PATH_MAX - dir)) {
            return 0;
        }
    }
    return 0; /* a loop, which opening it reports */
}

int out_file_same(const char* a, const char* b) {
    struct stat x;
    struct stat y;

    return stat(a, &x) == 0 && stat(b, &y) == 0 && x.st_dev == y.st_dev &&
           x.st_ino == y.st_ino;
}

#elif defined(_WIN32)

/* A handle on what `path` (UTF-8, D-15) names, for asking about it only. */
static HANDLE out_open(const char* path) {
    wchar_t wide[CF_PATH_MAX];

    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, CF_PATH_MAX) == 0) {
        return INVALID_HANDLE_VALUE;
    }
    return CreateFileW(wide, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
}

/* A link, a device and a pipe are written through: a link stays a link. */
static int out_target(const char* path, char* to) {
    DWORD  attributes;
    HANDLE h;
    DWORD  type = FILE_TYPE_DISK;

    if (!out_fits(path, to, CF_PATH_MAX) || strncmp(path, "\\\\.\\", 4) == 0) {
        return 0;
    }
    attributes = GetFileAttributesA(path);
    if (attributes != INVALID_FILE_ATTRIBUTES &&
        (attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0) {
        return 0;
    }
    h = out_open(path);
    if (h != INVALID_HANDLE_VALUE) {
        type = GetFileType(h);
        (void)CloseHandle(h);
    }
    return type == FILE_TYPE_DISK;
}

int out_file_same(const char* a, const char* b) {
    BY_HANDLE_FILE_INFORMATION x;
    BY_HANDLE_FILE_INFORMATION y;
    HANDLE                     h    = out_open(a);
    HANDLE                     k    = out_open(b);
    int                        same = 0;

    if (h != INVALID_HANDLE_VALUE && k != INVALID_HANDLE_VALUE &&
        GetFileInformationByHandle(h, &x) && GetFileInformationByHandle(k, &y)) {
        same = x.dwVolumeSerialNumber == y.dwVolumeSerialNumber &&
               x.nFileIndexHigh == y.nFileIndexHigh &&
               x.nFileIndexLow == y.nFileIndexLow;
    }
    if (h != INVALID_HANDLE_VALUE) {
        (void)CloseHandle(h);
    }
    if (k != INVALID_HANDLE_VALUE) {
        (void)CloseHandle(k);
    }
    return same;
}

#else /* no operating system: no links, and no files to compare */

static int out_target(const char* path, char* to) {
    if (!out_fits(path, to, CF_PATH_MAX)) {
        return 0;
    }
    return 1;
}

int out_file_same(const char* a, const char* b) {
    return strcmp(a, b) == 0;
}

#endif

/* The bytes into what is there, which is never removed. */
static int out_through(const char* path, const void* data, size_t size, cf_error* err) {
    FILE* f  = fopen(path, "wb");
    int   ok = 0;

    if (f != NULL) {
        ok = (size == 0 || fwrite(data, 1, size, f) == size);
        if (fclose(f) != 0) {
            ok = 0;
        }
    }
    if (ok) {
        return 0;
    }
    (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot write '%s'", path);
    return -1;
}

int out_file_write(const char* path, const void* data, size_t size, cf_error* err) {
    char to[CF_PATH_MAX];

    cf_error_clear(err);
    if (out_target(path, to)) {
        if (cf_file_replace(to, data, size, NULL, err)) {
            return 0;
        }
        if (err->code != CF_E_CAPABILITY) {
            return -1;
        }
    }
    return out_through(path, data, size, err);
}

FILE* out_file_stage(int text) {
#ifdef _WIN32
    /* tmpfile() is made in the drive's root, which needs rights there; "D"
       removes the file when it is closed. */
    FILE* f = NULL;
    int   attempt;

    /* The name is free when it is chosen, and only then: of two programs that
       run at once and choose the same one, the first to make the file has it. */
    for (attempt = 0; attempt < 100 && f == NULL; ++attempt) {
        char* name = _tempnam(NULL, "cf");
        int   fd   = -1;

        if (name != NULL) {
            fd = _open(name,
                       _O_CREAT | _O_EXCL | _O_RDWR | _O_BINARY | _O_TEMPORARY |
                           _O_SHORT_LIVED | _O_NOINHERIT,
                       _S_IREAD | _S_IWRITE);
        }
        free(name);
        if (fd >= 0) {
            f = _fdopen(fd, "w+b");
            if (f == NULL) {
                (void)_close(fd);
                break;
            }
        } else if (errno != EEXIST) {
            break;
        }
    }
    if (f != NULL && text) {
        (void)_setmode(_fileno(f), _O_TEXT);
    }
    return f;
#else
    (void)text;
    return tmpfile();
#endif
}

int out_file_commit(FILE* stage, const char* path, cf_error* err) {
    char* data = NULL;
    long  size = -1;
    int   rc   = -1;

    cf_error_clear(err);
    if (fflush(stage) == 0 && !ferror(stage)) {
#ifdef _WIN32
        (void)_setmode(_fileno(stage), _O_BINARY);
#endif
        if (fseek(stage, 0L, SEEK_END) == 0) {
            size = ftell(stage);
        }
        if (size >= 0 && fseek(stage, 0L, SEEK_SET) == 0) {
            data = (char*)malloc((size_t)size + 1u);
        }
    }
    if (data != NULL && fread(data, 1, (size_t)size, stage) == (size_t)size) {
        rc = out_file_write(path, data, (size_t)size, err);
    } else {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "cannot write '%s'", path);
    }
    free(data);
    (void)fclose(stage);
    return rc;
}
