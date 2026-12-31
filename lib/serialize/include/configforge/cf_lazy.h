/*
 * cf_lazy.h - a few values of a large document, without reading the others
 * (M-15, D-180).
 *
 * cf_lazy_open finds where every table, array, name and value of a JSON,
 * JSON5 or CBOR document begins and ends, and reads no value; cf_lazy_value
 * reads the one it is asked for. For a program that wants three keys of a
 * five-megabyte document: cf_dom reads all of it, and the configuration
 * loader is for documents that are wanted whole.
 *
 * What the index needs is checked when the document is opened, and refused
 * in the reader's own words and place: brackets, commas and colons, names,
 * where a string ends, nesting, the bytes being UTF-8. A value is checked
 * when it is asked for. So a lazy read accepts a document that the reader
 * refuses, as long as the malformed value is not asked for: cf_codec_decode
 * is the validator, not this.
 *
 * The document is borrowed: its bytes must stay as they are until
 * cf_lazy_free. A text without escapes is a slice of them, with no NUL after
 * it; one with escapes, or in CBOR's chunks, is decoded into memory that
 * cf_lazy_free gives back, each time it is asked for. For that a cf_lazy is
 * one thread's at a time.
 *
 * The other formats refuse with CF_E_CAPABILITY: where their structure is,
 * is only found by reading them. Compiled out by CF_WITH_LAZY (off in the
 * minimal profile): cf_lazy_open then refuses and names the option.
 */

#ifndef CONFIGFORGE_CF_LAZY_H
#define CONFIGFORGE_CF_LAZY_H

#include "configforge/cf_dom.h"
#include "configforge/cf_serialize.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cf_lazy cf_lazy;

/* A place in the document: a table, an array or a value. A small struct to
   copy, good until its cf_lazy is freed. A zeroed one is no place, and every
   function below takes it: nothing is in it. Its fields are the library's. */
typedef struct cf_lazy_ref {
    const cf_lazy* doc;
    cf_u32         at;
    cf_u32         end;
} cf_lazy_ref;

/* The structure of the document `in`, which is borrowed. `c` is the built-in
   codec of JSON, JSON5 or CBOR. The index takes 8 bytes for each table, array,
   name and value, from `alloc` (NULL: cf_default_allocator()), and as much
   again while it grows. NULL with `err` set when the structure is refused,
   for another codec (CF_E_CAPABILITY), for a document of 4 GiB or more and for
   no room (CF_E_MEMORY).
   Guarantee: strong. NULL and nothing allocated on failure. */
CF_NODISCARD CF_API cf_lazy* cf_lazy_open(const cf_codec* c, const cf_blob* in,
                                          const cf_allocator* alloc, cf_error* err);

/* The index and the decoded texts given back, the texts zeroed. NULL does
   nothing.
   Guarantee: nothrow. */
CF_API void cf_lazy_free(cf_lazy* z);

/* The document's table; no place for NULL.
   Guarantee: nothrow. */
CF_API cf_lazy_ref cf_lazy_root(const cf_lazy* z);

/* What is at `r`: CF_DOM_SCALAR for no place, as cf_dom_kind.
   Guarantee: nothrow. */
CF_API cf_dom_node_kind cf_lazy_kind(cf_lazy_ref r);

/* The first member of `table` called `name` (n bytes), as cf_dom_find: *out,
   or CF_FALSE with *out untouched when there is none and when `table` is not
   a table. Linear in the table's members; what is in them is stepped over.
   Guarantee: strong. *out is written only on success.*/
CF_NODISCARD CF_API cf_bool cf_lazy_member(cf_lazy_ref table, const char* name,
                                           size_t n, cf_lazy_ref* out);

/* Element `i`, from 0, of an array, or member `i` of a table; CF_FALSE with
   *out untouched past the last. Linear in `i`: cf_lazy_next walks.
   Guarantee: strong. *out is written only on success.*/
CF_NODISCARD CF_API cf_bool cf_lazy_element(cf_lazy_ref r, size_t i, cf_lazy_ref* out);

/* The element or member after `r` in its array or table; `out` may be `r`'s.
   CF_FALSE with *out untouched after the last.
   Guarantee: strong. *out is written only on success.*/
CF_NODISCARD CF_API cf_bool cf_lazy_next(cf_lazy_ref r, cf_lazy_ref* out);

/* The name of the member `r`, decoded into `buf` with a NUL when its length,
   which is what is returned, is below `cap`; else `buf` is untouched. 0 for
   what has no name: the root, an element, no place.
   Guarantee: nothrow. */
CF_API size_t cf_lazy_name(cf_lazy_ref r, char* buf, size_t cap);

/* How many members or elements `r` has; 0 for a value. Linear in them.
   Guarantee: nothrow. */
CF_API size_t cf_lazy_count(cf_lazy_ref r);

/* The value at `r` read into *v, as the reader reads it: a malformed one is
   refused here, in the reader's words and with its line and column (which are
   counted from the document's start, on a refusal alone). A text is `n` bytes
   that may have no NUL after them; see above for whose they are. CF_FALSE
   with `err` set for a table, an array and no place (CF_E_CONVERT).
   Guarantee: strong. *v is written only on success. */
CF_NODISCARD CF_API cf_bool cf_lazy_value(cf_lazy_ref r, cf_value* v, cf_error* err);

/* The most paths that one cf_lazy_pick takes. */
#define CF_PICK_MAX 32u

/* A value asked for by its path, and what was found. */
typedef struct cf_pick {
    /* In: "server.port", "hosts[2].name"; a name with a '.' or a '[' in it is written
       ["a.b"]. "" is the document. */
    const char* path;
    /* Out: whether it is there, and all below only when it is. */
    cf_bool          found;
    cf_dom_node_kind kind;
    cf_value         value; /* of a CF_DOM_SCALAR */
    /* The value's own bytes in the document, a table or an array whole: a blob of them
       is read by cf_codec_decode or picked from again. */
    const char* raw;
    size_t      raw_n;
} cf_pick;

/* The values at `n` paths of the JSON document `in`, in one pass that keeps no index
   and ends at the last of them (2.16, D-337). Where cf_lazy_open reads the whole
   document's structure, this reads that of the tables and arrays on the way alone. Any
   other value is stepped over by its quotes and brackets, and what is behind the last
   one found is not looked at: neither is checked, not even for being UTF-8.
   cf_codec_decode is the validator. Of members of one name the first is meant, as in
   cf_lazy_member. A text without escapes is a slice of the document with no NUL after
   it; one with escapes is decoded into `ar`. A path that leads nowhere is no error:
   `found` is CF_FALSE. CF_FALSE with `err` set for a path that is none (CF_E_CONVERT),
   for another codec than "json" (CF_E_CAPABILITY), and for what is malformed on the way
   or in a value that was asked for.
   Guarantee: basic. On failure some of `picks` may be filled. */
CF_NODISCARD CF_API cf_bool cf_lazy_pick(const cf_codec* c, const cf_blob* in,
                                         cf_pick* picks, size_t n, cf_arena* ar,
                                         cf_error* err);

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_LAZY_H */
