/*
 * codecs_internal.h - the built-in codecs, declared once: each reader defines its own
 * and codec.c lists them.
 */
#ifndef CONFIGFORGE_CODECS_INTERNAL_H
#define CONFIGFORGE_CODECS_INTERNAL_H

#include "configforge/cf_build_options.h"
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

#endif
