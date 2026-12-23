/*
 * packed.c - compressed input to `configforge codec detect`, `check` and
 * `dump` (Y-19). The document is unpacked once, as a configuration's sources
 * do it (D-200): the extension names the method, then the first bytes. The
 * serialization library knows no compression, so this file and lib/compress
 * are a static library of the program's own. C89.
 */

#include "codec.h"

#include "configforge/cf_build_options.h"

#include <stdio.h>
#include <string.h>

#if CF_WITH_COMPRESS
#include "configforge/cf_compress.h"

/* The built-in method that `path` or the bytes name. */
static const cf_unpacker* pk_find(const cf_blob* bytes, const char* path) {
    const cf_unpacker* list[2];

    list[0] = cf_gzip_unpacker();
    list[1] = cf_zstd_unpacker();
    return cf_unpack_detect(list, sizeof list / sizeof list[0],
                            (bytes != NULL) ? (const unsigned char*)bytes->p : NULL,
                            (bytes != NULL) ? bytes->n : 0, path);
}

/* "path (method)", in `ar`. */
static const char* pk_shown(const char* path, const char* method, cf_arena* ar) {
    char* p = (char*)cf_arena_alloc(ar, strlen(path) + strlen(method) + 4u);

    if (p != NULL) {
        (void)sprintf(p, "%s (%s)", path, method);
    }
    return p;
}

int codec_unpack(const char* path, cf_bool refuse, cf_arena* ar, cf_blob* blob,
                 const char** inner, const char** method) {
    const cf_unpacker* by_name = pk_find(NULL, path);
    const cf_unpacker* u       = (by_name != NULL) ? by_name : pk_find(blob, NULL);
    unsigned char*     made    = NULL;
    const char*        shown;
    cf_error           err = CF_ERROR_INIT;

    *inner  = path;
    *method = NULL;
    if (u == NULL) {
        return 0;
    }
    if (refuse) {
        fprintf(stderr, "codec: %s is compressed and --no-unpack takes none\n", path);
        return 1;
    }
    shown = pk_shown(path, u->name, ar);
    if (by_name != NULL) {
        /* The document's own name: without the last extension. */
        const size_t n    = (size_t)(strrchr(path, '.') - path);
        char*        name = (char*)cf_arena_alloc(ar, n + 1);

        if (name != NULL) {
            memcpy(name, path, n);
            name[n] = '\0';
        }
        *inner = name;
    }
    if (shown == NULL || *inner == NULL) {
        fprintf(stderr, "codec: out of memory\n");
        return 2;
    }
    if (!cf_unpack(u, NULL, (const unsigned char*)blob->p, blob->n, ar, &made, &blob->n,
                   &err)) {
        fprintf(stderr, "codec: %s: %s\n", path, err.message);
        codec_report(&err);
        return (err.code == CF_E_CAPABILITY || err.code == CF_E_MEMORY) ? 2 : 1;
    }
    blob->p    = (made != NULL) ? (const char*)made : "";
    blob->name = shown;
    if (pk_find(blob, NULL) != NULL) {
        fprintf(stderr, "codec: %s unpacks to compressed bytes again; one layer only\n",
                path);
        return 1;
    }
    *method = u->name;
    return 0;
}

#else

int codec_unpack(const char* path, cf_bool refuse, cf_arena* ar, cf_blob* blob,
                 const char** inner, const char** method) {
    (void)refuse;
    (void)ar;
    (void)blob;
    *inner  = path;
    *method = NULL;
    return 0;
}

#endif /* CF_WITH_COMPRESS */
