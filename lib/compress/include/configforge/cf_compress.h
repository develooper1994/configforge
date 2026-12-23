/*
 * cf_compress.h - compression's two interfaces and their bounds (D-196,
 * D-197, D-221).
 *
 * Bytes in, bytes out. A method - gzip, zstd, a program's own - is a value
 * that fills a cf_unpacker, a cf_packer or both; adding one fills a struct
 * and touches no other file. Each carries its own default options, which a
 * caller overrides member by member; nothing here is a fixed limit, 0 is
 * unlimited when chosen, and the bound against a bomb is on by default.
 *
 * The component is optional and off by default (CF_WITH_COMPRESS): it
 * knows nothing of serialization, codecs or configuration, and builds
 * alone (`cmake -S lib/compress`).
 */

#ifndef CONFIGFORGE_CF_COMPRESS_H
#define CONFIGFORGE_CF_COMPRESS_H

#include "configforge/cf_alloc.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A member left at this value takes the method's own default. */
#define CF_COMPRESS_DEFAULT ((size_t)-1)
/* A level left at this value takes the method's own default. */
#define CF_COMPRESS_LEVEL_DEFAULT (-1)

/* The defaults of the built-in methods, documented: never read by
   cf_unpack, whose numbers are the method's own `defaults`. A ratio of 64
   is past what a text format compresses to and short of a bomb; a floor
   of 1 MiB lets a small document through whatever its ratio; 256 MiB is a
   configuration no program means to read (docs/research/compression.md,
   section 4.3). */
#define CF_UNPACK_DEFAULT_RATIO 64u
#define CF_UNPACK_DEFAULT_FLOOR 1048576u
#define CF_UNPACK_DEFAULT_MAX 268435456u

/* How much one unpacking may make. `size` first (D-51): a member past
   the caller's `size` takes the method's default. */
typedef struct cf_unpack_options {
    size_t size;      /* sizeof(cf_unpack_options): cf_unpack_options_init sets it */
    size_t max_size;  /* output bytes at most; 0: unlimited */
    size_t max_ratio; /* output bytes per input byte at most; 0: no ratio bound */
    size_t min_floor; /* output bytes always allowed, whatever the ratio */
    size_t window;    /* a decoder's window or memory in bytes; 0: the method's cap */
} cf_unpack_options;

/* How one packing is done. `size` first (D-51). */
typedef struct cf_pack_options {
    size_t size;     /* sizeof(cf_pack_options): cf_pack_options_init sets it */
    int    level;    /* the method's level; CF_COMPRESS_LEVEL_DEFAULT: its own */
    size_t window;   /* a window or memory in bytes, for a method that has one */
    size_t max_size; /* output bytes at most; 0: unlimited */
} cf_pack_options;

/* A method that decompresses. `unpack` gets options with no member left at
   CF_COMPRESS_DEFAULT and `limit`, the most it may make: it may stop once it
   has made more than `limit` (cf_unpack refuses whatever is over it), and
   it allocates its output in `ar`. A refusal of its own sets `err` in its
   words (CF_E_MEMORY when `ar` has no room, CF_E_CAPABILITY when it cannot
   work at all, whatever the bytes; the reason CF_REASON_UNPACK_BOMB when they
   ask for more than an option allows); cf_unpack says which method it
   was. `data` is the method's: a dictionary, a program's state. */
typedef struct cf_unpacker {
    size_t               size;       /* sizeof(cf_unpacker) */
    const char*          name;       /* "gzip", "zstd" */
    const char*          extensions; /* ".gz", ".zst;.zstd"; NULL: none */
    const unsigned char* magic;      /* NULL: no magic */
    size_t               magic_len;
    cf_unpack_options    defaults; /* this method's own: every member set */
    cf_bool (*unpack)(const struct cf_unpacker* self, const cf_unpack_options* o,
                      const unsigned char* in, size_t n, size_t limit, cf_arena* ar,
                      unsigned char** out, size_t* out_n, cf_error* err);
    const void* data;
} cf_unpacker;

/* A method that compresses, as cf_unpacker. */
typedef struct cf_packer {
    size_t          size; /* sizeof(cf_packer) */
    const char*     name;
    const char*     extensions;
    cf_pack_options defaults; /* the method's own: every member set */
    cf_bool (*pack)(const struct cf_packer* self, const cf_pack_options* o,
                    const unsigned char* in, size_t n, cf_arena* ar,
                    unsigned char** out, size_t* out_n, cf_error* err);
    const void* data;
} cf_packer;

/* `size` set, every other member CF_COMPRESS_DEFAULT: the method decides.
   Guarantee: nothrow. A NULL `o` is ignored. */
CF_API void cf_unpack_options_init(cf_unpack_options* o);
/* `size` set, the level CF_COMPRESS_LEVEL_DEFAULT, the others
   CF_COMPRESS_DEFAULT.
   Guarantee: nothrow. A NULL `o` is ignored. */
CF_API void cf_pack_options_init(cf_pack_options* o);

/* The most `u` may make of `n` input bytes under `o`, each member the
   caller's where `o` reaches it and it is not CF_COMPRESS_DEFAULT, else the
   method's: max_size and max_ratio both 0 is SIZE_MAX; max_ratio 0 is
   max_size; max_size 0 is max_ratio * n + min_floor; else the smaller of
   the two. The arithmetic saturates at SIZE_MAX.
   Guarantee: nothrow. A NULL `u` is 0. */
CF_API size_t cf_unpack_limit(const cf_unpacker* u, const cf_unpack_options* o,
                              size_t n);

/* `n` bytes at `in` unpacked by `u` into `ar`: `*out` and `*out_n` the
   result. Refused, with CF_REASON_UNPACK_BOMB, when the method makes more
   than cf_unpack_limit allows (a method is not trusted to count); with
   CF_REASON_UNPACK_CORRUPT when the method refuses the bytes; CF_E_MEMORY
   when `ar` has no room; CF_E_CAPABILITY when `u` cannot unpack, or says
   itself that this build or machine cannot.
   Guarantee: strong. `*out` and `*out_n` are unspecified on failure; what
   the method allocated stays in `ar` until the arena goes. */
CF_NODISCARD CF_API cf_bool cf_unpack(const cf_unpacker* u, const cf_unpack_options* o,
                                      const unsigned char* in, size_t n, cf_arena* ar,
                                      unsigned char** out, size_t* out_n,
                                      cf_error* err);

/* `n` bytes at `in` packed by `p` into `ar`, its options resolved as
   cf_unpack resolves its own. CF_E_VALIDATE when the output is longer
   than max_size; CF_E_SOURCE when the method refuses; CF_E_MEMORY and
   CF_E_CAPABILITY as cf_unpack.
   Guarantee: strong. As cf_unpack. */
CF_NODISCARD CF_API cf_bool cf_pack(const cf_packer* p, const cf_pack_options* o,
                                    const unsigned char* in, size_t n, cf_arena* ar,
                                    unsigned char** out, size_t* out_n, cf_error* err);

/* The method of `list` that `path` or the bytes name: first the last
   '.'-suffix of `path` against each method's extensions (';' between them,
   ASCII case ignored; a NULL `path` skips this), then each method's magic
   against the first bytes. The first of `list` that matches wins; NULL when
   none does. No registry: a program that wants one keeps its own array.
   Guarantee: nothrow. A query; NULL entries of `list` are skipped. */
CF_API const cf_unpacker* cf_unpack_detect(const cf_unpacker* const* list, size_t count,
                                           const unsigned char* in, size_t n,
                                           const char* path);

/* gzip, through zlib 1.2.13 or later: every member of the input, its CRC-32
   and its length checked, and bytes after the last one refused. The bounds
   are CF_UNPACK_DEFAULT_*, over all the members together. Always there: in a
   build without CF_WITH_ZLIB it is still detected, and unpacking with it is
   CF_E_CAPABILITY, saying so (Y-16, D-198).
   Guarantee: nothrow. A constant, never NULL. */
CF_API const cf_unpacker* cf_gzip_unpacker(void);

/* zstd, through libzstd 1.5.0 or later: every frame of the input, the
   skippable ones passed over, and bytes after the last one refused. The
   bounds are CF_UNPACK_DEFAULT_* and a window of 8 MiB, past which a frame
   is refused as a bomb; a frame that is one segment has no window. No
   dictionary. Without CF_WITH_ZSTD as cf_gzip_unpacker (Y-17, D-199).
   Guarantee: nothrow. A constant, never NULL. */
CF_API const cf_unpacker* cf_zstd_unpacker(void);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_COMPRESS_H */
