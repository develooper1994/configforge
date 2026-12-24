/*
 * train.c - `configforge codec train`: a zstd dictionary made from files of one
 * kind (Y-49), for cf_zstd_dictionary (Y-23-m, D-204). libzstd makes it; the
 * files are its samples, as their bytes are. C89.
 */

#include "codec.h"

#include "../out_file.h"
#include "configforge/cf_build_options.h"

#include <stdio.h>
#include <string.h>

#if CF_WITH_COMPRESS && CF_WITH_ZSTD

#include "configforge/cf_compress.h"
#include "configforge/cf_port.h"
#include "../say.h"

#include <stdlib.h>
#include <zdict.h>
#include <zstd.h>

#define TR_SIZE 4096u /* a dictionary's size when none is given */
#define TR_LEAST 256u /* ZDICT_DICTSIZE_MIN */
#define TR_BYTES_MAX ((size_t)256u << 20)
#define TR_LEVEL 19

typedef struct tr_set {
    unsigned char* bytes; /* the samples, one after another */
    size_t         n;
    size_t         cap;
    size_t*        size; /* of each */
    unsigned       count;
} tr_set;

static int tr_usage(void) {
    fputs("codec: train <file>... --out <file> [--size <bytes>]\n", stderr);
    return 2;
}

static int tr_no_room(void) {
    fputs("codec: out of memory\n", stderr);
    return 2;
}

/* A size in bytes, TR_LEAST to CF_UNPACK_DICT_MAX. */
static cf_bool tr_size(const char* text, size_t* out) {
    size_t      n = 0u;
    const char* p = text;

    while (*p >= '0' && *p <= '9' && n <= CF_UNPACK_DICT_MAX) {
        n = n * 10u + (size_t)(*p - '0');
        ++p;
    }
    *out = n;
    return (cf_bool)(p != text && *p == '\0' && n >= TR_LEAST &&
                     n <= CF_UNPACK_DICT_MAX);
}

/* The file at `path` after the samples there are. An empty one is none. */
static int tr_add(tr_set* s, const char* path) {
    cf_arena* ar  = cf_arena_new(NULL, 0);
    cf_error  err = CF_ERROR_INIT;
    cf_blob   blob;
    int       rc = 0;

    if (ar == NULL) {
        return tr_no_room();
    }
    if (!cf_blob_file(&blob, ar, path, &err)) {
        fprintf(stderr, "codec: cannot read %s\n", path);
        cf_error_clear(&err);
        rc = 2;
    } else if (blob.n > TR_BYTES_MAX - s->n) {
        fprintf(stderr, "codec: %s: the files are more than %lu bytes\n", path,
                (unsigned long)TR_BYTES_MAX);
        rc = 2;
    } else if (blob.n > s->cap - s->n) {
        const size_t   cap  = (s->n + blob.n) * 2u;
        unsigned char* more = (unsigned char*)realloc(s->bytes, cap);

        if (more == NULL) {
            rc = tr_no_room();
        } else {
            s->bytes = more;
            s->cap   = cap;
        }
    }
    if (rc == 0 && blob.n > 0u) {
        memcpy(s->bytes + s->n, blob.p, blob.n);
        s->n += blob.n;
        s->size[s->count++] = blob.n;
    }
    cf_arena_free(ar);
    return rc;
}

/* What the samples take packed one by one, with `dict` and without: what the
   dictionary is worth. False when that cannot be told. */
static cf_bool tr_worth(const tr_set* s, const void* dict, size_t dict_n, size_t* with,
                        size_t* without) {
    const size_t   cap = ZSTD_compressBound(s->n);
    unsigned char* out = (unsigned char*)malloc(cap);
    ZSTD_CCtx*     c   = ZSTD_createCCtx();
    size_t         at  = 0u;
    cf_bool        ok  = (cf_bool)(out != NULL && c != NULL);
    unsigned       i;

    *with    = 0u;
    *without = 0u;
    for (i = 0u; ok && i < s->count; ++i) {
        const size_t a = ZSTD_compress_usingDict(c, out, cap, s->bytes + at, s->size[i],
                                                 dict, dict_n, TR_LEVEL);
        const size_t b =
            ZSTD_compressCCtx(c, out, cap, s->bytes + at, s->size[i], TR_LEVEL);

        ok = (cf_bool)(!ZSTD_isError(a) && !ZSTD_isError(b));
        *with += a;
        *without += b;
        at += s->size[i];
    }
    (void)ZSTD_freeCCtx(c);
    free(out);
    return ok;
}

static int tr_make(const tr_set* s, size_t size, const char* out) {
    unsigned char* dict = (unsigned char*)malloc(size);
    cf_error       err  = CF_ERROR_INIT;
    size_t         n, with, without;
    int            rc = 0;

    if (dict == NULL) {
        return tr_no_room();
    }
    n = ZDICT_trainFromBuffer(dict, size, s->bytes, s->size, s->count);
    if (ZDICT_isError(n)) {
        fprintf(stderr,
                "codec: %u files with %lu bytes are too few or too small for a "
                "dictionary of %lu (zstd: %s); zstd advises about a hundred times "
                "its size. Nothing is written\n",
                s->count, (unsigned long)s->n, (unsigned long)size,
                ZDICT_getErrorName(n));
        rc = 1;
    } else if (out_file_write(out, dict, n, &err) != 0) {
        fprintf(stderr, "codec: cannot write %s: ", out);
        tool_line(stderr, err.message);
        cf_error_clear(&err);
        rc = 2;
    } else if (tr_worth(s, dict, n, &with, &without)) {
        fprintf(
            stderr,
            "codec: a dictionary of %lu bytes, id %u, from %u files with %lu bytes; "
            "zstd -%d packs these files to %lu bytes with it and %lu without\n",
            (unsigned long)n, ZDICT_getDictID(dict, n), s->count, (unsigned long)s->n,
            TR_LEVEL, (unsigned long)with, (unsigned long)without);
    }
    free(dict);
    return rc;
}

int codec_train(int argc, char** argv) {
    const char* out  = NULL;
    size_t      size = TR_SIZE;
    tr_set      set;
    int         a;
    int         files = 0;
    int         rc    = 0;

    memset(&set, 0, sizeof set);
    /* Every argument is a file at most. */
    set.size = (size_t*)calloc((size_t)argc + 1u, sizeof *set.size);
    if (set.size == NULL) {
        return tr_no_room();
    }
    for (a = 0; rc == 0 && a < argc; ++a) {
        if (strcmp(argv[a], "--out") == 0 && a + 1 < argc && out == NULL) {
            out = argv[++a];
        } else if (strcmp(argv[a], "--size") == 0 && a + 1 < argc) {
            if (!tr_size(argv[++a], &size)) {
                fprintf(stderr, "codec: --size takes %u to %lu bytes, not '%s'\n",
                        TR_LEAST, (unsigned long)CF_UNPACK_DICT_MAX, argv[a]);
                rc = 2;
            }
        } else if (argv[a][0] == '-') {
            rc = tr_usage();
        } else {
            ++files;
        }
    }
    if (rc == 0 && (files == 0 || out == NULL)) {
        rc = tr_usage();
    }
    for (a = 0; rc == 0 && a < argc; ++a) {
        if (strcmp(argv[a], "--out") == 0 || strcmp(argv[a], "--size") == 0) {
            ++a;
        } else if (out_file_same(argv[a], out)) {
            fprintf(stderr, "codec: %s is one of the files and --out\n", argv[a]);
            rc = 2;
        } else {
            rc = tr_add(&set, argv[a]);
        }
    }
    if (rc == 0) {
        rc = tr_make(&set, size, out);
    }
    free(set.bytes);
    free(set.size);
    return rc;
}

#else

int codec_train(int argc, char** argv) {
    (void)argc;
    (void)argv;
    fputs("codec: train needs CF_WITH_ZSTD\n", stderr);
    return 2;
}

#endif
