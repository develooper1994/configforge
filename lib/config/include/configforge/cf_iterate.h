/*
 * cf_iterate.h - walking a prefix.
 *
 * The questions a program actually asks of a configuration are rarely
 * "what is server.port", which a plain get answers. They are "what are
 * the elements of this array" and "which plugins are configured", and
 * both needed the caller to build keys by hand and guess where to stop.
 *
 * Both are a scan from one binary search, because the key space is
 * sorted. Nothing is allocated: the iterator is the caller's.
 */

#ifndef CONFIGFORGE_CF_ITERATE_H
#define CONFIGFORGE_CF_ITERATE_H

#include "configforge/cf_keyspace.h"

#ifdef __cplusplus
extern "C" {
#endif

struct cf_config;

typedef struct cf_iter {
    const struct cf_config* cfg;
    const char*             prefix;
    size_t                  plen;
    size_t                  pos;
    cf_bool                 children;

    /* The current entry, valid after cf_iter_next returns true. */
    const char*     key; /* the whole key                       */
    size_t          keylen;
    const char*     name; /* the part after the prefix          */
    size_t          namelen;
    const cf_value* value; /* NULL for a child that is a table  */

    /* Room a later 1.x may use without the struct growing: the caller
       allocates a cf_iter and the library fills it, so a larger one
       would be written past the end of a 1.0 caller's (D-51). */
    void* reserved[4];
} cf_iter;

/* Every key under `prefix`, in key order. That is byte order, not the
   order a document had it: under an array "upstream.10" comes before
   "upstream.2", so an array is read with cf_array_count and cf_array_key
   below. A prefix matches at a segment boundary only, so "server" does
   not match "servername" - the bug every hand-written prefix check has.
   An empty or NULL prefix walks the whole configuration.
   Guarantee: strong. Reads a finished configuration and changes nothing but `it`;
   false for a NULL `it` or a configuration with no key space, with `it` then
   empty, so cf_iter_next is false too. */
CF_NODISCARD CF_API cf_bool cf_iter_keys(cf_iter* it, const struct cf_config* c,
                                         const char* prefix);

/* Each distinct immediate child of `prefix`, once, in key order:
 *
 *     plugins.auth.enabled     -> auth
 *     plugins.auth.timeout
 *     plugins.cache.size       -> cache
 *
 * This is how a program discovers what is configured rather than being
 * told in advance, which is what plugin and per-tenant configuration
 * both need.
 *
 * Guarantee: strong. As cf_iter_keys.
 */
CF_NODISCARD CF_API cf_bool cf_iter_children(cf_iter* it, const struct cf_config* c,
                                             const char* prefix);

/* Guarantee: strong. Changes nothing but `it`; false when the walk is done, and for
   a NULL or empty `it`. */
CF_NODISCARD CF_API cf_bool cf_iter_next(cf_iter* it);

/* ------------------------------------------------------------------ *
 * Arrays
 * ------------------------------------------------------------------ */

/* The recorded length, which is not the same as the number of index
   keys present: an element below it may be missing. The length is also
   where the array ends - the source that wins "<key>.count" fixes it,
   and an element at or past it, from any source, is not in the
   configuration: it is not read, listed or written, and explain() shows
   it as a "truncated" candidate. A count that is not an integer, or is
   negative, fixes nothing, and nor does one that is a template.
   Guarantee: nothrow. 0 for a NULL key and for a configuration with no length
   recorded. */
CF_API size_t cf_array_count(const struct cf_config* c, const char* key);

/* Builds "<key>.<index>", so a loop does not have to. Measure-or-write
   like everything else that renders.
   Guarantee: nothrow. Measure-or-write, as cf_fmt: the text is cut where `cap` ends. */
CF_API size_t cf_array_key(char* buf, size_t cap, const char* key, size_t index);

/* Whether `key` is the length of an array, "hosts.count": what is below "hosts" is
   the elements 0 to n-1 and a count of n, and nothing else, which is what every writer
   asks before it writes one. A table with a member called `count` is none. Always false
   in a build without CF_WITH_EMIT. (2.18)
   Guarantee: strong. Reads the configuration and changes nothing. */
CF_NODISCARD CF_API cf_bool cf_is_array_length(const struct cf_config* c,
                                               const char*             key);

/* ------------------------------------------------------------------ *
 * A key and where its value is from
 * ------------------------------------------------------------------ */

typedef struct cf_key_info {
    const char*     key;
    size_t          keylen;
    const cf_value* value;      /* NULL where every source's was refused      */
    const char*     source;     /* the name of the one that gave it, or NULL  */
    const char*     at;         /* "app.toml:3:8", or NULL                    */
    int             rank;       /* of that source; CF_RANK_DEFAULT's for a default */
    cf_bool         is_default; /* no source gave it                          */
    cf_bool         refused;    /* there is no value, and a source gave one   */
    cf_bool         secret;     /* CF_SENSITIVE, or a misspelt name of such a key */
    void*           reserved[2];
} cf_key_info;

/* What the configuration knows of its key number `i`, from 0 to cf_count(c) - 1 in key
   order: what a program that writes a configuration in a form of its own needs. The
   texts live as long as the configuration. A secret's value is here, for a program to
   keep to itself. (2.18)
   Guarantee: strong. False, and `k` as it was, past the last and for NULL. */
CF_NODISCARD CF_API cf_bool cf_key_info_at(const struct cf_config* c, size_t i,
                                           cf_key_info* k);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_ITERATE_H */
