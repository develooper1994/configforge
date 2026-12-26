/*
 * treescan_internal.h - what the readers of a configuration's own languages share
 * (D-143 to D-146): a text document under a cursor, with its lines, its refusals and
 * its numbers; and the document as a tree, for a language in which a table may be
 * written in several places. Private to lib/serialize/src: not CF_API, not installed,
 * not a promise. C89.
 */

#ifndef CONFIGFORGE_TREESCAN_INTERNAL_H
#define CONFIGFORGE_TREESCAN_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "configforge/cf_value.h"
#include "window_internal.h"

#include <stddef.h>

#define CFI_WITH_TREE (CF_WITH_HCL || CF_WITH_HOCON || CF_WITH_KDL)
#define CFI_WITH_CURSOR (CF_WITH_PLIST || CF_WITH_XML || CFI_WITH_TREE)

#if CFI_WITH_CURSOR

typedef struct cfi_cur {
    const char*        p;
    const char*        base;
    const char*        end;
    cf_text_track      tr;
    const char*        file;
    const cf_doc_sink* out;
    cf_error*          err;
    unsigned           numbers; /* CF_NUMBERS_* the sink asked for */
} cfi_cur;

/* A place, kept while the cursor goes on. */
typedef struct cfi_spot {
    const char*  at;
    unsigned int line;
    unsigned int col;
} cfi_spot;

/* Over a whole document, past its byte order mark; `unnamed` is what a blob with no
   name is called. */
void cfi_cur_open(cfi_cur* c, const cf_blob* in, const cf_doc_sink* out,
                  const char* unnamed, cf_error* err);

void cfi_cur_here(const cfi_cur* c, cfi_spot* w);

/* The refusals: each returns CF_FALSE, with the error.
   "<file>:<line>:<column>: <what>" */
cf_bool cfi_cur_fail_at(cfi_cur* c, const cfi_spot* w, int reason, const char* what);
cf_bool cfi_cur_fail(cfi_cur* c, int reason, const char* what);
/* "<what> '<text>'" */
cf_bool cfi_cur_fail_text(cfi_cur* c, const cfi_spot* w, int reason, const char* what,
                          const char* text, size_t n);
/* The nesting is past CF_MAX_DEPTH. */
cf_bool cfi_cur_deep(cfi_cur* c, const cfi_spot* w);
/* The sink refused a value: its name is no key, or there was no room. */
cf_bool cfi_cur_refused(cfi_cur* c, const cfi_spot* w, const char* name, size_t nlen);

/* Past one byte, and past `n` that are there, counting the lines. */
void cfi_cur_step(cfi_cur* c);
void cfi_cur_steps(cfi_cur* c, size_t n);
/* Past `n` that are there and have no line feed among them; to the next line feed, or
   the end. */
void cfi_cur_past(cfi_cur* c, size_t n);
void cfi_cur_line(cfi_cur* c);

/* How many bytes at the cursor stand in quotes as they are: up to a quote, a backslash
   or a control below 20. */
size_t cfi_cur_plain(const cfi_cur* c);

/* Whether the bytes at the cursor are `what`. */
CF_NODISCARD cf_bool cfi_cur_sees(const cfi_cur* c, const char* what);

/* `n` bytes after the `have` of `g`, with room for one more; and a character. */
CF_NODISCARD cf_bool cfi_cur_put(cfi_cur* c, cfi_gather* g, size_t* have, const char* p,
                                 size_t n);

/* A decimal number as a value: an integer when `real` is not set, and as the sink
   asked for those that have no place (D-241). */
CF_NODISCARD cf_bool cfi_cur_number(cfi_cur* c, const cfi_spot* w, const char* p,
                                    size_t n, cf_bool real, cf_value* v);

/* A value to the sink; a number with its `n` bytes in the document at `literal`, which
   is NULL for every other (D-241). */
CF_NODISCARD cf_bool cfi_cur_emit(cfi_cur* c, const cfi_spot* w, const char* name,
                                  size_t nlen, const cf_value* v, cf_bool textual,
                                  const char* literal, size_t n);

#endif /* CFI_WITH_CURSOR */

#if CFI_WITH_TREE

/* The escape at the cursor, which is on the letter after the backslash, into `g`. */
CF_NODISCARD cf_bool cfi_cur_escape(cfi_cur* c, const cf_text_esc_family* family,
                                    cfi_gather* g, size_t* have);

typedef enum cfi_kind { CFI_SCALAR = 0, CFI_TABLE, CFI_ARRAY } cfi_kind;

/* A value, by its number in the tree: 0 is the table at the top, and is no child, so 0
   is also "none". Its name and its text are the document's bytes or the sink's. */
typedef struct cfi_node {
    const char*   name;
    size_t        nlen;
    cfi_spot      at;
    cf_value      v; /* a scalar's */
    cf_u32        parent;
    cf_u32        first; /* its children, in order */
    cf_u32        last;
    cf_u32        next;
    cf_u32        chain; /* the next in its bucket */
    unsigned char kind;  /* cfi_kind */
    unsigned char flags; /* the reader's own */
    unsigned char depth;
    unsigned char number; /* a scalar that a number at `at` says */
    cf_bool       textual;
    cf_bool       dead; /* a later one took its place */
} cfi_node;

typedef struct cfi_tree {
    cfi_cur*  c;
    cfi_node* is;
    size_t    n;
    size_t    cap; /* in bytes */
    cf_u32*   buckets;
    size_t    nbuckets;
    cf_u32    seed;
} cfi_tree;

/* A tree of one empty table. CF_FALSE when the sink lends no work storage. */
CF_NODISCARD cf_bool cfi_tree_open(cfi_tree* t, cfi_cur* c, const cfi_spot* at);

/* A child after the others of `parent`; its name is as `cfi_tree_keep` has it, or NULL
   in an array. A container past CF_MAX_DEPTH is refused. */
CF_NODISCARD cf_bool cfi_tree_add(cfi_tree* t, cf_u32 parent, cfi_kind kind,
                                  const char* name, size_t nlen, const cfi_spot* at,
                                  cf_u32* id);

/* The child of a table by its name, the last that was added and not replaced, or 0. */
CF_NODISCARD cf_u32 cfi_tree_find(const cfi_tree* t, cf_u32 parent, const char* name,
                                  size_t nlen);

/* What a value of a name that the table has already does to those before it: scalars
   stand all, the later wins as in every format; else the earlier go. */
void cfi_tree_replace(cfi_tree* t, cf_u32 old, cfi_kind kind);

/* A scalar that turns out to be a table or an array: those of its name before it go.
   Past CF_MAX_DEPTH it is refused. */
CF_NODISCARD cf_bool cfi_tree_turn(cfi_tree* t, cf_u32 id, cfi_kind kind);

/* `n` bytes that stay: a copy in the sink's work storage. */
CF_NODISCARD cf_bool cfi_tree_keep(cfi_cur* c, const char* p, size_t n,
                                   const char** kept);

/* The whole of it to the sink. */
CF_NODISCARD cf_bool cfi_tree_emit(cfi_tree* t);

#endif /* CFI_WITH_TREE */

#endif /* CONFIGFORGE_TREESCAN_INTERNAL_H */
