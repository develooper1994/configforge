/*
 * cf_build_options.h - which features this build has.
 *
 * Two versions of this file exist and the difference is the point.
 *
 * This one, in the source tree, holds *defaults* behind #ifndef guards.
 * It is what someone compiling the sources themselves gets, and what
 * the amalgamation carries, so a consumer can set any of these on the
 * command line.
 *
 * The other is generated at configure time, holds the values this
 * particular build actually used, defines them unconditionally, and is
 * the one that gets installed. For a library that is already compiled,
 * a consumer overriding one of these is not a choice - it is the bug.
 * The public headers change shape with them: CF_WITH_REAL decides
 * whether cf_value's union has a double in it, so a consumer who
 * disagrees with the library about it has a different sizeof and a
 * quiet kind of corruption.
 *
 * That hazard was real. The defaults used to live in cf_port.h, a
 * consumer compiling with a plain -I saw CF_WITH_REAL as 1 against a
 * library built with 0, and the link error that revealed it was the
 * lucky outcome.
 */

#ifndef CONFIGFORGE_CF_BUILD_OPTIONS_H
#define CONFIGFORGE_CF_BUILD_OPTIONS_H

#ifndef CF_WITH_REAL
#define CF_WITH_REAL 1
#endif
/* A static library unless the build says otherwise; see CF_API. */
#ifndef CF_SHARED
#define CF_SHARED 0
#endif
#ifndef CF_WITH_INI
#define CF_WITH_INI 1
#endif
#ifndef CF_WITH_JSON
#define CF_WITH_JSON 1
#endif
#ifndef CF_WITH_JSONL
#define CF_WITH_JSONL CF_WITH_JSON
#endif
#if CF_WITH_JSONL && !CF_WITH_JSON
#error "CF_WITH_JSONL needs CF_WITH_JSON"
#endif
#ifndef CF_WITH_TOML
#define CF_WITH_TOML 1
#endif
#ifndef CF_WITH_PROPERTIES
#define CF_WITH_PROPERTIES 1
#endif
#ifndef CF_WITH_CSV
#define CF_WITH_CSV 1
#endif
#ifndef CF_WITH_CBOR
#define CF_WITH_CBOR 1
#endif
#ifndef CF_WITH_MSGPACK
#define CF_WITH_MSGPACK 1
#endif
#ifndef CF_WITH_BSON
#define CF_WITH_BSON 1
#endif
#ifndef CF_WITH_UBJSON
#define CF_WITH_UBJSON 1
#endif
#ifndef CF_WITH_SMILE
#define CF_WITH_SMILE 1
#endif
#ifndef CF_WITH_ION
#define CF_WITH_ION 1
#endif
#ifndef CF_WITH_BENCODE
#define CF_WITH_BENCODE 1
#endif
#ifndef CF_WITH_AVRO
#define CF_WITH_AVRO CF_WITH_JSON
#endif
#ifndef CF_WITH_PROTOBUF
#define CF_WITH_PROTOBUF 1
#endif
#ifndef CF_WITH_THRIFT
#define CF_WITH_THRIFT CF_WITH_JSON
#endif
#ifndef CF_WITH_FLATBUFFERS
#define CF_WITH_FLATBUFFERS 1
#endif
#ifndef CF_WITH_CAPNP
#define CF_WITH_CAPNP 1
#endif
#if CF_WITH_THRIFT && !CF_WITH_JSON
#error "CF_WITH_THRIFT needs CF_WITH_JSON"
#endif
#if CF_WITH_AVRO && !CF_WITH_JSON
#error "CF_WITH_AVRO needs CF_WITH_JSON"
#endif
#ifndef CF_WITH_HCL
#define CF_WITH_HCL 1
#endif
#ifndef CF_WITH_HOCON
#define CF_WITH_HOCON 1
#endif
#ifndef CF_WITH_KDL
#define CF_WITH_KDL 1
#endif
#ifndef CF_WITH_PLIST
#define CF_WITH_PLIST 1
#endif
#ifndef CF_WITH_TLV
#define CF_WITH_TLV 1
#endif
#ifndef CF_WITH_COMPOSE
#define CF_WITH_COMPOSE 1
#endif
#ifndef CF_WITH_COMPRESS
#define CF_WITH_COMPRESS 0
#endif
#ifndef CF_WITH_ZLIB
#define CF_WITH_ZLIB 0
#endif
#ifndef CF_WITH_INFLATE
#define CF_WITH_INFLATE 0
#endif
#ifndef CF_WITH_ZSTD
#define CF_WITH_ZSTD 0
#endif
#ifndef CF_WITH_LZMA
#define CF_WITH_LZMA 0
#endif
#ifndef CF_WITH_LZ4
#define CF_WITH_LZ4 0
#endif
#ifndef CF_WITH_PATTERN
#define CF_WITH_PATTERN 0
#endif
#ifndef CF_WITH_XML
#define CF_WITH_XML 1
#endif
#ifndef CF_WITH_HTML
#define CF_WITH_HTML CF_WITH_JSON
#endif
#if CF_WITH_HTML && !CF_WITH_JSON
#error "CF_WITH_HTML needs CF_WITH_JSON"
#endif
/* On by default: read by the built-in parser, which needs nothing
   (D-69); libfyaml or libyaml only when the build asks for one. */
#ifndef CF_WITH_YAML
#define CF_WITH_YAML 1
#endif
#ifndef CF_WITH_SQLITE
#define CF_WITH_SQLITE 0
#endif
/* Parts of the library a program can do without. Off, each keeps its
   functions - a program still links - and each says which option it
   needs instead of doing nothing quietly. */
#ifndef CF_WITH_ENV
#define CF_WITH_ENV 1
#endif
#ifndef CF_WITH_CLI
#define CF_WITH_CLI 1
#endif
#ifndef CF_WITH_SECRETS
#define CF_WITH_SECRETS 1
#endif
#ifndef CF_WITH_REGISTRY
#define CF_WITH_REGISTRY 1
#endif
#ifndef CF_WITH_SEARCH
#define CF_WITH_SEARCH 1
#endif
#ifndef CF_WITH_DIR
#define CF_WITH_DIR 1
#endif
#ifndef CF_WITH_DOTENV
#define CF_WITH_DOTENV 1
#endif
#ifndef CF_WITH_PREFERENCES
#define CF_WITH_PREFERENCES 0
#endif
#ifndef CF_WITH_EMIT
#define CF_WITH_EMIT 1
#endif
#ifndef CF_WITH_DOCEDIT
#define CF_WITH_DOCEDIT 1
#endif
#ifndef CF_WITH_DOM
#define CF_WITH_DOM 1
#endif
#ifndef CF_WITH_WRITEBACK
#define CF_WITH_WRITEBACK CF_WITH_EMIT
#endif
#ifndef CF_WITH_DOCEDIT
#define CF_WITH_DOCEDIT (CF_WITH_EMIT && CF_WITH_DOM)
#endif
#if CF_WITH_DOCEDIT && !(CF_WITH_EMIT && CF_WITH_DOM)
#error "CF_WITH_DOCEDIT needs CF_WITH_EMIT and CF_WITH_DOM"
#endif
#ifndef CF_WITH_SCHEMA
#define CF_WITH_SCHEMA CF_WITH_JSON
#endif
#if CF_WITH_SCHEMA && !CF_WITH_JSON
#error "CF_WITH_SCHEMA needs CF_WITH_JSON"
#endif
#ifndef CF_WITH_INCLUDE
#define CF_WITH_INCLUDE 1
#endif
#ifndef CF_WITH_LIVE
#define CF_WITH_LIVE 1
#endif
#ifndef CF_WITH_MEMBERS
#define CF_WITH_MEMBERS 1
#endif
#ifndef CF_WITH_STREAM
#define CF_WITH_STREAM 1
#endif
#ifndef CF_WITH_IMAGE
#define CF_WITH_IMAGE 1
#endif
#ifndef CF_WITH_INSITU
#define CF_WITH_INSITU 1
#endif
#ifndef CF_WITH_LAZY
#define CF_WITH_LAZY 1
#endif
/* Off by default: the platform code that shares an image with a child
   process (D-195) is for a program that asks for it. */
#ifndef CF_WITH_IMAGE_SHARE
#define CF_WITH_IMAGE_SHARE 0
#endif
#ifndef CF_WITH_REPORT
#define CF_WITH_REPORT 1
#endif

/* ------------------------------------------------------------------ *
 * Limits. Each one is a fixed buffer somewhere, so each one is stack:
 * a larger limit is a larger frame in every function that holds one,
 * and a smaller one is a smaller frame and a shorter key. The trade is
 * the builder's to make (D-37); the build measures what it cost and
 * says so, against CF_STACK_BUDGET.
 *
 *   CF_KEY_MAX      longest key, terminator included. Held by every
 *                   error, by the flattener, and by the decoders that
 *                   name the path they are in.
 *   CF_MESSAGE_MAX  longest error message. Every cf_error holds one,
 *                   and a builder call keeps a cf_error on its frame.
 *   CF_PATH_MAX     longest file path. The directory source and the
 *                   platform layer hold two or three at once.
 *   CF_MAX_DEPTH    deepest nesting a document may have, the document
 *                   itself counting as the first level: the default of
 *                   32 allows tables and arrays 31 levels inside it.
 *                   Every reader and writer takes that much and no more,
 *                   and each keeps a small frame per level.
 *   CF_STREAM_WINDOW bytes a streaming reader looks back and ahead over
 *                   a cf_feed (D-173); a value or a look-back longer is
 *                   refused. The buffer is the reader's to supply.
 * ------------------------------------------------------------------ */

#ifndef CF_KEY_MAX
#define CF_KEY_MAX 256
#endif
#ifndef CF_MESSAGE_MAX
#define CF_MESSAGE_MAX 256
#endif
#ifndef CF_PATH_MAX
#define CF_PATH_MAX 512
#endif
#ifndef CF_MAX_DEPTH
#define CF_MAX_DEPTH 32
#endif
#ifndef CF_STREAM_WINDOW
#define CF_STREAM_WINDOW 4096
#endif
#ifndef CF_FIXED_LIMITS
#define CF_FIXED_LIMITS 0
#endif
#ifndef CF_BUILD_PROFILE
#define CF_BUILD_PROFILE "unspecified"
#endif

#endif /* CONFIGFORGE_CF_BUILD_OPTIONS_H */
