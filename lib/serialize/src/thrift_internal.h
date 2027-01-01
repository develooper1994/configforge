/*
 * thrift_internal.h - the tables that thrift.c makes of the Thrift compiler's JSON,
 * which its reader and the writer of thrift_emit.c (W-7) go by. Private to
 * lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_THRIFT_INTERNAL_H
#define CONFIGFORGE_THRIFT_INTERNAL_H

#include "binscan_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "schema_internal.h"

#include <stddef.h>

#if CF_WITH_THRIFT

typedef enum th_kind {
    TH_NONE = 0,
    TH_BOOL,
    TH_BYTE,
    TH_I16,
    TH_I32,
    TH_I64,
    TH_DOUBLE,
    TH_STRING,
    TH_UUID,
    TH_STRUCT,
    TH_LIST,
    TH_SET,
    TH_MAP,
    TH_BINARY, /* a string's bytes on the wire, */
    TH_ENUM    /* and an i32's: only a schema says these */
} th_kind;

typedef struct th_str {
    const char* p;
    size_t      n;
} th_str;

/* A type. Number 0 is none. */
typedef struct th_type {
    th_kind  kind;
    unsigned key;  /* of a map */
    unsigned elem; /* of a map, a list and a set */
    th_str   name; /* of a struct and an enum */
    unsigned is;   /* and which it is, from 1 when it was found */
} th_type;

typedef struct th_field {
    th_str   name;
    cf_i64   id;
    cf_bool  numbered; /* the schema said the id */
    cf_bool  required;
    unsigned type;
} th_field;

typedef struct th_symbol {
    th_str name;
    cf_i64 number;
} th_symbol;

/* A struct and its fields, or an enum and its symbols. */
typedef struct th_def {
    th_str   name;
    unsigned first;
    unsigned n;
    unsigned required;
    cf_bool  one;    /* a union, which has one field */
    cf_bool  sorted; /* by their numbers, and looked over */
} th_def;

/* A list that grows. */
typedef struct th_defs {
    th_def*                 is;
    unsigned                n;
    unsigned                cap;
    const cfi_schema_order* by; /* the hash of the name */
} th_defs;

struct th_open; /* what is open in a document that is read */

typedef struct th_scan {
    cfi_bin                b;
    const cf_codec_schema* schema;
    cf_bool                compact;
    th_type*               types;
    unsigned               ntypes;
    unsigned               ctypes;
    th_field*              fields;
    unsigned               nfields;
    unsigned               cfields;
    th_symbol*             symbols;
    unsigned               nsymbols;
    unsigned               csymbols;
    th_defs                structs;
    th_defs                enums;
    struct th_open*        stack;
    int                    depth;
    unsigned*              seen; /* a bit for each field of each open struct */
    unsigned               nseen;
    unsigned               cseen;
    unsigned               bare;     /* a boolean that its field's head has: 1 or 2 */
    char                   key[40];  /* a map's, when it is a number or a UUID */
    char                   text[40]; /* a UUID */
} th_scan;

/* The schema of `s->schema` as tables, and its struct as the definition `*top`. */
CF_NODISCARD cf_bool cfi_thrift_load(th_scan* s, unsigned* top);

/* Which struct the type `type` is, from 0, its fields in the order of their numbers and
   looked over. */
CF_NODISCARD cf_bool cfi_thrift_struct(th_scan* s, unsigned type, unsigned* which);

/* And which enum. */
CF_NODISCARD cf_bool cfi_thrift_enum(th_scan* s, unsigned type, unsigned* which);

/* The fields of the struct `which` in the order of their numbers, looked over. */
CF_NODISCARD cf_bool cfi_thrift_ready(th_scan* s, unsigned which);

/* The schema makes no sense, found by the document that needs it. */
cf_bool cfi_thrift_senseless(const th_scan* s, const th_str* in, const char* what);

#if CF_WITH_EMIT && CF_WITH_DOM
/* The codec's encode_tree; its `data` is the schema. */
CF_NODISCARD cf_bool cfi_thrift_encode(const cf_codec* self, const struct cf_dom* tree,
                                       size_t max_depth, cf_sink* out, cf_error* err);
#endif

#endif /* CF_WITH_THRIFT */

#endif /* CONFIGFORGE_THRIFT_INTERNAL_H */
