/*
 * protobuf_internal.h - the tables that protobuf.c makes of a descriptor set, which its
 * reader and the writer of protobuf_emit.c (W-6) go by. Private to lib/serialize/src:
 * not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_PROTOBUF_INTERNAL_H
#define CONFIGFORGE_PROTOBUF_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

#include <stddef.h>

#if CF_WITH_PROTOBUF

#define PB_U32_MAX 0xFFFFFFFFu

/* The wire types. */
#define PB_VARINT 0u
#define PB_FIXED64 1u
#define PB_LEN 2u
#define PB_START 3u
#define PB_END 4u
#define PB_FIXED32 5u

/* The types of a field, by descriptor.proto's numbers. */
typedef enum pb_kind {
    PB_NONE = 0,
    PB_DOUBLE,
    PB_FLOAT,
    PB_INT64,
    PB_UINT64,
    PB_INT32,
    PB_F64, /* fixed64 */
    PB_F32,
    PB_BOOL,
    PB_STRING,
    PB_GROUP,
    PB_MESSAGE,
    PB_BYTES,
    PB_UINT32,
    PB_ENUM,
    PB_SF32,
    PB_SF64,
    PB_SINT32,
    PB_SINT64
} pb_kind;

typedef struct pb_str {
    const char* p;
    size_t      n;
} pb_str;

/* What a schema says of how a field is written, each part of it 0 where it says
   nothing: the numbers of descriptor.proto's FeatureSet. */
typedef struct pb_says {
    unsigned char presence; /* 1 explicit, 2 implicit, 3 required */
    unsigned char lists;    /* 1 packed, 2 one by one */
    unsigned char messages; /* 1 with a length, 2 as a group */
} pb_says;

typedef struct pb_field {
    pb_str   name;
    unsigned number;
    pb_kind  kind;
    cf_bool  repeated;
    cf_bool  required;
    unsigned type;  /* of a message and an enum */
    unsigned oneof; /* from 1; 0 is none */
    unsigned ext;   /* the extension that it is, from 1; 0 is none */
    pb_says  says;  /* its own; after cfi_protobuf_tables, what holds for it */
    /* while a message is gone through */
    cf_u64   turn; /* the last message that had it */
    unsigned group;
} pb_field;

typedef struct pb_symbol {
    pb_str name;
    cf_i64 number;
} pb_symbol;

typedef struct pb_type {
    unsigned def;
    unsigned first; /* of its fields, or its symbols, which are by number */
    unsigned n;
    unsigned required; /* how many fields a message has to have */
    cf_bool  map;      /* the entry of a map: a key and a value */
    cf_bool  symbols;  /* an enum */
    cf_i64   normal;   /* an enum's value where none is said: its first */
} pb_type;

typedef struct pb_oneof {
    cf_u64   turn;
    unsigned field; /* the member that the message has */
} pb_oneof;

/* The wire type of a kind. */
unsigned cfi_protobuf_wire(pb_kind k);

#if CF_WITH_EMIT && CF_WITH_DOM
/* The tables of a schema's message, the type 0, and all it reaches. */
typedef struct cfi_pb_tables {
    const pb_type*   types;
    unsigned         ntypes;
    const pb_field*  fields;
    unsigned         nfields;
    const pb_symbol* symbols;
    unsigned         nsymbols;
    pb_oneof*        oneofs;
} cfi_pb_tables;

/* They are in the work storage that `lend` gives. */
CF_NODISCARD cf_bool cfi_protobuf_tables(const cf_codec_schema* schema,
                                         const cf_doc_sink* lend, cfi_pb_tables* to,
                                         cf_error* err);

/* The codec's encode_tree; its `data` is the schema. */
CF_NODISCARD cf_bool cfi_protobuf_encode(const cf_codec*      self,
                                         const struct cf_dom* tree, size_t max_depth,
                                         cf_sink* out, cf_error* err);
#endif

#endif /* CF_WITH_PROTOBUF */

#endif /* CONFIGFORGE_PROTOBUF_INTERNAL_H */
