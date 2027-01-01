/*
 * flatbuffers_internal.h - what flatbuffers.c makes of a binary schema, which its
 * reader and the writer of flatbuffers_emit.c (W-9) go by. Private to
 * lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_FLATBUFFERS_INTERNAL_H
#define CONFIGFORGE_FLATBUFFERS_INTERNAL_H

#include "binscan_internal.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

#include <stddef.h>

#if CF_WITH_FLATBUFFERS

typedef struct fb_bytes {
    const unsigned char* p;
    size_t               n;
} fb_bytes;

typedef struct fb_str {
    const char* p;
    size_t      n;
} fb_str;

/* A table: where it is and where its list of fields is, which the two bytes at each
   place of are a field's distance from the table, or 0. */
typedef struct fb_table {
    size_t   at;
    size_t   list;
    unsigned fields; /* how many the list has */
    unsigned size;
} fb_table;

/* reflection.BaseType */
typedef enum fb_base {
    FB_NONE = 0,
    FB_UTYPE,
    FB_BOOL,
    FB_BYTE,
    FB_UBYTE,
    FB_SHORT,
    FB_USHORT,
    FB_INT,
    FB_UINT,
    FB_LONG,
    FB_ULONG,
    FB_FLOAT,
    FB_DOUBLE,
    FB_STRING,
    FB_VECTOR,
    FB_OBJECT,
    FB_UNION,
    FB_ARRAY,
    FB_VECTOR64
} fb_base;

#define FB_BASES 19u

/* A type. */
typedef struct fb_type {
    fb_base  base;
    fb_base  elem;  /* of a vector and an array */
    unsigned index; /* of the object or the enum, from 1; 0 for none */
    unsigned fixed; /* how many an array has */
} fb_type;

/* An object: a table or a struct. */
typedef struct fb_def {
    fb_str           name;
    size_t           list; /* the first of the offsets to its fields */
    unsigned         n;
    cf_bool          is_struct;
    unsigned         bytes;  /* of a struct */
    unsigned         align;  /* and what its place divides by */
    struct fb_field* fields; /* by their numbers; NULL until it is needed */
    unsigned         most;   /* past the last field that has to be there */
} fb_def;

typedef struct fb_field {
    fb_str   name;
    fb_type  type;
    unsigned at; /* in a struct */
    cf_bool  required;
    cf_bool  wide; /* by an offset of 64 bits */
    cf_bool  is;
    cf_bool  kinds; /* its union's types are in the field before it */
    cf_u64   each;  /* the bytes of it where it is */
    cf_u64   cost;  /* what a value of it is walked as */
} fb_field;

/* The schema, with what is wrong with it and where when something is. */
typedef struct fb_schema {
    fb_bytes    b;
    const char* wrong;
    size_t      at;
    cf_u64      objects;
    size_t      object; /* the first of the offsets to them */
    cf_u64      enums;
    size_t      enumeration;
    fb_table    root;
    cf_u64      walked; /* by the check */
} fb_schema;

typedef enum fb_in { FB_IN_TABLE = 0, FB_IN_STRUCT, FB_IN_LIST } fb_in;

/* What is open. */
typedef struct fb_open {
    fb_in        in;
    unsigned     of; /* a table's and a struct's object */
    fb_table     table;
    size_t       at;    /* of a struct; of a list, its first element */
    cf_u64       next;  /* the number of the field, or of the element, that is next */
    cf_u64       n;     /* how many there are */
    fb_type      type;  /* of an element */
    unsigned     each;  /* and its bytes */
    size_t       which; /* the types of a list of unions, a byte each */
    cfi_row_next row;
} fb_open;

typedef struct fb_scan {
    cfi_bin                b;
    fb_bytes               doc;
    fb_schema              c;
    const cf_codec_schema* schema;
    fb_def*                defs;
    fb_open*               stack;
    int                    depth;
    cf_u64                 walked;
} fb_scan;

/* The schema's objects, and which of them the document is, from 1. */
CF_NODISCARD cf_bool cfi_flatbuffers_load(fb_scan* s, unsigned* which);

/* The fields of an object in the order of their numbers. */
CF_NODISCARD cf_bool cfi_flatbuffers_ready(fb_scan* s, fb_def* d);

/* The bytes of a value of `type` where it is. */
cf_u64 cfi_flatbuffers_each(const fb_scan* s, fb_base base, const fb_type* type);

/* The value numbered `bits` of the enum `index`: its name, and its type of a union. */
CF_NODISCARD cf_bool cfi_flatbuffers_named(fb_scan* s, unsigned index, cf_u64 bits,
                                           fb_str* name, fb_type* type);

/* The four letters that say what a file is, when the schema names some for its root
   and the document is one. */
CF_NODISCARD cf_bool cfi_flatbuffers_mark(fb_scan* s, fb_str* id);

/* The schema does not say what it has to: the program's fault, not the document's. */
cf_bool cfi_flatbuffers_senseless(fb_scan* s, const char* what, const fb_str* in);

#if CF_WITH_EMIT && CF_WITH_DOM
struct cf_dom;

/* How many values the enum `index` has, and the one in the place `i`. */
unsigned             cfi_flatbuffers_symbols(fb_scan* s, unsigned index);
CF_NODISCARD cf_bool cfi_flatbuffers_symbol(fb_scan* s, unsigned index, unsigned i,
                                            fb_str* name, cf_u64* bits);

/* The codec's encode_tree; its `data` is the schema. */
CF_NODISCARD cf_bool cfi_flatbuffers_encode(const cf_codec*      self,
                                            const struct cf_dom* tree, size_t max_depth,
                                            cf_sink* out, cf_error* err);
#endif

#endif /* CF_WITH_FLATBUFFERS */

#endif /* CONFIGFORGE_FLATBUFFERS_INTERNAL_H */
