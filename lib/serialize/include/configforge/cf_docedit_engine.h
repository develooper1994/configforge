/*
 * cf_docedit_engine.h - a document changed in its own bytes (wave 6, F-3a,
 * D-129, D-130). Internal: every function is under CF_INTERNAL_API.
 *
 * A change is spliced into the document by its format's editor, which
 * starts at the place the reader gave the value and touches nothing else,
 * so comments, spacing and line endings stay. An editor is not trusted: the
 * result is read back after each change, and is given to the caller only
 * when it holds the document as it was with that change and no other.
 *
 * CBOR and MessagePack have no layout to keep and no editor: they are
 * written again through their encoder, and checked the same way.
 *
 * Each change reads the document once: O(size times changes).
 */

#ifndef CONFIGFORGE_CF_DOCEDIT_ENGINE_H
#define CONFIGFORGE_CF_DOCEDIT_ENGINE_H

#include "configforge/cf_docedit.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_serialize.h"

#ifdef __cplusplus
extern "C" {
#endif

#if CF_INTERNAL_API

/* One node of the document as it is now, in document order. The first is the
   document's own table, with the empty path. */
typedef struct cf_doc_pos {
    const char*        path; /* NUL-terminated */
    size_t             plen;
    const cf_dom_node* node; /* its name, its members */
    cf_dom_node_kind   kind;
    size_t             up;    /* the index of the table or array it is in */
    size_t             count; /* how many members it has */
    cf_value           value; /* a value's */
    cf_bool            textual;
    size_t             byte; /* where a value starts in the bytes, or CF_DOC_NOWHERE:
                                a table, an array, a reader that gives no place */
} cf_doc_pos;

#define CF_DOC_NOWHERE ((size_t)-1)

/* The document so far. An editor changes it through cfi_doc_splice only. */
typedef struct cf_doc_text {
    char*           p;
    size_t          n;
    size_t          cap;
    cf_arena*       ar;
    cf_bool         failed; /* a splice was refused: out of range, or no room */
    const cf_codec* codec;  /* what reads it; a TLV layout is its */
} cf_doc_text;

/* An editor, one for a format: `apply` makes one change in `t`, given the
   document's `npos` nodes. The engine has looked at the change first: a
   value to set is there once, as a value, or is absent and is not in an
   array; a value to remove is there once and is no array's. */
typedef struct cf_doc_editor {
    const char* format;
    cf_bool (*apply)(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                     const cf_doc_change* ch, cf_error* err);
    cf_bool again; /* the format has a table's members in more than one place, so
                      that a value may come under a second table of one name */
} cf_doc_editor;

/* The editor of the format called `format`, NULL when it has none.
   Guarantee: nothrow. */
CF_API const cf_doc_editor* cfi_doc_editor(const char* format);

/* The editor of what `codec` reads: a codec of the library by its name, one
   cf_tlv_codec made by its layout; NULL for any other of a program's.
   Guarantee: nothrow. */
CF_API const cf_doc_editor* cfi_doc_editor_for(const cf_codec* codec);

/* The bytes from..to (to not among them) replaced by the `n` at `bytes`,
   which are not the text's own. CF_FALSE, and t->failed, for a pair out of
   range or reversed, an editor's fault, and for no room.
   Guarantee: strong. The text is as it was on CF_FALSE. */
CF_NODISCARD CF_API cf_bool cfi_doc_splice(cf_doc_text* t, size_t from, size_t to,
                                           const char* bytes, size_t n);

/* The index of the value at `key`, or 0, the document's own, for none.
   Guarantee: nothrow. */
CF_API size_t cfi_doc_find(const cf_doc_pos* pos, size_t npos, const char* key);

/* The index of the innermost table a value at `key`, which is not there, goes
   into, and *rest what is left of the key inside it.
   Guarantee: nothrow. */
CF_API size_t cfi_doc_home(const cf_doc_pos* pos, size_t npos, const char* key,
                           const char** rest);

/* The bytes from..to replaced by what `writer(sink, what)` writes. It is called
   twice, the first time to measure.
   Guarantee: strong. As cfi_doc_splice. */
cf_bool cfi_doc_write(cf_doc_text* t, size_t from, size_t to,
                      void (*writer)(cf_sink* s, const void* what), const void* what);

/* The document's first line break, "\n" when it has none. */
const char* cfi_doc_newline(const cf_doc_text* t);

/* The editors' `apply`: json_edit.c, for JSON and JSON5, ini_edit.c,
   properties_edit.c, toml_edit.c and yaml_edit.c, which is there with the
   built-in parser alone, and tlv_edit.c, by the layout of t->codec. */
cf_bool cfi_json_edit(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                      const cf_doc_change* ch, cf_error* err);
cf_bool cfi_ini_edit(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                     const cf_doc_change* ch, cf_error* err);
cf_bool cfi_properties_edit(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                            const cf_doc_change* ch, cf_error* err);
cf_bool cfi_toml_edit(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                      const cf_doc_change* ch, cf_error* err);
cf_bool cfi_yaml_edit(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                      const cf_doc_change* ch, cf_error* err);
cf_bool cfi_tlv_edit(cf_doc_text* t, const cf_doc_pos* pos, size_t npos,
                     const cf_doc_change* ch, cf_error* err);

/* `count` changes made one after another in the document `in`, read through
   `codec`: the new bytes in *out, from `alloc` (NULL: cf_default_allocator())
   and the caller's to release, a NUL after them, and their number in *n.
   `ed` NULL is a format with no editor. Removing a value that is not there
   and setting one to what it is change nothing.
   Refused, CF_E_KEY: a key that is a table or an array, one inside a value,
   one given more than once. CF_E_CAPABILITY: a format that cannot be edited
   or cannot hold the value, and an array's length changed. CF_E_SOURCE: a
   document the reader refuses, and an edit the check refuses.
   Guarantee: strong. *out is NULL and nothing is allocated on CF_FALSE. */
CF_NODISCARD CF_API cf_bool cfi_docedit(const cf_codec* codec, const cf_doc_editor* ed,
                                        const cf_blob* in, const cf_doc_change* ch,
                                        size_t count, const cf_allocator* alloc,
                                        char** out, size_t* n, cf_error* err);

/* cfi_docedit, and every comment cut out of the result (CF_COMMENTS_DROP), which
   is held against the document before the cut: nothing but comments is gone.
   Guarantee: strong. As cfi_docedit. */
CF_NODISCARD CF_API cf_bool cfi_docedit_bare(const cf_codec*      codec,
                                             const cf_doc_editor* ed, const cf_blob* in,
                                             const cf_doc_change* ch, size_t count,
                                             const cf_allocator* alloc, char** out,
                                             size_t* n, cf_error* err);

#endif /* CF_INTERNAL_API */

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_DOCEDIT_ENGINE_H */
