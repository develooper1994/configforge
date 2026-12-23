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
/* A bound for a cf_zstd_dictionary: `zstd --train` makes 112 KiB. */
#define CF_UNPACK_DICT_MAX 1048576u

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

/* Bytes from a source, for a stream: how many were put in `buf`, at most
   `cap`; 0 is the end; -1 a failure, with `err` set. */
typedef long (*cf_read_fn)(void* ctx, unsigned char* buf, size_t cap, cf_error* err);
/* Bytes to a sink: CF_TRUE when all `n` were taken, else CF_FALSE with `err`
   set. */
typedef cf_bool (*cf_write_fn)(void* ctx, const unsigned char* p, size_t n,
                               cf_error* err);

/* A method has a one-call form (`unpack`, `pack`), a streaming form (`open`
   and the members after it, all of them), or both; each call below works with
   either. A member past the value's `size` is taken as NULL (D-51).

   The streaming form of a cf_unpacker. `open` gets options with no member
   left at CF_COMPRESS_DEFAULT, takes its memory from `a` alone and returns its
   state, or NULL with `err` set in the words `unpack` uses; it may read from
   `src` already. `read` puts at most `cap` bytes, never 0, in `buf` and
   answers as a cf_read_fn; it holds no bound against a bomb: the stream around
   it does. A failure of `src` is returned as a failure of its own. */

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
    void* (*open)(const struct cf_unpacker* self, const cf_unpack_options* o,
                  cf_read_fn src, void* src_ctx, const cf_allocator* a, cf_error* err);
    long (*read)(void* state, unsigned char* buf, size_t cap, cf_error* err);
    void (*close)(void* state);
} cf_unpacker;

/* A method that compresses, as cf_unpacker. Its streaming form takes bytes
   with `write`, and `finish` writes what is still held; the output goes to
   `dst` as it is made. */
typedef struct cf_packer {
    size_t          size; /* sizeof(cf_packer) */
    const char*     name;
    const char*     extensions;
    cf_pack_options defaults; /* the method's own: every member set */
    cf_bool (*pack)(const struct cf_packer* self, const cf_pack_options* o,
                    const unsigned char* in, size_t n, cf_arena* ar,
                    unsigned char** out, size_t* out_n, cf_error* err);
    const void* data;
    void* (*open)(const struct cf_packer* self, const cf_pack_options* o,
                  cf_write_fn dst, void* dst_ctx, const cf_allocator* a, cf_error* err);
    cf_bool (*write)(void* state, const unsigned char* p, size_t n, cf_error* err);
    cf_bool (*finish)(void* state, cf_error* err);
    void (*close)(void* state);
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
   the two. The arithmetic saturates at SIZE_MAX. For a chain it is what the
   first layer, which reads them, may make, not what all of them may.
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

/* ------------------------------------------------------------------ *
 * Streams: the same methods, without the whole input and output in memory
 * (Y-15b)
 * ------------------------------------------------------------------ */

typedef struct cf_unpack_stream cf_unpack_stream;
typedef struct cf_pack_stream   cf_pack_stream;

/* clang-format off */
/* `u` opened over the bytes `src` gives, under `o` as cf_unpack resolves it.
   Memory comes from `a`; NULL is cf_default_allocator(), and with none of
   either it is CF_E_CAPABILITY. A method with only the one-call form is served
   all the same, but not in constant memory: its whole input is read and
   unpacked here. `u`, `src_ctx` and `a` must stay until cf_unpack_close.
   Guarantee: strong. NULL with `err` set as cf_unpack sets it; bytes may
   have been taken from `src`. */
CF_NODISCARD CF_API cf_unpack_stream* cf_unpack_open(
    const cf_unpacker* u, const cf_unpack_options* o, cf_read_fn src, void* src_ctx,
    const cf_allocator* a, cf_error* err);
/* clang-format on */

/* The next bytes, at most `cap`: how many, 0 at the end, -1 refused. The
   input's length is not known, so the bound is cf_unpack_limit for the bytes
   taken from `src` so far, checked before each piece is handed on. A failure
   of `src` keeps its code, reason and words, after the method's name.
   Guarantee: basic. The stream is valid: the bytes handed on stay handed on,
   and after a failure each read fails with the same error. */
CF_NODISCARD CF_API long cf_unpack_read(cf_unpack_stream* s, unsigned char* buf,
                                        size_t cap, cf_error* err);

/* Guarantee: nothrow. NULL is ignored. */
CF_API void cf_unpack_close(cf_unpack_stream* s);

/* `p` opened over the sink `dst`, as cf_unpack_open. A method with only the
   one-call form keeps the whole input until cf_pack_finish.
   Guarantee: strong. NULL with `err` set as cf_pack sets it; bytes may have
   been given to `dst`. */
CF_NODISCARD CF_API cf_pack_stream* cf_pack_open(const cf_packer*       p,
                                                 const cf_pack_options* o,
                                                 cf_write_fn dst, void* dst_ctx,
                                                 const cf_allocator* a, cf_error* err);

/* `n` more bytes to pack. Output past max_size is CF_E_VALIDATE and not
   written.
   Guarantee: basic. The stream is valid: the bytes already written stay
   written, and after a failure each call fails with the same error. */
CF_NODISCARD CF_API cf_bool cf_pack_write(cf_pack_stream* s, const unsigned char* p,
                                          size_t n, cf_error* err);

/* The end of the input: what is held is written. The output is whole only
   after this; nothing can be written, or finished, again.
   Guarantee: basic. As cf_pack_write. */
CF_NODISCARD CF_API cf_bool cf_pack_finish(cf_pack_stream* s, cf_error* err);

/* Finishes nothing.
   Guarantee: nothrow. NULL is ignored. */
CF_API void cf_pack_close(cf_pack_stream* s);

/* Methods one after another as one method: give `&c->as_unpacker` wherever an
   unpacker goes. A chain may be a method of another. */
typedef struct cf_unpack_chain {
    cf_unpacker               as_unpacker;
    const cf_unpacker* const* list;
    size_t                    count;
} cf_unpack_chain;

/* `list[0]` reads the outer bytes and each next one what the one before it
   makes. Each layer enforces its own options against its own input: the ratio
   therefore compounds across the layers, and max_size bounds each layer's
   output. An option given for the chain is given to every layer. `c` holds its
   own address and `list`: neither may move while it is used.
   Guarantee: strong. CF_E_DEFINITION for no method, or a NULL one. */
CF_NODISCARD CF_API cf_bool cf_unpack_chain_init(cf_unpack_chain*          c,
                                                 const cf_unpacker* const* list,
                                                 size_t count, cf_error* err);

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
   is refused as a bomb; a frame that is one segment has no window. A frame
   that names a dictionary is refused with its id: give a cf_zstd_dictionary.
   Without CF_WITH_ZSTD as cf_gzip_unpacker (Y-17, D-199).
   Guarantee: nothrow. A constant, never NULL. */
CF_API const cf_unpacker* cf_zstd_unpacker(void);

/* The dictionary that files were compressed with, for a copy of
   cf_zstd_unpacker() whose `data` points to it: one from `zstd --train`, or
   any bytes, which have no id. A frame that names another dictionary is
   refused with both ids. A frame that names none is read all the same. It is
   read at every unpacking, and must stay while the copy is used (Y-23-m,
   D-204). */
typedef struct cf_zstd_dictionary {
    size_t               size; /* sizeof(cf_zstd_dictionary) */
    const unsigned char* bytes;
    size_t               n;
    size_t               max_size; /* `n` at most, as CF_UNPACK_DICT_MAX; 0: any */
} cf_zstd_dictionary;

/* xz, through liblzma 5.2.0 or later, never 5.6.0 or 5.6.1 (CVE-2024-3094):
   every stream of the input, its check verified, and bytes after the last one
   refused. The bounds are CF_UNPACK_DEFAULT_* and a `window` of 16 MiB, which
   is what liblzma may use: enough for `xz -6`, the default, and not for -7 and
   up. A file that needs more is refused as a bomb, saying how much. That memory
   comes from the arena's allocator and is given back before cf_unpack returns.
   Read only. Without CF_WITH_LZMA as cf_gzip_unpacker (Y-22-m, D-203).
   Guarantee: nothrow. A constant, never NULL. */
CF_API const cf_unpacker* cf_xz_unpacker(void);

/* lz4, through liblz4 1.9.4 or later: every frame of the input, the skippable
   ones passed over, their hashes verified, and bytes after the last one
   refused. The bounds are CF_UNPACK_DEFAULT_* and a `window` of 4 MiB, the
   largest block there is. No dictionary, and no frame of the format before
   1.4. Read only. Without CF_WITH_LZ4 as cf_gzip_unpacker (Y-22-m, D-203).
   Guarantee: nothrow. A constant, never NULL. */
CF_API const cf_unpacker* cf_lz4_unpacker(void);

/* gzip, written through zlib: one member with no name, no time and OS 255, at
   a level of 1 to 9 (6 when none is given), so that the same bytes, level and
   zlib make the same output on every run and machine; another zlib, zlib-ng for
   one, may make other bytes of the same content. Without CF_WITH_ZLIB as
   cf_gzip_unpacker (Y-20, D-201).
   Guarantee: nothrow. A constant, never NULL. */
CF_API const cf_packer* cf_gzip_packer(void);

/* zstd, written through libzstd: one frame that says its content's size and
   ends with its checksum, at a level of 1 to 19 (3 when none is given), with no
   dictionary and no threads. `window`, where it is given, is the largest window
   in bytes. The same bytes, options and libzstd make the same output. Without
   CF_WITH_ZSTD as cf_zstd_unpacker (Y-20, D-201).
   Guarantee: nothrow. A constant, never NULL. */
CF_API const cf_packer* cf_zstd_packer(void);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_COMPRESS_H */
