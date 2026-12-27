/*
 * packed.c - compressed files read and written by `configforge codec` (Y-19,
 * Y-20). The document is unpacked once, as a configuration's sources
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
#include "../say.h"

/* The built-in method that `path`, or the `n` bytes at `p`, name. */
static const cf_unpacker* pk_find(const char* p, size_t n, const char* path) {
    const cf_unpacker* list[4];

    list[0] = cf_gzip_unpacker();
    list[1] = cf_zstd_unpacker();
    list[2] = cf_xz_unpacker();
    list[3] = cf_lz4_unpacker();
    return cf_unpack_detect(list, sizeof list / sizeof list[0], (const unsigned char*)p,
                            n, path);
}

/* "path (method)", in `ar`. */
static const char* pk_shown(const char* path, const char* method, cf_arena* ar) {
    char* p = (char*)cf_arena_alloc(ar, strlen(path) + strlen(method) + 4u);

    if (p != NULL) {
        (void)sprintf(p, "%s (%s)", path, method);
    }
    return p;
}

cf_bool codec_is_packed(const char* path, const cf_blob* blob) {
    return (pk_find(NULL, 0, path) != NULL || pk_find(blob->p, blob->n, NULL) != NULL)
               ? CF_TRUE
               : CF_FALSE;
}

int codec_unpack(const char* path, cf_bool refuse, cf_arena* ar, cf_blob* blob,
                 const char** inner, const char** method) {
    const cf_unpacker* by_name = pk_find(NULL, 0, path);
    const cf_unpacker* u =
        (by_name != NULL) ? by_name : pk_find(blob->p, blob->n, NULL);
    unsigned char* made = NULL;
    const char*    shown;
    cf_error       err = CF_ERROR_INIT;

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
        fprintf(stderr, "codec: %s: ", path);
        tool_line(stderr, err.message);
        codec_report(&err);
        return (err.code == CF_E_CAPABILITY || err.code == CF_E_MEMORY) ? 2 : 1;
    }
    blob->p    = (made != NULL) ? (const char*)made : "";
    blob->name = shown;
    if (pk_find(blob->p, blob->n, NULL) != NULL) {
        fprintf(stderr, "codec: %s unpacks to compressed bytes again; one layer only\n",
                path);
        return 1;
    }
    *method = u->name;
    return 0;
}

static const cf_packer* pk_packer(const char* name) {
    if (strcmp(name, cf_gzip_packer()->name) == 0) {
        return cf_gzip_packer();
    }
    return (strcmp(name, cf_zstd_packer()->name) == 0) ? cf_zstd_packer() : NULL;
}

int codec_pack_method(const char* named, const char* out, const char** method) {
    const cf_unpacker* u;

    *method = named;
    if (named != NULL) {
        if (pk_packer(named) == NULL) {
            fprintf(stderr, "codec: no compression called '%s'; gzip or zstd\n", named);
            return 2;
        }
        return 0;
    }
    u = (out != NULL) ? pk_find(NULL, 0, out) : NULL;
    if (u != NULL && pk_packer(u->name) == NULL) {
        fprintf(stderr, "codec: %s: %s is read and not written; gzip or zstd\n", out,
                u->name);
        return 2;
    }
    if (u != NULL) {
        *method = u->name;
        fprintf(stderr, "codec: packing as %s by the extension\n", u->name);
    }
    return 0;
}

int codec_pack(const char* method, cf_arena* ar, const char** p, size_t* n) {
    const unsigned char* in   = (const unsigned char*)*p;
    unsigned char*       made = NULL;
    cf_error             err  = CF_ERROR_INIT;

    if (method == NULL) {
        return 0;
    }
    if (!cf_pack(pk_packer(method), NULL, in, *n, ar, &made, n, &err)) {
        fputs("codec: ", stderr);
        tool_line(stderr, err.message);
        return 2;
    }
    *p = (const char*)made;
    return 0;
}

#else

/* Whether `path` has the extension of a method a build with the component
   knows. */
static cf_bool pk_named(const char* path) {
    static const char known[][6] = {".gz", ".zst", ".zstd", ".xz", ".lz4"};
    const size_t      n          = strlen(path);
    size_t            i, k;

    for (i = 0; i < sizeof known / sizeof known[0]; ++i) {
        const size_t len = strlen(known[i]);

        for (k = 0; n > len && k < len; ++k) {
            const char c = path[n - len + k];

            if (((c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c) != known[i][k]) {
                break;
            }
        }
        if (k == len) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}

int codec_pack_method(const char* named, const char* out, const char** method) {
    *method = NULL;
    if (named != NULL) {
        fprintf(stderr, "codec: this build has no compression; turn on "
                        "CF_WITH_COMPRESS\n");
        return 2;
    }
    if (out != NULL && pk_named(out)) {
        fprintf(stderr,
                "codec: %s: this build has no compression; turn on "
                "CF_WITH_COMPRESS\n",
                out);
        return 2;
    }
    return 0;
}

/* The other build writes to it. NOLINTNEXTLINE(readability-non-const-parameter) */
int codec_pack(const char* method, cf_arena* ar, const char** p, size_t* n) {
    (void)method;
    (void)ar;
    (void)p;
    (void)n;
    return 0;
}

cf_bool codec_is_packed(const char* path, const cf_blob* blob) {
    (void)path;
    (void)blob;
    return CF_FALSE;
}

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
