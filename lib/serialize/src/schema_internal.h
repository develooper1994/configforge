/*
 * schema_internal.h - what schema_codec.c asks of the reader of each kind of schema
 * (D-262), and what it lends them. Private to lib/serialize/src: not CF_API, not
 * installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_SCHEMA_INTERNAL_H
#define CONFIGFORGE_SCHEMA_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "binscan_internal.h"

#include <stddef.h>

#if CF_WITH_PROTOBUF
/* Whether the schema is a descriptor set, whole, with its message in it. */
CF_NODISCARD cf_bool cfi_protobuf_check(const cf_codec_schema* schema, cf_error* err);

/* The codec's decode_self; its `data` is the schema. */
CF_NODISCARD cf_bool cfi_protobuf_decode(const cf_codec* self, const cf_blob* in,
                                         const cf_doc_sink* out, cf_error* err);
#endif

#if CF_WITH_THRIFT
/* Whether the schema is what `thrift --gen json` writes, with its struct in it. */
CF_NODISCARD cf_bool cfi_thrift_check(const cf_codec_schema* schema, cf_error* err);

CF_NODISCARD cf_bool cfi_thrift_decode(const cf_codec* self, const cf_blob* in,
                                       const cf_doc_sink* out, cf_error* err);
#endif

#if CF_WITH_FLATBUFFERS
/* Whether the schema is what `flatc --binary --schema` writes, with its table in it. */
CF_NODISCARD cf_bool cfi_flatbuffers_check(const cf_codec_schema* schema,
                                           cf_error*              err);

CF_NODISCARD cf_bool cfi_flatbuffers_decode(const cf_codec* self, const cf_blob* in,
                                            const cf_doc_sink* out, cf_error* err);
#endif

#if CF_WITH_CAPNP
/* Whether the schema is what `capnp compile -o-` writes, with its struct in it. */
CF_NODISCARD cf_bool cfi_capnp_check(const cf_codec_schema* schema, cf_error* err);

CF_NODISCARD cf_bool cfi_capnp_decode(const cf_codec* self, const cf_blob* in,
                                      const cf_doc_sink* out, cf_error* err);
#endif

#define CFI_WITH_SCHEMA                                                                \
    (CF_WITH_PROTOBUF || CF_WITH_THRIFT || CF_WITH_FLATBUFFERS || CF_WITH_CAPNP ||     \
     (CF_WITH_AVRO && CF_WITH_EMIT && CF_WITH_DOM)) /* whose writer makes a schema */

#if CFI_WITH_SCHEMA
/* The refusal of a schema, at `p` in it: the program's, when its codec is made. */
cf_bool cfi_schema_bad(const cf_codec_schema* schema, const unsigned char* p,
                       int reason, const char* what, cf_error* err);

/* Whether the program asks for the extensions of a schema; a structure from before 2.8
   has no member for it, and is not looked at past its size. */
cf_bool cfi_schema_extends(const cf_codec_schema* schema);

/* The hash of a name, after `h`: CFI_SCHEMA_HASH before the first part of one. */
#define CFI_SCHEMA_HASH 2166136261u
cf_u32 cfi_schema_hash(cf_u32 h, const char* p, size_t n);

/* Room for one more after the `n` of `*cap` at `old`, each of `each` bytes: `old`, or
   what they were moved to; NULL when there is none, with the error. */
void* cfi_schema_room(cfi_bin* s, void* old, unsigned n, unsigned* cap, size_t each);

/* Room in the work storage for `n` of `each` bytes, and NULL with the error. */
void* cfi_schema_again(cfi_bin* s, unsigned n, size_t each);

/* A number, and which of a schema's things has it. */
typedef struct cfi_schema_order {
    cf_i64   number;
    unsigned at;
} cfi_schema_order;

/* The `n` numbers of `of` from the least, those that are one in the order they came:
   runs of 1, 2, 4... are merged from one half of the room to the other, and the half
   that has them all is returned. */
const cfi_schema_order* cfi_schema_merge(cfi_schema_order* of, unsigned n);
#endif

#endif /* CONFIGFORGE_SCHEMA_INTERNAL_H */
