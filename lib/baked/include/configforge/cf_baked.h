/*
 * cf_baked.h - a configuration resolved when the program was built (D-208).
 *
 * `configforge gen build --target c-baked` writes a file of constant tables;
 * these functions read them. They allocate nothing and call no other part of
 * the library: a program links the generated file and configforge_baked, and
 * holds no parser. Experimental in 2.2.
 */

#ifndef CONFIGFORGE_CF_BAKED_H
#define CONFIGFORGE_CF_BAKED_H

#include "configforge/cf_port.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum cf_baked_kind {
    CF_BAKED_BOOL = 1,
    CF_BAKED_INT  = 2,
    CF_BAKED_REAL = 3,
    CF_BAKED_TEXT = 4
} cf_baked_kind;

/* One key. The generated file is compiled with the header it was written
   for, so the members may change between releases with cf_baked.version. */
typedef struct cf_baked_entry {
    const char*   key;
    cf_baked_kind kind;
    cf_i64        i;      /* the integer; the boolean as 0 or 1 */
    const char*   s;      /* a text, or any other value as explain shows it */
    size_t        n;      /* the text's bytes, which may hold a NUL */
    cf_bool       secret; /* explain does not show the value */
    const char*   source; /* the source that won: "user-file" */
    const char*   origin; /* and the place in it: "site.toml:2:8", or NULL */
#if CF_WITH_REAL
    double f;
#endif
} cf_baked_entry;

#if CF_WITH_REAL
#define CF_BAKED_ENTRY(key, kind, i, f, s, n, secret, source, origin)                  \
    {(key), (kind), (i), (s), (n), (secret), (source), (origin), (f)}
#else
#define CF_BAKED_ENTRY(key, kind, i, f, s, n, secret, source, origin)                  \
    {(key), (kind), (i), (s), (n), (secret), (source), (origin)}
#endif

#define CF_BAKED_VERSION 1u

/* The configuration: `count` entries in the byte order of their keys. */
typedef struct cf_baked {
    size_t                size; /* sizeof(cf_baked) */
    unsigned              version;
    size_t                count;
    const cf_baked_entry* entries;
} cf_baked;

/* The key's entry, or NULL when the configuration does not have it, or was
   written for another version of this header. A list is its elements,
   `ports.0`, and their number, `ports.count`.
   Guarantee: nothrow. */
CF_EXPERIMENTAL(2, 2) const cf_baked_entry* cf_baked_find(const cf_baked* b,
                                                          const char*     key);

/* The value of a key of that type. CF_FALSE, and nothing written, for any
   other: a name misspelt and a type mistaken look the same.
   Guarantee: nothrow. */
CF_EXPERIMENTAL(2, 2) cf_bool cf_baked_get_int(const cf_baked* b, const char* key,
                                               cf_i64* out);
/* Guarantee: nothrow. As cf_baked_get_int. */
CF_EXPERIMENTAL(2, 2) cf_bool cf_baked_get_bool(const cf_baked* b, const char* key,
                                                cf_bool* out);
#if CF_WITH_REAL
/* Guarantee: nothrow. As cf_baked_get_int. */
CF_EXPERIMENTAL(2, 2) cf_bool cf_baked_get_real(const cf_baked* b, const char* key,
                                                double* out);
#endif
/* `out` lives as long as the program.
   Guarantee: nothrow. As cf_baked_get_int. */
CF_EXPERIMENTAL(2, 2) cf_bool cf_baked_get_text(const cf_baked* b, const char* key,
                                                const char** out);

/* Where the key's value came from, the two lines cf_explain has for the
   source that won, ending "(baked at build time)"; a sensitive key's value
   is "<sensitive>" there, as in cf_explain. Measure-or-write: the
   length is returned, and what fits is written with a NUL; 0 for no key.
   Guarantee: nothrow. */
CF_EXPERIMENTAL(2, 2) size_t cf_baked_explain(const cf_baked* b, const char* key,
                                              char* buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_BAKED_H */
