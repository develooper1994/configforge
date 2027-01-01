/*
 * codecs_internal.h - the built-in codecs, declared once: each reader defines its own
 * and codec.c lists them.
 */
#ifndef CONFIGFORGE_CODECS_INTERNAL_H
#define CONFIGFORGE_CODECS_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

#if CF_WITH_INI
extern const cf_codec cf_codec_ini;
#endif
#if CF_WITH_JSON
extern const cf_codec cf_codec_json;
extern const cf_codec cf_codec_json5;
#endif
#if CF_WITH_JSONL
extern const cf_codec cf_codec_jsonl;
#endif
#if CF_WITH_TOML
extern const cf_codec cf_codec_toml;
#endif
#if CF_WITH_YAML
extern const cf_codec cf_codec_yaml;
#endif
#if CF_WITH_XML
extern const cf_codec cf_codec_xml;
#endif
#if CF_WITH_PROPERTIES
extern const cf_codec cf_codec_properties;
#endif
#if CF_WITH_CSV
extern const cf_codec cf_codec_csv;
extern const cf_codec cf_codec_tsv;
#endif
#if CF_WITH_CBOR
extern const cf_codec cf_codec_cbor;
#endif
#if CF_WITH_MSGPACK
extern const cf_codec cf_codec_msgpack;
#endif
#if CF_WITH_BSON
extern const cf_codec cf_codec_bson;
#endif
#if CF_WITH_UBJSON
extern const cf_codec cf_codec_ubjson;
#endif
#if CF_WITH_SMILE
extern const cf_codec cf_codec_smile;
#endif
#if CF_WITH_ION
extern const cf_codec cf_codec_ion;
#endif
#if CF_WITH_BENCODE
extern const cf_codec cf_codec_bencode;
#endif
#if CF_WITH_AVRO
extern const cf_codec cf_codec_avro;
#if CF_WITH_EMIT && CF_WITH_DOM
struct cf_dom;
/* Its encode_tree, in avro_emit.c (W-8). */
CF_NODISCARD cf_bool cfi_avro_encode(const cf_codec* self, const struct cf_dom* tree,
                                     size_t max_depth, cf_sink* out, cf_error* err);
#endif
#endif
#if CF_WITH_HCL
extern const cf_codec cf_codec_hcl;
#endif
#if CF_WITH_HOCON
extern const cf_codec cf_codec_hocon;
#endif
#if CF_WITH_HTML
extern const cf_codec cf_codec_html;
#endif
#if CF_WITH_KDL
extern const cf_codec cf_codec_kdl;
#endif
#if CF_WITH_PLIST
extern const cf_codec cf_codec_plist;
extern const cf_codec cf_codec_bplist;
#endif

/* A sink in front of another that lets `most` levels through, the document the first
   (D-330): for a reader's events and for a writer's. */
typedef struct cfi_depth_guard {
    cf_doc_sink        sink; /* what gives the events sees this */
    const cf_doc_sink* to;
    size_t             most;
    size_t             depth;
    cf_bool            over;
} cfi_depth_guard;

/* The sink to give events to: `out` itself when `most` is 0, or `g`
   in front of it. */
const cf_doc_sink* cfi_depth_guard_sink(cfi_depth_guard* g, const cf_doc_sink* out,
                                        size_t most);
/* `ok` as it came through `g`. The other side says only that an event was refused;
   where it was for its depth, `err` says so, at the place it has already. */
cf_bool cfi_depth_guard_said(const cfi_depth_guard* g, cf_bool ok, const char* name,
                             cf_error* err);

#endif
