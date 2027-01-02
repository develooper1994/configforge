/*
 * cf_dom.h - a document read once into a tree and walked many times
 * (M-14, D-179).
 *
 * A reader of the serialization layer gives events (cf_doc_sink); a tree
 * keeps them: one node for each table, array and value, with its name and
 * its place, in document order. A table keeps two members of one name, as
 * XML and an INI file with a section given twice have them: this is a
 * document, not a configuration, which would keep the later one. The tree
 * is read-only (editing a file is cf_edit's, which keeps its layout) and
 * is written back through any encoder as the same events, in the order
 * TOML and INI need them (cf_dom_write).
 *
 * Every node, name and text is in one arena the tree owns, taken from the
 * allocator given to cf_dom_read; cf_dom_free zeroes it and gives it back.
 * The tree is read whole and is refused whole: what a reader refuses is
 * refused here with the reader's own words, and no partial tree is
 * returned.
 *
 * Compiled out by CF_WITH_DOM (off in the minimal profile): cf_dom_read and
 * cf_dom_write then refuse with CF_E_CAPABILITY and name the option.
 */

#ifndef CONFIGFORGE_CF_DOM_H
#define CONFIGFORGE_CF_DOM_H

#include "configforge/cf_serialize.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cf_dom      cf_dom;
typedef struct cf_dom_node cf_dom_node;

/* What a node is. */
typedef enum cf_dom_node_kind {
    CF_DOM_TABLE  = 0,
    CF_DOM_ARRAY  = 1,
    CF_DOM_SCALAR = 2
} cf_dom_node_kind;

/* The document `in` read through `c` into a tree in an arena from `alloc`
   (NULL: cf_default_allocator()). NULL with `err` set when the codec
   refuses the bytes, in the words cf_codec_decode gives them, or when the
   allocator has no room (CF_E_MEMORY); nothing is left allocated then.
   Guarantee: strong. NULL and nothing allocated on failure; `in` is not
   changed. */
CF_NODISCARD CF_API cf_dom* cf_dom_read(const cf_codec* c, const cf_blob* in,
                                        const cf_allocator* alloc, cf_error* err);

/* cf_dom_read of a document of at most `max_depth` levels, itself the first;
   0 is the build's CF_MAX_DEPTH, and a larger number raises it up to
   CF_DEPTH_CEILING (D-331). A
   deeper one is refused with CF_REASON_DEPTH. (2.15, D-330)
   Guarantee: strong. As cf_dom_read. */
CF_NODISCARD CF_API cf_dom* cf_dom_read_within(const cf_codec* c, const cf_blob* in,
                                               size_t              max_depth,
                                               const cf_allocator* alloc,
                                               cf_error*           err);

/* The tree's arena zeroed and given back. NULL does nothing.
   Guarantee: nothrow. */
CF_API void cf_dom_free(cf_dom* dom);

/* The document's table: the one node with no parent and no name. NULL for
   NULL.
   Guarantee: nothrow. */
CF_API const cf_dom_node* cf_dom_root(const cf_dom* dom);

/* What `n` is. CF_DOM_SCALAR for NULL.
   Guarantee: nothrow. */
CF_API cf_dom_node_kind cf_dom_kind(const cf_dom_node* n);

/* The member's name and its length in *n, which may be NULL. NULL and 0
   for the root and for an element of an array, whose place is its name.
   The name is NUL-terminated as well and lives as long as the tree.
   Guarantee: nothrow. */
CF_API const char* cf_dom_name(const cf_dom_node* n, size_t* len);

/* The first member of a table or element of an array, and the one after
   `n` in its table or array; NULL past the last, for a value and for
   NULL.
   Guarantee: nothrow. */
CF_API const cf_dom_node* cf_dom_first(const cf_dom_node* n);
/* Guarantee: nothrow. */
CF_API const cf_dom_node* cf_dom_next(const cf_dom_node* n);

/* The first member of `table` called `name` (n bytes): a table may hold
   several of one name, and cf_dom_next walks to the others. NULL when
   none is, when `table` is not a table, and for NULL. Linear in the
   table's members.
   Guarantee: nothrow. */
CF_API const cf_dom_node* cf_dom_find(const cf_dom_node* table, const char* name,
                                      size_t n);

/* A value's value in *v: a text points into the tree, NUL-terminated as
   well. CF_FALSE, *v untouched, for a table, an array and NULL.
   Guarantee: strong. *v is written only on success. */
CF_NODISCARD CF_API cf_bool cf_dom_value(const cf_dom_node* n, cf_value* v);

/* Where a value was in its document: the reader's place, its file name
   copied into the tree. A table, an array and NULL have none: a zeroed
   cf_loc (no reader gives a place for opening one).
   Guarantee: nothrow. */
CF_API cf_loc cf_dom_at(const cf_dom_node* n);

/* The tree through `c`'s encoder into `out`, the events in the tree's
   order: the bytes are those the encoder writes when the decoder's events
   go to it directly. For the codecs named "toml" and "ini", whose headers
   cover what follows them, a table's values and arrays go before its
   tables where a header would take them (TOML: at the top; INI: in every
   table), and TOML gets the tables of one name
   as one and refuses a value or an array whose name came before; for "xml" a
   table's "#text" goes first and its "xmlns" and "xmlns:p" next, and a name
   given twice is refused, for its reader would have a list. `out`
   counts what would have been written past its
   room, as cf_sink does, so a call with no room measures. CF_FALSE with
   `err` set when `c` does not write (CF_E_CAPABILITY) or its encoder
   refuses an event (CF_E_SOURCE): `out` may then hold part of the
   document.
   Guarantee: basic. The tree is not changed; `out` may hold a part. */
CF_NODISCARD CF_API cf_bool cf_dom_write(const cf_dom* dom, const cf_codec* c,
                                         cf_sink* out, cf_error* err);

/* cf_dom_write of at most `max_depth` levels, the document the first: 0 is the
   build's CF_MAX_DEPTH, which is the readers' too; a larger number raises it up
   to CF_DEPTH_CEILING (D-331), and 0 writes a tree as deep as it was read. A
   deeper tree is refused with CF_REASON_DEPTH. (2.15, D-330)
   Guarantee: basic. As cf_dom_write. */
CF_NODISCARD CF_API cf_bool cf_dom_write_within(const cf_dom* dom, const cf_codec* c,
                                                size_t max_depth, cf_sink* out,
                                                cf_error* err);

/* Whether a text may stand for something else, as its reader says: the format has no
   types, or the document has this one without quotes, as YAML's `8080` and TOML's
   dates are. CF_FALSE for a quoted text, a table, an array and NULL. (2.18)
   Guarantee: strong. Reads the node and changes nothing. */
CF_NODISCARD CF_API cf_bool cf_dom_textual(const cf_dom_node* n);

#if CF_INTERNAL_API
/* Where `n` is in its document, "a.b[2].c", cut to `cap` bytes with the
   terminator; "" for the document itself. */
CF_API void cfi_dom_path(const cf_dom_node* n, char* to, size_t cap);
#endif

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_DOM_H */
