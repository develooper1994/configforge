/*
 * schema_internal.h - what schema_codec.c asks of the reader of each kind of schema
 * (D-262). Private to lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_SCHEMA_INTERNAL_H
#define CONFIGFORGE_SCHEMA_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

#if CF_WITH_PROTOBUF
/* Whether the schema is a descriptor set, whole, with its message in it. */
CF_NODISCARD cf_bool cfi_protobuf_check(const cf_codec_schema* schema, cf_error* err);

/* The codec's decode_self; its `data` is the schema. */
CF_NODISCARD cf_bool cfi_protobuf_decode(const cf_codec* self, const cf_blob* in,
                                         const cf_doc_sink* out, cf_error* err);
#endif

#endif /* CONFIGFORGE_SCHEMA_INTERNAL_H */
