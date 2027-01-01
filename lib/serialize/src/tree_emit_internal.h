/*
 * tree_emit_internal.h - what the writers that go over a whole document by a schema
 * share (D-339): the refusal of a value with its path, the schema's names, a table's
 * members in the order of their fields, and the value that a text without a type is.
 * Private to lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_TREE_EMIT_INTERNAL_H
#define CONFIGFORGE_TREE_EMIT_INTERNAL_H

#include "binscan_internal.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_dom.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"
#include "dom_internal.h"

#include <stddef.h>
#include <string.h>

#if (CF_WITH_PROTOBUF || CF_WITH_THRIFT || CF_WITH_AVRO || CF_WITH_FLATBUFFERS ||      \
     CF_WITH_CAPNP) &&                                                                 \
    CF_WITH_EMIT && CF_WITH_DOM
#define CFI_WITH_TREE_EMIT 1
#else
#define CFI_WITH_TREE_EMIT 0
#endif

#if CFI_WITH_TREE_EMIT

/* A name of the schema: number `is`, from 0, in the message, struct or enum `of`. */
typedef struct cfi_te_name {
    const char* p;
    size_t      n;
    unsigned    of;
    unsigned    is;
} cfi_te_name;

/* A member of a table, and the field that it is. */
typedef struct cfi_te_note {
    const cf_dom_node* node;
    unsigned           field;
} cfi_te_note;

typedef struct cfi_te {
    cfi_bin        b; /* for the work storage and the error */
    cf_arena*      ar;
    cf_doc_sink    lend; /* the work storage, which is the arena's */
    cfi_te_name*   names;
    unsigned       nnames;
    unsigned*      slots; /* which name, from 1, by its hash */
    unsigned       mask;
    cfi_te_note*   notes;
    unsigned       nnotes;
    unsigned       cnotes;
    cf_bool        nulls; /* a null too is a member */
    unsigned char* buf;   /* what is written, from the start */
    size_t         n;
    size_t         cap;
} cfi_te;

/* An arena, and the work storage that it lends; freed by the caller. */
CF_NODISCARD cf_bool cfi_te_open(cfi_te* t, const cf_codec* self, const char* format,
                                 cf_error* err);

/* `node` is refused: "name: 'a.b[2].c': what". */
cf_bool cfi_te_fail(const cfi_te* t, const cf_dom_node* node, int reason,
                    const char* what);

/* `node` is without the member `p`, which it has to have. */
cf_bool cfi_te_lacks(const cfi_te* t, const cf_dom_node* node, const char* p, size_t n);

/* Room for `n` names, and then each; those of one `of` come one after another, in the
   order of `is`. */
CF_NODISCARD cf_bool cfi_te_names(cfi_te* t, unsigned n);
void cfi_te_named(cfi_te* t, unsigned of, unsigned is, const char* p, size_t n);

/* Which of `of` has the name; CFI_TREE_NONE when none has. */
#define CFI_TREE_NONE 0xFFFFFFFFu
unsigned cfi_te_find(const cfi_te* t, unsigned of, const char* p, size_t n);

/* The members of the table `node`, whose fields are `of`'s, as notes after those that
   are there, by their fields. A null is not there, without `nulls`; a name that `of`
   has not and a field given twice are refused. */
CF_NODISCARD cf_bool cfi_te_members(cfi_te* t, const cf_dom_node* node, unsigned of);

/* No two members of the table `node` have one name. What a map's names are is the
   document's to say, so that they are looked up by nothing that it could foresee. */
CF_NODISCARD cf_bool cfi_te_apart(cfi_te* t, const cf_dom_node* node);

/* One note more. */
CF_NODISCARD cf_bool cfi_te_note_add(cfi_te* t, const cf_dom_node* node,
                                     unsigned field);

/* What a source without types wrote, a YAML file or an INI file, as the type `as`; a
   text that is no value of it stays one. */
void cfi_te_typed(const cf_dom_node* node, cf_type as, cf_value* v);

/* A map's key that is a whole number, written the one way a reader gives it. */
CF_NODISCARD cf_bool cfi_te_whole(const char* p, size_t n, cf_i64* i);

#define CFI_TE_GROUPS 56 /* the bits of a number that eight groups hold */

/* A number below 2^56 in groups of seven bits, the lowest first, each but the last with
   its top bit set: `*n` bytes of the word, its others zero. How many is counted and not
   asked about, for a processor cannot foresee it. */
CF_INLINE cf_u64 cfi_te_groups(cf_u64 u, unsigned* n) {
    const cf_u64   tops = ((cf_u64)0x80808080u << 32) | (cf_u64)0x80808080u;
    const unsigned more = (((u >> 7) != 0u) ? 1u : 0u) + (((u >> 14) != 0u) ? 1u : 0u) +
                          (((u >> 21) != 0u) ? 1u : 0u) +
                          (((u >> 28) != 0u) ? 1u : 0u) +
                          (((u >> 35) != 0u) ? 1u : 0u) +
                          (((u >> 42) != 0u) ? 1u : 0u) + (((u >> 49) != 0u) ? 1u : 0u);
    cf_u64         x    = u;

    /* 56 bits in two halves of 28, those in two of 14, and those in two of 7. */
    x  = ((x << 4) & ((cf_u64)0x0FFFFFFFu << 32)) | (x & 0x0FFFFFFFu);
    x  = ((x << 2) & (((cf_u64)0x3FFF0000u << 32) | 0x3FFF0000u)) |
         (x & (((cf_u64)0x00003FFFu << 32) | 0x00003FFFu));
    x  = ((x << 1) & (((cf_u64)0x7F007F00u << 32) | 0x7F007F00u)) |
         (x & (((cf_u64)0x007F007Fu << 32) | 0x007F007Fu));
    *n = more + 1u;
    return x | ((tops >> 8) >> (8u * (7u - more)));
}

/* The same of any number, at `to`, which has room for ten: how many bytes it takes. */
CF_INLINE size_t cfi_te_varint(unsigned char* to, cf_u64 u) {
    cf_u64 x = u;
    size_t i = 0u;

#if CF_WORD_LITTLE
    if (u < ((cf_u64)1 << CFI_TE_GROUPS)) {
        unsigned     n = 0u;
        const cf_u64 w = cfi_te_groups(u, &n);

        (void)memcpy(to, &w, sizeof w);
        return (size_t)n;
    }
#endif
    while (x > 0x7Fu) {
        to[i] = (unsigned char)((x & 0x7Fu) | 0x80u);
        x >>= 7;
        ++i;
    }
    to[i] = (unsigned char)x;
    return i + 1u;
}

/* The `n` low bytes of a number, 4 or 8 of them, the lowest first. */
CF_INLINE void cfi_te_fixed(unsigned char* to, cf_u64 u, size_t n) {
#if CF_WORD_LITTLE
    if (n == 8u) {
        (void)memcpy(to, &u, 8u);
    } else {
        const cf_u32 low = (cf_u32)(u & 0xFFFFFFFFu);

        (void)memcpy(to, &low, 4u);
    }
#else
    size_t i;

    for (i = 0u; i < n; ++i) {
        to[i] = (unsigned char)((u >> (8u * i)) & 0xFFu);
    }
#endif
}

/* `n` bytes more at the end of what is written; NULL with the error. */
unsigned char* cfi_te_room(cfi_te* t, size_t n);

#if CF_WITH_REAL
/* The double that `v` is: a real, a whole number that a double has as it is, or the
   text that a reader gives for one that is not finite. NULL, or what is wrong. */
const char* cfi_te_real(const cf_value* v, double* d);
#endif

/* The same as its 64 bits, or with `single` the 32 of a float in the low ones. */
const char* cfi_te_point(cf_bool single, const cf_value* v, cf_u64* u);

/* A whole number of `width` bits, one of them a sign's with `minus`: its 64 bits. NULL,
   or what is wrong. */
const char* cfi_te_integer(unsigned width, cf_bool minus, cf_i64 i, cf_u64* u);

#endif /* CFI_WITH_TREE_EMIT */

#endif /* CONFIGFORGE_TREE_EMIT_INTERNAL_H */
