/*
 * cf_flatten.h - document events to and from the flat key space.
 *
 * INTERNAL (D-51): exported for ConfigForge Doctor and the tests, and
 * outside the 1.x promise - a minor release may change it. Its functions
 * are declared only under CF_INTERNAL_API (D-51, D-88). A program uses
 * the configforge.h functions instead.
 *
 * The bridge between the serialization layer and the configuration
 * model. It lives on this side of the boundary on purpose: the
 * serialization layer may use the leaf types and may not touch a key
 * space, which is what keeps extracting it later a directory move.
 */

#ifndef CONFIGFORGE_CF_FLATTEN_H
#define CONFIGFORGE_CF_FLATTEN_H

#include "configforge/cf_keyspace.h"
#include "configforge/cf_serialize.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Both CF_MAX_DEPTH, a build limit (cf_build_options.h): one nesting
   limit for every decoder and both directions, so a document that one
   part of the library accepts no other part refuses. It is the document
   and CF_MAX_DEPTH - 1 levels of tables and arrays inside it: the walk
   that writes a document refuses the level after, whatever the format,
   and an encoder driven on its own stops at the same one. */
#define CF_FLATTEN_MAX_DEPTH CF_MAX_DEPTH
#define CF_EMIT_MAX_DEPTH CF_MAX_DEPTH

/* What one document may make of the key space (D-82): at most
   CF_DECODE_FACTOR times its own size, and CF_DECODE_FLOOR more, of
   keys and values, each key charged CF_DECODE_KEY_COST for the
   records that hold it. Past it the document is refused by name,
   whatever its format - a program's own codec too. 64 is YAML's
   rule for its aliases (D-63), made everyone's; the floor lets a
   small document reuse a block freely; a key's entry and candidate
   take about 100 bytes on a 64-bit build, so 64 is a bound, not a
   measure. Not a build option: it sizes no buffer and no frame. */
#define CF_DECODE_FACTOR 64u
#define CF_DECODE_FLOOR ((size_t)1024u * 1024u)
#define CF_DECODE_KEY_COST 64u

/* Eight bytes a level rather than twenty-four: a length within a key
   fits sixteen bits (CF_KEY_MAX is at most 65535), and no configuration
   array has four billion elements. CF_MAX_DEPTH levels of this sit in
   the frame of every source that reads a document. */
#if CF_FIXED_LIMITS
typedef cf_u16 cf_flatten_len;
#else
typedef cf_u32
    cf_flatten_len; /* a key may outgrow sixteen bits when the sizing allows it */
#endif

typedef struct cf_flatten_frame {
    cf_u32         index;
    cf_flatten_len saved_len;
    cf_u8          is_array;
} cf_flatten_frame;

struct cf_flatten_hook;

typedef struct cf_flatten {
    cf_keyspace* ks;
    int          rank;

    /* The key being built: path_buf, and a block from the key space's
       arena, doubled, where the sizing mode lets a key outgrow it (D-176). */
    char*  path;
    size_t path_cap;
    size_t plen;
    char   path_buf[CF_KEY_MAX];

    cf_flatten_frame stack[CF_FLATTEN_MAX_DEPTH];
    int              depth;

    cf_bool     failed;     /* the key space refused a candidate     */
    cf_bool     overflow;   /* a key or the nesting grew too large   */
    cf_bool     over_key;   /* a key past the sizing cap             */
    cf_bool     over_text;  /* a value past the sizing cap          */
    cf_bool     over_depth; /* past the builder's document depth   */
    cf_doc_sink sink;
    char*       text;
    size_t      text_cap;

    /* The definitions a format without types defers to (cf_flatten_lists):
       a text value of a key declared a list with a separator is split
       into its elements, as the environment's is. NULL: none. */
    const struct cf_defset* lists;

    /* What this document may still make (cf_flatten_budget): 0 is no
       bound, as for a source with no document, the Registry's. */
    size_t  budget;
    size_t  spent;
    cf_bool over_budget; /* a key refused for it; sticky */

    /* An extension of the document syntax (D-228): NULL, the default, reads
       every member as a member. */
    const struct cf_flatten_hook* hook;

    /* The literal of the number the sink's number event is passing on to
       scalar, for that one call (D-241); NULL otherwise. Held here rather
       than passed down so that scalar stays one frame: an include nests
       a reader per level. */
    const char* lit;
    size_t      litlen;

    /* Where the reader's bookkeeping goes; NULL: the key space's arena. */
    cf_arena* work;

    /* The document's name, for a reader of the program's own that gives a
       line and no file. NULL when there is no document. */
    const char* doc;

    /* CF_FOLD_NAMES (D-271): NULL, the default, takes a name as it is. */
    struct cfi_fold* fold;

    /* The table of the document that is read alone (D-293); NULL, the default,
       reads the document. */
    struct cfi_part* part;

    /* The open containers: stack, or, past CF_MAX_DEPTH and up to the builder's
       document depth, a block of the bookkeeping's arena. (2.15, D-331) */
    cf_flatten_frame* frames;
} cf_flatten;

#if CF_INTERNAL_API
/* What the flattener asks before it builds a member's key: a scalar member
   named `$include` or `$import` whose value is text. `path` (n bytes) is the
   key of the table that holds it. True when the member is dealt with - the
   document it names was read at this place; false stops the decode, the
   hook's own error kept by whoever installed it. */
#define CF_HOOK_INCLUDE 1u
#define CF_HOOK_IMPORT 2u
typedef struct cf_flatten_hook {
    unsigned kinds; /* CF_HOOK_*: the members the hook takes; others are members */
    cf_bool (*member)(void* ctx, cf_flatten* f, const char* name, size_t n,
                      const cf_value* v, const cf_loc* at);
    void* ctx;
} cf_flatten_hook;
#endif /* CF_INTERNAL_API */

#if CF_INTERNAL_API
CF_NODISCARD CF_API cf_bool cf_flatten_init(cf_flatten* f, cf_keyspace* ks, int rank);
CF_API const cf_doc_sink*   cf_flatten_sink(cf_flatten* f);

/* For a format that carries no types - INI, .properties - whose values
   the definitions decide: a declared list with a separator splits its
   text value, `ports = 80,443` the elements 80 and 443. (1.2) */
CF_API void cf_flatten_lists(cf_flatten* f, const struct cf_defset* ds);

/* CF_DECODE_FACTOR times n, and CF_DECODE_FLOOR more, saturated at
   SIZE_MAX rather than wrapped. */
CF_API size_t cf_decode_budget(size_t n);

/* Bound what the flattener adds from now on to `bytes`, counted as
   D-82 counts them; 0 is no bound. */
CF_API void cf_flatten_budget(cf_flatten* f, size_t bytes);

/* Make every name into a key from now on (D-271), the names themselves kept in
   `work`; and, when the document is read, whether two of a table are one key
   and no other than that: the refusal says both and where they are. */
cf_bool cfi_flatten_fold(cf_flatten* f, cf_arena* work);
cf_bool cfi_flatten_folded(cf_flatten* f, const char* path, cf_error* err);

/* Every key of what is read next is under `key` (D-293). False: it is longer than a
   key may be here. */
cf_bool cfi_flatten_under(cf_flatten* f, const char* key);

/* Only the table `name` of what is read next is read, as if it were the document:
   the names of the tables on the way to it, as the document writes them, with a dot
   between, CF_MAX_DEPTH at most (D-293). A document without it has no keys. Borrowed,
   as `p` is, which holds the state; the verdict after the read says that the document
   has something else than a table there. */
typedef struct cfi_part {
    cf_doc_sink        sink;
    const cf_doc_sink* up;
    const char*        name;
    size_t             n;
    size_t      at[CF_FLATTEN_MAX_DEPTH + 1]; /* how much of name the open tables are */
    size_t      ways;                         /* the open tables on the way to it */
    size_t      in;                           /* the open ones in it */
    size_t      skipped;                      /* and in another */
    const char* profiles;  /* the table in it whose tables are profiles; NULL: none */
    cf_bool     in_them;   /* what is skipped is that table (D-301) */
    cf_bool     misplaced; /* and what was refused is in it or in its place */
    cf_bool     refused;
    unsigned    line;
    unsigned    col;
} cfi_part;
#if CF_WITH_INCLUDE
/* `name` NULL is the whole document. */
void    cfi_flatten_part(cf_flatten* f, cfi_part* p, const char* name,
                         const char* profiles);
cf_bool cfi_part_verdict(const cfi_part* p, cf_bool ok, const char* path,
                         cf_error* err);
#endif

/* The internal ConfigForge reader adjusts TOML replay precedence. */
cf_bool cfi_flatten_read(cf_keyspace* ks, const cf_codec* codec, const cf_blob* blob,
                         const cf_doc_sink* given, cf_error* err, cf_arena* scratch);

/* As cf_flatten_decode, from a feed: `work` holds the window and what is longer
   than it, for as long as this call. */
cf_bool cfi_flatten_decode_stream(cf_flatten* f, const cf_codec* codec, cf_feed* in,
                                  cf_arena* work, const char* path, cf_error* err);

#if CF_WITH_EMIT
cf_bool cfi_flatten_decode_overrides(cf_flatten* f, const cf_codec* codec,
                                     const cf_blob* blob, const char* path,
                                     cf_error* err);
#endif

/* `blob` through `codec` into the flattener's key space, bounded by
   cf_decode_budget(blob->n) unless a budget is set already. False
   with `err` set: the codec's reason, or, when the budget refused a
   key, the budget's, naming `path` - whatever the codec said, since
   a refusal from the sink reads to it as a key it could not add. */
CF_NODISCARD CF_API cf_bool cf_flatten_decode(cf_flatten* f, const cf_codec* codec,
                                              const cf_blob* blob, const char* path,
                                              cf_error* err);
#endif /* CF_INTERNAL_API */

struct cf_source;

#if CF_INTERNAL_API

/* A document's bytes through a codec into the key space, at the source's
   rank, the source's definitions deciding lists for a format without
   types: what the file and directory sources do with each file, for a
   source of one's own that has bytes to read. False with `err` set. */
CF_NODISCARD CF_API cf_bool cf_source_read_blob(const struct cf_source* s,
                                                cf_keyspace* ks, const cf_codec* codec,
                                                const cf_blob* blob, const char* path,
                                                cf_error* err);

/* The codec the content of `blob` says (D-73; cf_codec_detect), `own`
   (n of them) a program's codecs looked at first; NULL with `err` set,
   naming `path`, when the bytes are empty, read by no format, or read
   differently by two loose ones. `scratch` is the trial readers' work
   space (cf_blob_arena). What the file and directory sources do for a
   file whose name gives no format. */
CF_API const cf_codec* cf_source_by_content(const cf_codec* const* own, size_t n,
                                            const cf_blob* blob, const char* path,
                                            cf_arena* scratch, cf_error* err);
#endif /* CF_INTERNAL_API */

/* Walk a resolved key space, emitting the document it describes.
   Structure is reconstructed from the sorted keys with nothing built:
   the keys under one prefix are a contiguous run, so the sort is
   already the tree.

   A group of keys is an array when it is exactly the one a reader
   records: the indexes 0 to n - 1 as a reader writes them, none missing,
   and a `count` of n, and nothing else. Any other group is a table, with
   its indexes and `count` as members, so that what is written reads back
   as the same keys; a table with a member called `count` is a table. The
   members of an array come out in index order, whatever they are, and
   carry no name; in a table the scalars come first, then the arrays,
   then the tables, because a format that has written a sub-table's
   header cannot go back to its parent. A selected key that is both a
   scalar and a container prefix is refused as CF_E_KEY, naming the key,
   rather than written as two members with the same name. */
#if CF_INTERNAL_API
CF_NODISCARD CF_API cf_bool cf_doc_emit(const cf_keyspace* ks, const cf_doc_sink* out,
                                        cf_error* err);
#endif /* CF_INTERNAL_API */

/* The same walk, with a say in what is included.
 *
 * An array is all or nothing. Emitting only the members that pass would
 * produce a shorter array than the one that was read, which is a
 * different configuration rather than a subset of one - so a group with
 * any surviving member keeps all of them. */
typedef cf_bool (*cf_emit_pred)(const void* ctx, const cf_entry* e);

#if CF_INTERNAL_API
CF_NODISCARD CF_API cf_bool cf_doc_emit_where(const cf_keyspace* ks,
                                              const cf_doc_sink* out, cf_emit_pred pred,
                                              const void* ctx, cf_error* err);
/* The same for one writer, `how` of these. */
#define CFI_EMIT_OVERRIDES 1u /* preserve decoded array and scalar provenance */
#define CFI_EMIT_XML 2u       /* a table's declarations before its other values */
/* The levels a document written from `ks` may have: the depth of writing, else of
   reading, else CF_MAX_DEPTH. */
CF_NODISCARD int     cfi_doc_write_depth(const cf_keyspace* ks);
CF_NODISCARD cf_bool cfi_doc_emit_how(const cf_keyspace* ks, const cf_doc_sink* out,
                                      cf_emit_pred pred, const void* ctx, unsigned how,
                                      cf_error* err);
#endif /* CF_INTERNAL_API */

#ifdef __cplusplus
}
#endif

#endif /* CONFIGFORGE_CF_FLATTEN_H */
