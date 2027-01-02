/*
 * version.c - the version and the feature list. C89.
 */

#include "configforge/cf_platform.h"
#include "configforge/cf_version.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"

#include <string.h>

const char* cf_version(void) {
    return CF_VERSION_STRING;
}

int cf_version_number(void) {
    return (CF_VERSION_NUMBER);
}

/* The CMake build writes cf_build_id.h on every build
   (scripts/generate/buildid.cmake) and says so with CF_HAVE_BUILD_ID_H; any
   other build either defines CF_BUILD_ID itself or has none. */
#if defined(CF_HAVE_BUILD_ID_H) && !defined(CF_BUILD_ID)
#include "cf_build_id.h"
#endif
#ifndef CF_BUILD_ID
#define CF_BUILD_ID ""
#endif

const char* cf_build_id(void) {
    return CF_BUILD_ID;
}

const char* cf_build_profile(void) {
    return CF_BUILD_PROFILE;
}

/* Built from the same options the rest of the library compiles under,
   so the list cannot describe a build that was not made. */
static const char* const cf_features[] = {"lists",
#if CF_WITH_INI
                                          "ini",
#endif
#if CF_WITH_JSON
                                          "json",
                                          "json5",
#endif
#if CF_WITH_TOML
                                          "toml",
#endif
#if CF_WITH_PROPERTIES
                                          "properties",
#endif
#if CF_WITH_CSV
                                          "csv",
                                          "tsv",
#endif
#if CF_WITH_JSONL
                                          "jsonl",
#endif
#if CF_WITH_CBOR
                                          "cbor",
#endif
#if CF_WITH_MSGPACK
                                          "msgpack",
#endif
#if CF_WITH_BSON
                                          "bson",
#endif
#if CF_WITH_UBJSON
                                          "ubjson",
#endif
#if CF_WITH_SMILE
                                          "smile",
#endif
#if CF_WITH_ION
                                          "ion",
#endif
#if CF_WITH_BENCODE
                                          "bencode",
#endif
#if CF_WITH_AVRO
                                          "avro",
#endif
#if CF_WITH_PROTOBUF
                                          "protobuf",
#endif
#if CF_WITH_THRIFT
                                          "thrift",
#endif
#if CF_WITH_FLATBUFFERS
                                          "flatbuffers",
#endif
#if CF_WITH_CAPNP
                                          "capnp",
#endif
#if CF_WITH_HCL
                                          "hcl",
#endif
#if CF_WITH_HOCON
                                          "hocon",
#endif
#if CF_WITH_KDL
                                          "kdl",
#endif
#if CF_WITH_PLIST
                                          "plist",
#endif
#if CF_WITH_TLV
                                          "tlv",
#endif
#if CF_WITH_COMPOSE
                                          "compose",
#endif
#if CF_WITH_COMPRESS
                                          "compress",
#endif
#if CF_WITH_ZLIB
                                          "zlib",
#endif
#if CF_WITH_INFLATE
                                          "inflate",
#endif
#if CF_WITH_ZSTD
                                          "zstd",
#endif
#if CF_WITH_LZMA
                                          "lzma",
#endif
#if CF_WITH_LZ4
                                          "lz4",
#endif
#if CF_WITH_PATTERN
                                          "pattern",
#endif
#if CF_WITH_XML
                                          "xml",
#endif
#if CF_WITH_HTML
                                          "html",
#endif
#if CF_WITH_YAML
                                          "yaml",
#endif
#if CF_WITH_SQLITE
                                          "sqlite",
#endif
#if CF_WITH_REAL
                                          "real",
#endif
#ifdef CF_SINGLE_THREADED
                                          "single-threaded",
#endif
#ifdef CF_FORCE_PORTABLE
                                          "portable",
#endif
#if CF_WITH_ENV
                                          "env",
#endif
#if CF_WITH_CLI
                                          "cli",
#endif
#if CF_WITH_SECRETS
                                          "secrets",
#endif
#if CF_WITH_REGISTRY
                                          "registry",
#endif
#if CF_WITH_SEARCH
                                          "search",
#endif
#if CF_WITH_DIR
                                          "dir",
#endif
#if CF_WITH_DOTENV
                                          "dotenv",
#endif
#if CF_WITH_PREFERENCES
                                          "preferences",
#endif
#if CF_WITH_EMIT
                                          "emit",
#endif
#if CF_WITH_DOM
                                          "dom",
#endif
#if CF_WITH_WRITEBACK
                                          "writeback",
#endif
#if CF_WITH_DOCEDIT
                                          "docedit",
#endif
#if CF_WITH_SCHEMA
                                          "schema",
#endif
#if CF_WITH_INCLUDE
                                          "include",
#endif
#if CF_WITH_LIVE
                                          "live",
#endif
#if CF_WITH_MEMBERS
                                          "members",
#endif
#if CF_WITH_STREAM
                                          "stream",
#endif
#if CF_WITH_IMAGE
                                          "image",
#endif
#if CF_WITH_INSITU
                                          "insitu",
#endif
#if CF_WITH_LAZY
                                          "lazy",
#endif
#if CF_WITH_IMAGE_SHARE
                                          "image-share",
#endif
#if CF_WITH_REPORT
                                          "report",
#endif
                                          NULL};

static size_t compiled_count(void) {
    size_t n = 0;
    while (cf_features[n] != NULL) {
        ++n;
    }
    return n;
}

/* "watch" is the one feature a build option cannot state, because
   whether there is a handle to wait on is the platform's answer: inotify,
   kqueue and Windows have one, a target with no operating system has
   none. It used to be a CF_WITH_WATCH option that switched nothing, off
   by default, so every report said "no watch" from a build that had it.
   The list reports what is true instead. */
size_t cf_feature_count(void) {
    return compiled_count() + (cf_platform_has_wake() ? 1u : 0u);
}

const char* cf_feature_at(size_t i) {
    size_t n = compiled_count();
    if (i < n) {
        return cf_features[i];
    }
    return ((i == n) && cf_platform_has_wake()) ? "watch" : NULL;
}

size_t cf_build_limit(const char* name) {
    static const struct {
        const char* name;
        size_t      value;
    } limits[] = {{"key", CF_KEY_MAX},
                  {"source", CF_SOURCE_MAX},
                  {"message", CF_MESSAGE_MAX},
                  {"path", CF_PATH_MAX},
                  {"depth", CF_MAX_DEPTH}};
    size_t i;

    for (i = 0; (name != NULL) && (i < (sizeof limits / sizeof limits[0])); ++i) {
        if (strcmp(limits[i].name, name) == 0) {
            return limits[i].value;
        }
    }
    return 0;
}

cf_bool cf_has_feature(const char* name) {
    size_t i;

    if (name == NULL) {
        return CF_FALSE;
    }
    for (i = 0; i < cf_feature_count(); ++i) {
        const char* f = cf_feature_at(i);
        if ((f != NULL) && (strcmp(f, name) == 0)) {
            return CF_TRUE;
        }
    }
    return CF_FALSE;
}
