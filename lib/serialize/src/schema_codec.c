/*
 * schema_codec.c - a codec made of a schema the program holds, for the formats whose
 * bytes do not say what they are (D-148, D-262). C89.
 */

#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "binscan_internal.h"
#include "capnp_internal.h"
#include "flatbuffers_internal.h"
#include "protobuf_internal.h"
#include "schema_internal.h"
#include "thrift_internal.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#if CFI_WITH_SCHEMA
/* ------------------------------------------------------------------ *
 * What the readers of the kinds share
 * ------------------------------------------------------------------ */

cf_bool cfi_schema_bad(const cf_codec_schema* schema, const unsigned char* p,
                       int reason, const char* what, cf_error* err) {
    const size_t at = (size_t)(p - (const unsigned char*)schema->bytes);

    (void)cf_error_set(err, CF_E_DEFINITION, NULL, schema->name,
                       "schema '%s', byte %zu: %s", schema->name, at, what);
    cf_error_place_at(err, reason, 0, 0, at);
    return CF_FALSE;
}

cf_bool cfi_schema_extends(const cf_codec_schema* schema) {
    return ((schema->size >= (offsetof(cf_codec_schema, extend) + sizeof(size_t))) &&
            (schema->extend == CF_SCHEMA_EXTEND_READ))
               ? CF_TRUE
               : CF_FALSE;
}

cf_u32 cfi_schema_hash(cf_u32 h, const char* p, size_t n) {
    cf_u32 x = h;
    size_t i;

    for (i = 0u; i < n; ++i) {
        x = (cf_u32)(((cf_u64)(x ^ (cf_u32)(unsigned char)p[i]) * 16777619u) &
                     (cf_u64)0xFFFFFFFFu);
    }
    return x;
}

void* cfi_schema_room(cfi_bin* s, void* old, unsigned n, unsigned* cap, size_t each) {
    unsigned more;
    void*    p;

    if (n < *cap) {
        return old;
    }
    if (n > ((unsigned)(UINT_MAX) / 4u)) {
        (void)cfi_bin_fail(s, 0u, CF_REASON_BUDGET,
                           "a message of more fields than can be counted");
        return NULL;
    }
    more = (n == 0u) ? 16u : (n * 2u);
    p    = NULL;
    if ((size_t)more <= (((size_t)-1) / each)) {
        p = cfi_bin_work(s, (size_t)more * each);
    }
    if (p == NULL) {
        (void)cf_error_set(s->err, CF_E_SOURCE, NULL, s->name,
                           "%s, byte 0: a %s message needs work storage of its sink, "
                           "which lends none",
                           s->name, s->format);
        cf_error_place_at(s->err, CF_REASON_STORAGE, 0, 0, 0u);
        return NULL;
    }
    if (n != 0u) {
        (void)memcpy(p, old, (size_t)n * each);
    }
    *cap = more;
    return p;
}

void* cfi_schema_again(cfi_bin* s, unsigned n, size_t each) {
    unsigned cap = 0u;

    return cfi_schema_room(s, NULL, 0u, &cap, (size_t)((n / 16u) + 1u) * each);
}

const cfi_schema_order* cfi_schema_merge(cfi_schema_order* of, unsigned n) {
    cfi_schema_order* from = of;
    cfi_schema_order* to   = &of[n];
    unsigned          run  = 1u;

    while (run < n) {
        cfi_schema_order* const was = from;
        unsigned                i   = 0u;

        while (i < n) {
            const unsigned mid = ((n - i) > run) ? (i + run) : n;
            const unsigned end = ((n - mid) > run) ? (mid + run) : n;
            unsigned       a   = i;
            unsigned       b   = mid;

            while (i < end) {
                if ((b == end) || ((a < mid) && (from[a].number <= from[b].number))) {
                    to[i] = from[a];
                    ++a;
                } else {
                    to[i] = from[b];
                    ++b;
                }
                ++i;
            }
        }
        from = to;
        to   = was;
        run  = ((n - run) > run) ? (run * 2u) : n;
    }
    return from;
}
#endif /* CFI_WITH_SCHEMA */

/* ------------------------------------------------------------------ *
 * The codec
 * ------------------------------------------------------------------ */

typedef cf_bool (*sc_decode)(const cf_codec* self, const cf_blob* in,
                             const cf_doc_sink* out, cf_error* err);

/* The reader of the schema's kind, its schema checked; NULL with `err` set. */
static sc_decode sc_reader(const cf_codec_schema* s, cf_error* err) {
    sc_decode   reader = NULL;
    const char* option = NULL; /* that this build is without */

    switch (s->kind) {
    case CF_SCHEMA_PROTOBUF:
#if CF_WITH_PROTOBUF
        if (cfi_protobuf_check(s, err) != CF_FALSE) {
            reader = cfi_protobuf_decode;
        }
#else
        option = "CF_WITH_PROTOBUF";
#endif
        break;
    case CF_SCHEMA_THRIFT_BINARY:
    case CF_SCHEMA_THRIFT_COMPACT:
#if CF_WITH_THRIFT
        if (cfi_thrift_check(s, err) != CF_FALSE) {
            reader = cfi_thrift_decode;
        }
#else
        option = "CF_WITH_THRIFT";
#endif
        break;
    case CF_SCHEMA_FLATBUFFERS:
#if CF_WITH_FLATBUFFERS
        if (cfi_flatbuffers_check(s, err) != CF_FALSE) {
            reader = cfi_flatbuffers_decode;
        }
#else
        option = "CF_WITH_FLATBUFFERS";
#endif
        break;
    case CF_SCHEMA_CAPNP:
    case CF_SCHEMA_CAPNP_PACKED:
#if CF_WITH_CAPNP
        if (cfi_capnp_check(s, err) != CF_FALSE) {
            reader = cfi_capnp_decode;
        }
#else
        option = "CF_WITH_CAPNP";
#endif
        break;
    default:
        (void)cf_error_set(err, CF_E_DEFINITION, NULL, s->name,
                           "schema '%s': no kind of schema is numbered %d", s->name,
                           s->kind);
        break;
    }
    if (option != NULL) {
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, s->name,
                           "schema '%s': this build was compiled without %s", s->name,
                           option);
    }
    return reader;
}

/* Whether `extend`, where the structure has it, is one of its two values, and is asked
   of a format that has extensions. */
static cf_bool sc_extend(const cf_codec_schema* s, cf_error* err) {
    if ((s->size < (offsetof(cf_codec_schema, extend) + sizeof(size_t))) ||
        (s->extend == CF_SCHEMA_EXTEND_REFUSE)) {
        return CF_TRUE;
    }
    if (s->extend != CF_SCHEMA_EXTEND_READ) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, s->name,
                            "schema '%s': `extend` is neither CF_SCHEMA_EXTEND_REFUSE "
                            "nor CF_SCHEMA_EXTEND_READ",
                            s->name);
    }
    if (s->kind != CF_SCHEMA_PROTOBUF) {
        return cf_error_set(err, CF_E_DEFINITION, NULL, s->name,
                            "schema '%s': only Protocol Buffers has extensions",
                            s->name);
    }
    return CF_TRUE;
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
    if (!sc_extend(schema, err)) {
        return CF_FALSE;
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
#if CF_WITH_PROTOBUF && CF_WITH_EMIT && CF_WITH_DOM
    if ((schema->kind == CF_SCHEMA_PROTOBUF) && (out_size >= sizeof *out)) {
        out->caps |= CF_CODEC_WRITE;
        out->encode_tree = cfi_protobuf_encode;
    }
#endif
#if CF_WITH_THRIFT && CF_WITH_EMIT && CF_WITH_DOM
    if (((schema->kind == CF_SCHEMA_THRIFT_BINARY) ||
         (schema->kind == CF_SCHEMA_THRIFT_COMPACT)) &&
        (out_size >= sizeof *out)) {
        out->caps |= CF_CODEC_WRITE;
        out->encode_tree = cfi_thrift_encode;
    }
#endif
#if CF_WITH_FLATBUFFERS && CF_WITH_EMIT && CF_WITH_DOM
    if ((schema->kind == CF_SCHEMA_FLATBUFFERS) && (out_size >= sizeof *out)) {
        out->caps |= CF_CODEC_WRITE;
        out->encode_tree = cfi_flatbuffers_encode;
    }
#endif
#if CF_WITH_CAPNP && CF_WITH_EMIT && CF_WITH_DOM
    if (((schema->kind == CF_SCHEMA_CAPNP) ||
         (schema->kind == CF_SCHEMA_CAPNP_PACKED)) &&
        (out_size >= sizeof *out)) {
        out->caps |= CF_CODEC_WRITE;
        out->encode_tree = cfi_capnp_encode;
    }
#endif
    return CF_TRUE;
}
