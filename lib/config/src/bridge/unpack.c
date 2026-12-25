/*
 * unpack.c - compressed bytes before a reader sees them (Y-18, D-200).
 *
 * A file, a directory's file, an included one and an image all come through
 * here with the bytes read and nothing yet parsed. What is found is unpacked
 * once: a document compressed twice is refused.
 */

#include "unpack.h"

#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_source.h"
#if CF_WITH_COMPRESS
#include "configforge/cf_compress.h"
#endif

#include <stddef.h>
#include <string.h>

unsigned cfi_unpack_flags(unsigned flags, const cf_codec* handed,
                          const cf_codec* const* codecs, size_t ncodecs,
                          const char* format, const char* path) {
    if (((flags & CF_COMPRESSED_MASK) == CF_COMPRESSED_AUTO) &&
        ((handed != NULL) || (cf_codec_among(codecs, ncodecs, format, path) != NULL))) {
        return CFI_UNPACK_LEAVE;
    }
    return flags & CF_COMPRESSED_MASK;
}

#if CF_WITH_COMPRESS

#define UP_BUILTIN 4u

static void up_builtin(const cf_unpacker** list) {
    list[0] = cf_gzip_unpacker();
    list[1] = cf_zstd_unpacker();
    list[2] = cf_xz_unpacker();
    list[3] = cf_lz4_unpacker();
}

/* The packer of a built-in method; NULL: it is only read. */
static const cf_packer* up_packer(const cf_unpacker* u) {
    if (u == cf_gzip_unpacker()) {
        return cf_gzip_packer();
    }
    return (u == cf_zstd_unpacker()) ? cf_zstd_packer() : NULL;
}

/* The method a name's last extension says, or the first bytes: one of the
   two is given. The program's own first. */
static const cf_unpacker* up_find(const cfi_unpackers* own, const cf_blob* bytes,
                                  const char* path) {
    const unsigned char* in = (bytes != NULL) ? (const unsigned char*)bytes->p : NULL;
    const size_t         n  = (bytes != NULL) ? bytes->n : 0;
    const cf_unpacker*   list[UP_BUILTIN];
    const cf_unpacker*   u = cf_unpack_detect(own->list, own->n, in, n, path);

    if (u == NULL) {
        up_builtin(list);
        u = cf_unpack_detect(list, UP_BUILTIN, in, n, path);
    }
    return u;
}

cf_bool cfi_unpack_seen(unsigned flags, const cfi_unpackers* own, const cf_blob* head) {
    return (flags != CFI_UNPACK_LEAVE && up_find(own, head, NULL) != NULL) ? CF_TRUE
                                                                           : CF_FALSE;
}

const char* cfi_unpack_inner(unsigned flags, const cfi_unpackers* own, const char* path,
                             cf_bool* packed, cf_arena* ar) {
    const char* dot;

    *packed = CF_FALSE;
    if (path == NULL || flags == CFI_UNPACK_LEAVE ||
        (flags & CF_COMPRESSED_MASK) == CF_COMPRESSED_NONE ||
        up_find(own, NULL, path) == NULL) {
        return path;
    }
    dot = strrchr(path, '.');
    if (dot == NULL) {
        return path;
    }
    *packed = CF_TRUE;
    return cf_arena_dup(ar, path, (size_t)(dot - path));
}

cf_bool cfi_pack_for(const char* path, const char** p, size_t* n, cf_arena* ar,
                     cf_error* err) {
    static const cfi_unpackers none  = {NULL, 0};
    cf_error                   inner = CF_ERROR_INIT;
    unsigned char*             made  = NULL;
    const cf_unpacker*         u = (path != NULL) ? up_find(&none, NULL, path) : NULL;

    if (u == NULL) {
        return CF_TRUE;
    }
    if (up_packer(u) == NULL) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                            "'%s': %s is read and not written", path, u->name);
    }
    if (!cf_pack(up_packer(u), NULL, (const unsigned char*)*p, *n, ar, &made, n,
                 &inner)) {
        (void)cf_error_set(err, (cf_code)inner.code, NULL, path, "'%s': %s", path,
                           inner.message);
        cf_error_clear(&inner);
        return CF_FALSE;
    }
    *p = (const char*)made;
    return CF_TRUE;
}

/* The method the program named with a flag: its own of that name first. */
static const cf_unpacker* up_named(const cfi_unpackers* own, unsigned flag) {
    const cf_unpacker* list[UP_BUILTIN];
    const cf_unpacker* u;
    size_t             i;

    up_builtin(list);
    u = list[(flag == CF_COMPRESSED_GZIP) ? 0 : 1];
    for (i = 0; i < own->n; ++i) {
        if (strcmp(own->list[i]->name, u->name) == 0) {
            return own->list[i];
        }
    }
    return u;
}

/* A zstd document may begin with a skippable frame (RFC 8878, 3.1.2), whose
   mark is not a frame's: sixteen of them, 0x184D2A50 and on. */
static cf_bool up_skippable(const cf_blob* raw) {
    return (raw->n >= 4u && ((unsigned char)raw->p[0] & 0xF0u) == 0x50u &&
            memcmp(raw->p + 1, "\x2a\x4d\x18", 3u) == 0)
               ? CF_TRUE
               : CF_FALSE;
}

/* "path (method)", in `ar`. */
static const char* up_shown(const char* path, const char* method, cf_arena* ar) {
    const size_t n = strlen(path) + strlen(method) + 4u;
    char*        p = (char*)cf_arena_alloc(ar, n);

    if (p != NULL) {
        (void)cf_fmt(p, n, "%s (%s)", path, method);
    }
    return p;
}

cf_bool cfi_unpack(unsigned flags, const cfi_unpackers* own, const cf_blob* raw,
                   cf_blob* out, const char** used, cf_arena* ar, cf_error* err) {
    const unsigned     flag  = flags & CF_COMPRESSED_MASK;
    const char*        path  = (raw->name != NULL) ? raw->name : "";
    cf_error           inner = CF_ERROR_INIT;
    const cf_unpacker* u;
    unsigned char*     made = NULL;

    *out  = *raw;
    *used = NULL;
    if (flags == CFI_UNPACK_LEAVE) {
        return CF_TRUE;
    }
    if (flag == CF_COMPRESSED_GZIP || flag == CF_COMPRESSED_ZSTD) {
        u = up_named(own, flag);
        if (u->magic != NULL &&
            (raw->n < u->magic_len || memcmp(raw->p, u->magic, u->magic_len) != 0) &&
            !(flag == CF_COMPRESSED_ZSTD && up_skippable(raw))) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, path, "'%s' is not %s", path,
                               u->name);
            cf_error_place(err, CF_REASON_UNPACK_CORRUPT, 0, 0);
            return CF_FALSE;
        }
    } else {
        u = (flag == CF_COMPRESSED_NONE) ? NULL : up_find(own, NULL, path);
        if (u == NULL) {
            u = up_find(own, raw, NULL);
        }
    }
    if (u == NULL) {
        return CF_TRUE;
    }
    if (flag == CF_COMPRESSED_NONE) {
        return cf_error_set(err, CF_E_SOURCE, NULL, path,
                            "'%s' is compressed and this source takes none", path);
    }
    out->n    = 0;
    out->name = up_shown(path, u->name, ar);
    if (out->name == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, path, "no room to read '%s'", path);
    }
    if (!cf_unpack(u, NULL, (const unsigned char*)raw->p, raw->n, ar, &made, &out->n,
                   &inner)) {
        (void)cf_error_set(err, (cf_code)inner.code, NULL, path, "'%s': %s", path,
                           inner.message);
        cf_error_place(err, inner.reason, 0, 0);
        cf_error_clear(&inner);
        return CF_FALSE;
    }
    cf_error_clear(&inner);
    out->p = (made != NULL) ? (const char*)made : "";
    if (up_find(own, out, NULL) != NULL) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, path,
                           "'%s' unpacks to compressed bytes again; one layer only",
                           path);
        cf_error_place(err, CF_REASON_NESTED, 0, 0);
        return CF_FALSE;
    }
    *used = u->name;
    return CF_TRUE;
}

#else

/* Whether `path` ends in `ext`, which is in small letters, in any case. */
static cf_bool up_ends(const char* path, const char* ext) {
    const size_t n   = strlen(path);
    const size_t len = strlen(ext);
    size_t       i   = 0u;

    if (n >= len) {
        while ((i < len) && (cf_to_lower((int)path[(n - len) + i]) == (int)ext[i])) {
            ++i;
        }
    }
    return ((n >= len) && (i == len)) ? CF_TRUE : CF_FALSE;
}

/* A name that says "compressed" gets no plain document (D-201). The other build
   writes to `p`. NOLINTNEXTLINE(readability-non-const-parameter) */
cf_bool cfi_pack_for(const char* path, const char** p, size_t* n, cf_arena* ar,
                     cf_error* err) {
    static const char known[][6] = {".gz", ".zst", ".zstd", ".xz", ".lz4"};
    cf_bool           plain      = CF_TRUE;
    size_t            i;

    (void)p;
    (void)n;
    (void)ar;
    for (i = 0; (path != NULL) && (i < (sizeof(known) / sizeof(known[0]))); ++i) {
        if (up_ends(path, known[i]) == CF_TRUE) {
            plain = cf_error_set(err, CF_E_CAPABILITY, NULL, path,
                                 "'%s' names a compressed file: this build was "
                                 "compiled without CF_WITH_COMPRESS",
                                 path);
        }
    }
    return plain;
}

cf_bool cfi_unpack_seen(unsigned flags, const cfi_unpackers* own, const cf_blob* head) {
    (void)flags;
    (void)own;
    (void)head;
    return CF_FALSE;
}

const char* cfi_unpack_inner(unsigned flags, const cfi_unpackers* own, const char* path,
                             cf_bool* packed, cf_arena* ar) {
    (void)flags;
    (void)own;
    (void)ar;
    *packed = CF_FALSE;
    return path;
}

cf_bool cfi_unpack(unsigned flags, const cfi_unpackers* own, const cf_blob* raw,
                   cf_blob* out, const char** used, cf_arena* ar, cf_error* err) {
    const unsigned flag = flags & CF_COMPRESSED_MASK;

    (void)own;
    (void)ar;
    *out  = *raw;
    *used = NULL;
    if ((flag == CF_COMPRESSED_GZIP) || (flag == CF_COMPRESSED_ZSTD)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, raw->name,
                            "'%s' cannot be unpacked: this build was compiled without "
                            "CF_WITH_COMPRESS",
                            (raw->name != NULL) ? raw->name : "");
    }
    return CF_TRUE;
}

#endif /* CF_WITH_COMPRESS */

cf_bool cfi_path_is_cfx_in(const char* path, unsigned flags,
                           const struct cf_unpacker* const* list, size_t n,
                           cf_arena* ar) {
    cfi_unpackers own;
    cf_bool       packed;

    own.list = list;
    own.n    = n;
    return cfi_path_is_cfx(cfi_unpack_inner(flags, &own, path, &packed, ar));
}
