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

#include <stddef.h>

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

/* One note more. */
CF_NODISCARD cf_bool cfi_te_note_add(cfi_te* t, const cf_dom_node* node,
                                     unsigned field);

/* What a source without types wrote, a YAML file or an INI file, as the type `as`; a
   text that is no value of it stays one. */
void cfi_te_typed(const cf_dom_node* node, cf_type as, cf_value* v);

/* A map's key that is a whole number, written the one way a reader gives it. */
CF_NODISCARD cf_bool cfi_te_whole(const char* p, size_t n, cf_i64* i);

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
