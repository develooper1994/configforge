/*
 * many_files.c - many small files, the conf.d case (F-7). Not a test.
 *
 *   cf_many_files make  <dir> [n]   n INI files of 200 to 4096 bytes
 *   cf_many_files read  <dir> [n]   each file's bytes read (cf_blob_file)
 *   cf_many_files load  <dir> [n]   each file loaded into a configuration
 *   cf_many_files write <dir> [n]   n files written by cf_file_replace
 *   cf_many_files batch <dir> [n]   the same, the directory synced once
 *
 * n is 1000 unless given. The program times nothing: the system calls of
 * a load, and above all a replace's syncs, are wall time, which clock()
 * does not count. It is run under hyperfine for wall time and under
 * `strace -c -f` for the system calls' share:
 *
 *   hyperfine 'cf_many_files read D' 'cf_many_files load D'
 *   strace -c -f cf_many_files load D
 *
 * A load is a read and a parse, so the parse is load less read. `make`
 * is the setup, not a measurement. The files are the same on every run:
 * the sizes and the keys come from a fixed sequence.
 */
#include <configforge/configforge.h>
#include <configforge/cf_file.h>
#include <configforge/cf_serialize.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MANY_DEFAULT 1000ul
#define MANY_MIN 200u
#define MANY_MAX 4096u

static char g_path[4096];
static char g_text[MANY_MAX + 128u];

/* The next number of a fixed linear congruential sequence (the constants
   of Numerical Recipes): the same files on every machine. */
static unsigned long next(unsigned long* s) {
    *s = (*s * 1664525ul + 1013904223ul) & 0xfffffffful;
    return *s;
}

static const char* name_of(const char* dir, const char* stem, unsigned long i) {
    size_t n = strlen(dir);

    if (n > sizeof g_path - 32u) {
        fprintf(stderr, "cf_many_files: directory name too long\n");
        return NULL;
    }
    (void)memcpy(g_path, dir, n);
    (void)sprintf(g_path + n, "/%s%05lu.ini", stem, i);
    return g_path;
}

/* One file's text: a section of its own and lines of key = value until
   the size drawn from the sequence, between MANY_MIN and MANY_MAX. */
static size_t text_of(unsigned long i, unsigned long* s) {
    size_t want = MANY_MIN + (size_t)(next(s) % (MANY_MAX - MANY_MIN + 1u));
    size_t n    = (size_t)sprintf(g_text, "[unit%05lu]\n", i);
    int    k    = 0;

    while (n < want) {
        n += (size_t)sprintf(g_text + n, "key%03d = value %08lx\n", k, next(s));
        ++k;
    }
    return n;
}

static int run_make(const char* dir, unsigned long count) {
    unsigned long s = 1ul, i;

    for (i = 0; i < count; ++i) {
        const char* path = name_of(dir, "f", i);
        size_t      n    = text_of(i, &s);
        FILE*       f;

        if (path == NULL) {
            return 2;
        }
        f = fopen(path, "wb");
        if (f == NULL || fwrite(g_text, 1u, n, f) != n || fclose(f) != 0) {
            fprintf(stderr, "cf_many_files: cannot write %s\n", path);
            return 1;
        }
    }
    printf("%lu files in %s\n", count, dir);
    return 0;
}

static int run_read(const char* dir, unsigned long count) {
    unsigned long i;
    size_t        bytes = 0;

    for (i = 0; i < count; ++i) {
        cf_error    err  = CF_ERROR_INIT;
        cf_arena*   ar   = cf_arena_new(NULL, 8192u);
        const char* path = name_of(dir, "f", i);
        cf_blob     b;

        if (ar == NULL || path == NULL) {
            cf_arena_free(ar);
            return 1;
        }
        if (!cf_blob_file(&b, ar, path, &err)) {
            fprintf(stderr, "cf_many_files: %s\n", err.message);
            cf_error_clear(&err);
            cf_arena_free(ar);
            return 1;
        }
        bytes += b.n;
        cf_arena_free(ar);
    }
    printf("%lu files read, %lu bytes\n", count, (unsigned long)bytes);
    return 0;
}

static int run_load(const char* dir, unsigned long count) {
    unsigned long i;
    size_t        keys = 0;

    for (i = 0; i < count; ++i) {
        cf_error    err  = CF_ERROR_INIT;
        const char* path = name_of(dir, "f", i);
        cf_builder* b;
        cf_config*  c;

        if (path == NULL) {
            return 2;
        }
        b = cf_build(NULL);
        (void)cf_builder_file(b, "f", CF_RANK_USER_FILE, path, "ini", 0);
        c = cf_builder_create(b, &err);
        if (c == NULL) {
            fprintf(stderr, "cf_many_files: %s\n", err.message);
            cf_error_clear(&err);
            return 1;
        }
        keys += cf_count(c);
        cf_config_free(c);
    }
    printf("%lu files loaded, %lu keys\n", count, (unsigned long)keys);
    return 0;
}

/* `batch`: every replace defers the directory's sync, and the directory
   is synced once at the end (F-7's step 2). */
static int run_write(const char* dir, unsigned long count, cf_bool batch) {
    unsigned long   s = 1ul, i;
    cf_file_options o;

    cf_file_options_init(&o);
    for (i = 0; i < count; ++i) {
        cf_error    err  = CF_ERROR_INIT;
        size_t      n    = text_of(i, &s);
        const char* path = name_of(dir, "w", i);

        if (path == NULL) {
            return 2;
        }
        if (!(batch ? cf_file_replace_deferred(path, g_text, n, &o, &err)
                    : cf_file_replace(path, g_text, n, &o, &err))) {
            fprintf(stderr, "cf_many_files: %s\n", err.message);
            cf_error_clear(&err);
            return 1;
        }
    }
    if (batch) {
        cf_error err = CF_ERROR_INIT;
        if (!cf_file_sync_directory(dir, &err)) {
            fprintf(stderr, "cf_many_files: %s\n", err.message);
            cf_error_clear(&err);
            return 1;
        }
    }
    printf("%lu files written by replace in %s\n", count, dir);
    return 0;
}

int main(int argc, char** argv) {
    unsigned long count = MANY_DEFAULT;

    if (argc < 3) {
        fprintf(stderr, "usage: cf_many_files make|read|load|write|batch <dir> [n]\n");
        return 2;
    }
    if (argc > 3) {
        count = strtoul(argv[3], NULL, 10);
    }
    if (strcmp(argv[1], "make") == 0) {
        return run_make(argv[2], count);
    }
    if (strcmp(argv[1], "read") == 0) {
        return run_read(argv[2], count);
    }
    if (strcmp(argv[1], "load") == 0) {
        return run_load(argv[2], count);
    }
    if (strcmp(argv[1], "write") == 0) {
        return run_write(argv[2], count, CF_FALSE);
    }
    if (strcmp(argv[1], "batch") == 0) {
        return run_write(argv[2], count, CF_TRUE);
    }
    fprintf(stderr, "cf_many_files: no mode '%s'\n", argv[1]);
    return 2;
}
