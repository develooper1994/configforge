/*
 * schema_codec.c - a codec made of a schema the program holds, for the formats whose
 * bytes do not say what they are (D-148, D-262). C89.
 */

#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "schema_internal.h"

#include <stddef.h>
#include <string.h>

typedef cf_bool (*sc_decode)(const cf_codec* self, const cf_blob* in,
                             const cf_doc_sink* out, cf_error* err);

/* The reader of the schema's kind, its schema checked; NULL with `err` set. */
static sc_decode sc_reader(const cf_codec_schema* s, cf_error* err) {
    sc_decode reader = NULL;

    if (s->kind == CF_SCHEMA_PROTOBUF) {
#if CF_WITH_PROTOBUF
        if (cfi_protobuf_check(s, err)) {
            reader = cfi_protobuf_decode;
        }
#else
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, s->name,
                           "schema '%s': this build was compiled without "
                           "CF_WITH_PROTOBUF",
                           s->name);
#endif
    } else {
        (void)cf_error_set(err, CF_E_DEFINITION, NULL, s->name,
                           "schema '%s': no kind of schema is numbered %d", s->name,
                           s->kind);
    }
    return reader;
}

cf_bool cf_schema_codec_sized(cf_codec* out, size_t out_size,
                              const cf_codec_schema* schema, cf_error* err) {
    sc_decode reader;

    if ((out == NULL) ||
        (out_size < (offsetof(cf_codec, data) + sizeof(const void*)))) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, NULL,
                            "this cf_codec is %zu bytes, from before 1.5, and has no "
                            "room for a schema",
                            out_size);
    }
    (void)memset(out, 0, out_size);
    if (schema == NULL) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, NULL, "no schema");
    }
    if (schema->size < (offsetof(cf_codec_schema, unknown) + sizeof(int))) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, NULL,
                            "a schema without its size (CF_CODEC_SCHEMA_INIT)");
    }
    if ((schema->name == NULL) || (schema->name[0] == '\0')) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, NULL,
                            "a schema without a name for its codec");
    }
    if ((schema->bytes == NULL) || (schema->n == 0u) || (schema->message == NULL)) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, schema->name,
                            "schema '%s': without its bytes or the name of its message",
                            schema->name);
    }
    if ((schema->unknown != CF_SCHEMA_UNKNOWN_REFUSE) &&
        (schema->unknown != CF_SCHEMA_UNKNOWN_SKIP)) {
        return cf_error_set(
            err, CF_E_DEFINITION, NULL, schema->name,
            "schema '%s': `unknown` is neither CF_SCHEMA_UNKNOWN_REFUSE "
            "nor CF_SCHEMA_UNKNOWN_SKIP",
            schema->name);
    }
    reader = sc_reader(schema, err);
    if (reader == NULL) {
        return CF_FALSE;
    }
    out->size       = (out_size < sizeof *out) ? out_size : sizeof *out;
    out->name       = schema->name;
    out->extensions = schema->extensions;
    out->caps = CF_CODEC_READ | CF_CODEC_TYPED | CF_CODEC_ARRAYS | CF_CODEC_BINARY |
                CF_CODEC_SCHEMA | CF_CODEC_NAMED_ONLY;
    out->decode_self = reader;
    out->data        = schema;
    return CF_TRUE;
}
