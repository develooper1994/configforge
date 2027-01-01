/*
 * capnp_internal.h - what capnp.c makes of a compiled schema, which its reader and the
 * writer of capnp_emit.c (W-9) go by. Private to lib/serialize/src: not CF_API, not
 * installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_CAPNP_INTERNAL_H
#define CONFIGFORGE_CAPNP_INTERNAL_H

#include "binscan_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "schema_internal.h"

#include <stddef.h>

#if CF_WITH_CAPNP

/* A message: its bytes, and its table of segments, which begins with their number. */
typedef struct cp_msg {
    const unsigned char* p;
    size_t               n;
    unsigned             segments;
    const size_t*        starts; /* of each segment, and the end of the last; or NULL */
} cp_msg;

typedef struct cp_str {
    const char* p;
    size_t      n;
} cp_str;

/* The bytes of a segment. */
typedef struct cp_seg {
    size_t lo;
    size_t hi;
} cp_seg;

/* A struct where it is: its numbers from `at` on, `bits` of them, and then its
   pointers. An element of a list is one too, of one number or of one pointer. */
typedef struct cp_struct {
    size_t   at;
    cf_u32   bits;
    unsigned ptrs;
    cp_seg   seg;
} cp_struct;

typedef struct cp_list {
    size_t    at; /* where its pointer leads */
    cf_u64    n;
    cf_u32    step;  /* the bits from one element to the next */
    cf_bool   whole; /* its elements are structs, and may be read as such */
    cp_struct first;
} cp_list;

typedef enum cp_kind { CP_NULL = 0, CP_STRUCT, CP_LIST, CP_OTHER } cp_kind;

/* What a pointer leads to: its word, whose low half has no meaning after a far one. */
typedef struct cp_ref {
    cp_kind kind;
    size_t  at;
    cp_seg  seg;
    cf_u32  high;
} cp_ref;

/* schema.capnp's Type, by the tag of its union */
typedef enum cp_base {
    CP_VOID = 0,
    CP_BOOL,
    CP_INT8,
    CP_INT16,
    CP_INT32,
    CP_INT64,
    CP_UINT8,
    CP_UINT16,
    CP_UINT32,
    CP_UINT64,
    CP_FLOAT32,
    CP_FLOAT64,
    CP_TEXT,
    CP_DATA,
    CP_OF_LIST,
    CP_ENUM,
    CP_OF_STRUCT,
    CP_INTERFACE,
    CP_ANY,
    CP_GROUP /* of a field, which is not a type there */
} cp_base;

#define CP_BASES 19u

#define CP_NO_TAG 0xFFFFu

typedef struct cp_type {
    cp_base   base;
    unsigned  of;   /* a struct's, a group's and an enum's node */
    cp_struct elem; /* a list's element: its Type */
} cp_type;

typedef struct cp_field {
    cp_str    name;
    cp_type   type;
    cf_u32    at;     /* a number's place, in its own width; a pointer's number */
    unsigned  tag;    /* of a union's member; CP_NO_TAG of another field */
    cf_u64    none;   /* the bits of its default */
    cp_struct unless; /* its default as the schema has it */
} cp_field;

/* A node: a struct, a group, an enum or what no document has. */
typedef struct cp_def {
    cp_str    name; /* without its file */
    cp_str    path; /* with it */
    cf_u64    id;
    unsigned  kind;
    cf_bool   is_group;
    unsigned  words; /* the struct's, as the schema has them */
    unsigned  ptrs;
    unsigned  tags; /* the members of its union, and where the tag is */
    cf_u32    tag_at;
    cp_list   list;   /* its fields, or its enumerants */
    cp_field* fields; /* NULL until they are needed */
} cp_def;

/* The schema, with what is wrong with it and where when something is. */
typedef struct cp_schema {
    cp_msg                  m;
    const char*             wrong;
    size_t                  at;
    cp_list                 nodes;
    const cfi_schema_order* order; /* of the nodes, by their ids; NULL in the check */
    cf_u64                  walked;
} cp_schema;

/* What is open: a struct, a group of one, or a list. */
typedef struct cp_frame {
    const cp_msg* m;  /* the message that it is in: the schema's for a default */
    unsigned      of; /* a struct's and a group's node */
    cf_bool       is_list;
    cf_bool       told; /* the sink has been told of it */
    cp_str        name;
    cp_struct     is;
    unsigned      tag; /* of its union */
    cp_list       list;
    cp_type       type; /* of an element */
    cf_u64        next; /* the field, or the element, that is next */
    cf_u64        n;    /* how many there are */
    cfi_row_next  row;
} cp_frame;

typedef struct cp_scan {
    cfi_bin                b;
    cp_msg                 doc;
    const cp_msg*          m;     /* the message that is read from: `doc` or `c.m` */
    size_t                 shown; /* where in `doc` what is read from `c.m` stands */
    cp_schema              c;
    const cf_codec_schema* schema;
    cp_def*                defs;
    cp_frame*              stack;
    int                    depth;
    int                    told; /* how many of what is open the sink knows of */
    cf_u64                 walked;
} cp_scan;

/* The schema's nodes, in the order of their ids, and which of them the document is. */
CF_NODISCARD cf_bool cfi_capnp_load(cp_scan* s, unsigned* which);

/* The fields of a struct or a group. */
CF_NODISCARD cf_bool cfi_capnp_ready(cp_scan* s, cp_def* d);

/* The type that the struct `t` of the schema is. */
CF_NODISCARD cf_bool cfi_capnp_type(cp_schema* c, const cp_struct* t, cp_type* type);

/* The name of an enum's value, "" when it has none. */
CF_NODISCARD cf_bool cfi_capnp_symbol(cp_scan* s, unsigned of, cf_u64 bits,
                                      cp_str* name);

/* The bits that a value of a type has where it is; 0 for one that is a pointer, and for
   nothing. */
unsigned cfi_capnp_width(cp_base base);

/* What is wrong with the schema, the first time; and an error of it: the program's
   fault, not the document's. */
cf_bool cfi_capnp_bad(cp_schema* c, size_t at, const char* wrong);
cf_bool cfi_capnp_senseless(cp_scan* s);

#if CF_WITH_EMIT && CF_WITH_DOM
struct cf_dom;

/* The codec's encode_tree; its `data` is the schema. */
CF_NODISCARD cf_bool cfi_capnp_encode(const cf_codec* self, const struct cf_dom* tree,
                                      size_t max_depth, cf_sink* out, cf_error* err);
#endif

#endif /* CF_WITH_CAPNP */

#endif /* CONFIGFORGE_CAPNP_INTERNAL_H */
