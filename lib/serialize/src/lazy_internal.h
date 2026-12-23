/*
 * lazy_internal.h - what lazy.c, json.c and cbor.c share (M-15, D-180).
 * Private to lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_LAZY_INTERNAL_H
#define CONFIGFORGE_LAZY_INTERNAL_H

#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

#if CF_WITH_LAZY

/* What an entry is. A name is followed by its member's entry. */
enum { CFI_LAZY_TABLE = 0, CFI_LAZY_ARRAY = 1, CFI_LAZY_SCALAR = 2, CFI_LAZY_NAME = 3 };

/* Where it begins, and `next`, the entry after it and all it holds, times 4,
   with what it is. */
typedef struct cfi_lazy_entry {
    cf_u32 at;
    cf_u32 link;
} cfi_lazy_entry;

/* An open container of a CBOR document. */
typedef struct cfi_lazy_level {
    cf_u64  left; /* the entries to come, unless it has no count */
    cf_bool indef;
    cf_bool table;
} cfi_lazy_level;

typedef struct cfi_lazy_index {
    cfi_lazy_entry*     e;
    size_t              n;
    size_t              len; /* the document's bytes */
    size_t              cap;
    const cf_allocator* alloc;
    const char*         name;
    cf_error*           err;
    int                 depth;
    cf_u32              open[CF_MAX_DEPTH + 1]; /* the open containers' entries */
    cfi_lazy_level      level[CF_MAX_DEPTH + 1];
} cfi_lazy_index;

/* An entry at byte `at`; a container is open until cfi_lazy_close. CF_FALSE with
   the index's error for no room. A NULL index keeps nothing. */
CF_NODISCARD cf_bool cfi_lazy_add(cfi_lazy_index* ix, unsigned kind, size_t at);
void                 cfi_lazy_close(cfi_lazy_index* ix);

/* A sink for the one value a reader gives it. A text it does not know to be the
   document's own bytes (`slice`) is copied into `ar`. */
typedef struct cfi_lazy_got {
    cf_value  v;
    cf_arena* ar;
    char*     kept; /* what reserve_text lent last */
    cf_bool   slice;
    cf_bool   full; /* no room */
} cfi_lazy_got;
void cfi_lazy_sink(cfi_lazy_got* g, cf_arena* ar, cf_doc_sink* out);

#if CF_WITH_JSON
CF_NODISCARD cf_bool cfi_json_lazy_index(const cf_blob* in, cf_bool json5,
                                         cfi_lazy_index* ix, cf_error* err);
/* Whether the name at byte `at` is `name`. */
CF_NODISCARD cf_bool cfi_json_lazy_named(const cf_blob* in, cf_bool json5, size_t at,
                                         const char* name, size_t n);
/* The name at byte `at`: its length, and in `buf` with a NUL when it is below
   `cap`. */
size_t cfi_json_lazy_name(const cf_blob* in, cf_bool json5, size_t at, char* buf,
                          size_t cap);
/* The value at byte `at`, in a table or an array. */
CF_NODISCARD cf_bool cfi_json_lazy_value(const cf_blob* in, cf_bool json5, size_t at,
                                         cf_bool in_table, cf_arena* ar, cf_value* v,
                                         cf_error* err);
#endif

#if CF_WITH_CBOR
CF_NODISCARD cf_bool cfi_cbor_lazy_index(const cf_blob* in, cfi_lazy_index* ix,
                                         cf_error* err);
CF_NODISCARD cf_bool cfi_cbor_lazy_named(const cf_blob* in, size_t at, const char* name,
                                         size_t n);
size_t cfi_cbor_lazy_name(const cf_blob* in, size_t at, char* buf, size_t cap);
CF_NODISCARD cf_bool cfi_cbor_lazy_value(const cf_blob* in, size_t at, cf_arena* ar,
                                         cf_value* v, cf_error* err);
#endif

#endif /* CF_WITH_LAZY */

#endif /* CONFIGFORGE_LAZY_INTERNAL_H */
