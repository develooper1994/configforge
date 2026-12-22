/*
 * cf_image.h - the binary snapshot image.
 *
 * The one thing a binary form does that no text format can: load
 * without parsing and without allocating. That is what a target with
 * no filesystem, no heap and a boot-time budget needs, and it is the
 * artifact the freestanding profile was missing - build-time
 * configuration was described as a source and had nothing to be.
 *
 * Not a codec. The key space is already a sorted array plus a string
 * arena, so the image is a picture of that rather than a document, and
 * routing it through the document event model would mean inventing a
 * shape that happens to match the layout. See decision D-28.
 *
 *     magic     "CFGB", major, minor
 *     layout    header | key index | values | strings
 *     order     little endian, always
 *     integrity the determinism digest, checked on load
 *
 * Optionally the whole candidate chain travels with it, so a device
 * with no filesystem can still answer why a value is what it is.
 */

#ifndef CONFIGFORGE_CF_IMAGE_H
#define CONFIGFORGE_CF_IMAGE_H

#include "configforge/cf_keyspace.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_source.h"
#include "configforge/cf_explain.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CF_IMAGE_MAGIC_0 'C'
#define CF_IMAGE_MAGIC_1 'F'
#define CF_IMAGE_MAGIC_2 'G'
#define CF_IMAGE_MAGIC_3 'B'

/* Major 2 (2.0): a 128-byte header that carries the build's limits and
   id. Major 1 images (a 64-byte header) still load. */
#define CF_IMAGE_MAJOR 2
/* The highest minor this build writes and knows: 1 when the image carries a
   manifest, else 0 (D-213). */
#define CF_IMAGE_MINOR 1

enum {
    /* Carry every candidate, not just the winners, so explain() still
       works after the image is loaded. Larger, and the only reason the
       image is a ConfigForge artifact rather than a blob. */
    CF_IMAGE_PROVENANCE = 1u << 0,
    /* Write major 1, the 64-byte header of 1.x, for a reader that is
       not 2.0 yet. A request made at write time: not stored in the
       image's own flags. */
    CF_IMAGE_V1 = 1u << 1,
    /* Only what a source configured: a key whose value is its default is
       left out, so that the image does not freeze a default the next
       release of the program changes (D-207). A request, as CF_IMAGE_V1
       is, and not stored: the image holds fewer keys and is otherwise
       the same. (2.2) */
    CF_IMAGE_CONFIGURED = 1u << 2
};

/* Write the image. Measure-or-write, like everything else that renders:
   with a NULL buffer nothing is stored and the length still
   accumulates.
   Guarantee: strong. The key space is only read; the size needed is returned
   (0 for a NULL one) and `buf` is the caller's. */
CF_API size_t cf_image_write(const cf_keyspace* ks, const cf_source_view* sv,
                             unsigned flags, char* buf, size_t cap);

/* cf_image_write's flags, and the manifest of the build that made the image
   (`gen build --manifest-in-image`, D-213): JSON text, or any other, kept as
   it is after the image's other regions. NULL is no manifest. */
typedef struct cf_image_options {
    size_t      size;
    unsigned    flags;
    const char* manifest;
    size_t      manifest_len;
} cf_image_options;

/* Guarantee: nothrow. No flags and no manifest. */
CF_API void cf_image_options_init(cf_image_options* o);

/* cf_image_write with options; `o` NULL is the defaults. 0 as well for an `o`
   whose size is not cf_image_options_init's or later, and for a manifest with
   CF_IMAGE_V1, whose header has no place for one.
   Guarantee: strong. As cf_image_write's. */
CF_EXPERIMENTAL(2, 2) size_t cf_image_write_with(const cf_keyspace*      ks,
                                                 const cf_source_view*   sv,
                                                 const cf_image_options* o, char* buf,
                                                 size_t cap);

/* ------------------------------------------------------------------ *
 * Reading
 *
 * The image is used in place. Nothing is copied, nothing is allocated,
 * and the buffer must outlive the view - which is exactly the point on
 * a target where the buffer is a `const char[]` in flash.
 * ------------------------------------------------------------------ */

typedef struct cf_image {
    const char* base;
    size_t      size;
    cf_u32      count;
    cf_u32      flags;
    cf_u64      digest;
    const char* index; /* key records                 */
    const char* values;
    const char* strings;
    cf_bool     swapped; /* the host reads the other way round */

    /* Major 2 only: the limits of the build that wrote the image and its
       id, which points into the image. Zero and NULL for major 1. */
    cf_u16      key_max;
    cf_u16      source_max;
    cf_u16      message_max;
    cf_u16      max_depth;
    const char* build_id;

    /* Room a later 2.x may use without the struct growing: the caller
       allocates a cf_image and cf_image_open fills it (D-51). */
    void* reserved[2];
} cf_image;

/* Validates the header and the bounds. Refuses rather than
   guesses: a truncated image and a corrupt one look the same from
   inside, and neither should produce a configuration. A value whose bytes
   changed inside the bounds is not seen here, which reads no key: that is
   cf_image_verify's, and cf_image_load's.
   Guarantee: basic. `img` is always valid: a refusal leaves it zeroed, an empty
   image, so a caller that ignores the result iterates nothing; `err` says why. */
CF_NODISCARD CF_API cf_bool cf_image_open(cf_image* img, const char* buf, size_t n,
                                          cf_error* err);

/* Holds the image's keys and values to the digest it was written with: one
   pass over it, no allocation. For a program that reads the image in place;
   cf_image_load does it itself. It finds an accident (a partial write, a
   changed flash page) and is no proof of who made the image. An image that
   holds a real and was made by another build is taken without it, since the
   text of a real, which the digest is over, may differ between builds.
   Guarantee: strong. The image is only read; CF_FALSE with `err` set. */
CF_EXPERIMENTAL(2, 2) cf_bool cf_image_verify(const cf_image* img, cf_error* err);

/* The manifest the image carries: `*json` points at its `*n` bytes inside the
   image, with no NUL after them. CF_FALSE when it carries none.
   Guarantee: strong. The image is only read; the outputs are written on CF_TRUE. */
CF_EXPERIMENTAL(2, 2) cf_bool cf_image_manifest(const cf_image* img, const char** json,
                                                size_t* n);

/* Guarantee: nothrow. 0 for a NULL image. */
CF_API size_t cf_image_count(const cf_image* img);

/* Guarantee: strong. A read of the image; false for an index past the end, a NULL
   image or a record that points outside it, and then `key`, `klen` and `v` are
   unspecified. */
CF_NODISCARD CF_API cf_bool cf_image_at(const cf_image* img, size_t i, const char** key,
                                        size_t* klen, cf_value* v);
CF_NODISCARD CF_API cf_bool cf_image_get(const cf_image* img, const char* key,
                                         size_t klen, cf_value* v);

/* Load an image into a key space at a rank, which is what a source
   does, once cf_image_verify finds nothing wrong. Text values point into
   the image, so it must outlive the configuration.
   Guarantee: basic. The key space stays valid and may hold the keys added before
   a refusal; the image is only read, and `err` says why. */
CF_NODISCARD CF_API cf_bool cf_image_load(const cf_image* img, cf_keyspace* ks,
                                          int rank, cf_error* err);

/* ------------------------------------------------------------------ *
 * As a source
 * ------------------------------------------------------------------ */

/* Guarantee: nothrow. A size. */
CF_API size_t cf_source_image_state_size(void);

/* From memory: a build-time image linked into the program. No file, no
   parser, no allocation - the freestanding path.
   Guarantee: strong. The arguments are checked before `s` or `state` is touched;
   CF_FALSE leaves both as they were. The image is read at load, not here. */
CF_NODISCARD CF_API cf_bool cf_source_image_mem(cf_source* s, const char* name,
                                                int rank, const char* buf, size_t n,
                                                void* state, size_t state_size);

/* From a file, for hosted targets.
   Guarantee: strong. As cf_source_image_mem. */
CF_NODISCARD CF_API cf_bool cf_source_image_file(cf_source* s, const char* name,
                                                 int rank, const char* path,
                                                 void* state, size_t state_size);

/* Guarantee: nothrow. The load's error, or NULL when it did not fail (or `s` is not
   an image source). */
CF_API const cf_error* cf_source_image_error(const cf_source* s);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_IMAGE_H */
