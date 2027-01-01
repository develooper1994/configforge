/*
 * test_features.c - every part of the library that can be compiled out,
 * in both directions.
 *
 * Built with a feature, the feature works. Built without it, every
 * function is still there - a program links either way - and using one
 * fails at construction with the option it needs in the message, never
 * by doing nothing: a drop-in directory that a build cannot read must
 * not look like an empty one. And cf_has_feature agrees with the build,
 * because a provenance report records that list and Doctor reads it.
 *
 * The same file is the test for both, so the default preset proves the
 * features and the minimal preset, which turns them all off, proves the
 * refusals.
 */

#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

/* A configuration to write out, from memory: no feature needed. */
static cf_config* small(cf_error* err) {
    static const cf_pair pairs[] = {{"server.port", "9443"},
                                    {"server.host", "example"}};
    cf_builder*          b       = cf_build(NULL);

    cf_builder_memory(b, "memory", CF_RANK_USER_FILE, pairs, 2);
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_text(b, "server.host", "0.0.0.0", 0);
    return cf_builder_create(b, err);
}

/* Whether a builder with one source in it builds, and if not, why. */
static cf_config* built(cf_builder* b, cf_error* err) {
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    return cf_builder_create(b, err);
}

static void test_listed(void) {
    check(cf_has_feature("lists"), "list contracts are available in every profile");
    check(cf_has_feature("cbor") == (CF_WITH_CBOR ? CF_TRUE : CF_FALSE),
          "cbor as built");
    check(cf_has_feature("msgpack") == (CF_WITH_MSGPACK ? CF_TRUE : CF_FALSE),
          "msgpack as built");
    check(cf_has_feature("bson") == (CF_WITH_BSON ? CF_TRUE : CF_FALSE),
          "bson as built");
    check(cf_has_feature("ubjson") == (CF_WITH_UBJSON ? CF_TRUE : CF_FALSE),
          "ubjson as built");
    check(cf_has_feature("smile") == (CF_WITH_SMILE ? CF_TRUE : CF_FALSE),
          "smile as built");
    check(cf_has_feature("ion") == (CF_WITH_ION ? CF_TRUE : CF_FALSE), "ion as built");
    check(cf_has_feature("bencode") == (CF_WITH_BENCODE ? CF_TRUE : CF_FALSE),
          "bencode as built");
    check(cf_has_feature("avro") == (CF_WITH_AVRO ? CF_TRUE : CF_FALSE),
          "avro as built");
    check(cf_has_feature("hcl") == (CF_WITH_HCL ? CF_TRUE : CF_FALSE), "hcl as built");
    check(cf_has_feature("hocon") == (CF_WITH_HOCON ? CF_TRUE : CF_FALSE),
          "hocon as built");
    check(cf_has_feature("kdl") == (CF_WITH_KDL ? CF_TRUE : CF_FALSE), "kdl as built");
    check(cf_has_feature("plist") == (CF_WITH_PLIST ? CF_TRUE : CF_FALSE),
          "plist as built");
    check(cf_has_feature("protobuf") == (CF_WITH_PROTOBUF ? CF_TRUE : CF_FALSE),
          "protobuf as built");
    check(cf_has_feature("thrift") == (CF_WITH_THRIFT ? CF_TRUE : CF_FALSE),
          "thrift as built");
    check(cf_has_feature("flatbuffers") == (CF_WITH_FLATBUFFERS ? CF_TRUE : CF_FALSE),
          "flatbuffers as built");
    check(cf_has_feature("capnp") == (CF_WITH_CAPNP ? CF_TRUE : CF_FALSE),
          "capnp as built");
    check(cf_has_feature("tlv") == (CF_WITH_TLV ? CF_TRUE : CF_FALSE), "tlv as built");
    check(cf_has_feature("compose") == (CF_WITH_COMPOSE ? CF_TRUE : CF_FALSE),
          "compose as built");
    check(cf_has_feature("compress") == (CF_WITH_COMPRESS ? CF_TRUE : CF_FALSE),
          "compress as built");
    check(cf_has_feature("zlib") == (CF_WITH_ZLIB ? CF_TRUE : CF_FALSE),
          "gzip through zlib as built");
    check(cf_has_feature("inflate") == (CF_WITH_INFLATE ? CF_TRUE : CF_FALSE),
          "the built-in inflate as built");
    check(cf_has_feature("zstd") == (CF_WITH_ZSTD ? CF_TRUE : CF_FALSE),
          "zstd through libzstd as built");
    check(cf_has_feature("lzma") == (CF_WITH_LZMA ? CF_TRUE : CF_FALSE),
          "xz through liblzma as built");
    check(cf_has_feature("lz4") == (CF_WITH_LZ4 ? CF_TRUE : CF_FALSE),
          "lz4 through liblz4 as built");
    check(cf_has_feature("pattern") == (CF_WITH_PATTERN ? CF_TRUE : CF_FALSE),
          "the schema's pattern as built");
    check(cf_has_feature("properties") == (CF_WITH_PROPERTIES ? CF_TRUE : CF_FALSE),
          "the .properties reader, as the build says");
    check(cf_has_feature("json5") == (CF_WITH_JSON ? CF_TRUE : CF_FALSE),
          "JSON5 and JSONC, with JSON");
    check(cf_has_feature("xml") == (CF_WITH_XML ? CF_TRUE : CF_FALSE),
          "XML, which once said yes with nothing behind it");
    check(cf_has_feature("sqlite") == (CF_WITH_SQLITE ? CF_TRUE : CF_FALSE),
          "the store");
    check(cf_has_feature("env") == (CF_WITH_ENV ? CF_TRUE : CF_FALSE),
          "the environment agrees with its macro");
    check(cf_has_feature("cli") == (CF_WITH_CLI ? CF_TRUE : CF_FALSE),
          "the command line, as the build says");
    check(cf_has_feature("secrets") == (CF_WITH_SECRETS ? CF_TRUE : CF_FALSE),
          "the secrets source, as the build says");
    check(cf_has_feature("registry") == (CF_WITH_REGISTRY ? CF_TRUE : CF_FALSE),
          "the Registry source, as the build says");
    check(cf_has_feature("search") == (CF_WITH_SEARCH ? CF_TRUE : CF_FALSE),
          "the search for a program's files, as the build says");
    check(cf_has_feature("dir") == (CF_WITH_DIR ? CF_TRUE : CF_FALSE),
          "the feature list says whether there is a directory source");
    check(cf_has_feature("dotenv") == (CF_WITH_DOTENV ? CF_TRUE : CF_FALSE),
          "a .env source");
    check(cf_has_feature("preferences") == (CF_WITH_PREFERENCES ? CF_TRUE : CF_FALSE),
          "macOS's user defaults");
    check(cf_has_feature("emit") == (CF_WITH_EMIT ? CF_TRUE : CF_FALSE), "an emitter");
    check(cf_has_feature("dom") == (CF_WITH_DOM ? CF_TRUE : CF_FALSE),
          "a document tree");
    check(cf_has_feature("docedit") == (CF_WITH_DOCEDIT ? CF_TRUE : CF_FALSE),
          "a document's edit");
    check(cf_has_feature("schema") == (CF_WITH_SCHEMA ? CF_TRUE : CF_FALSE),
          "a schema as the contract");
    check(cf_has_feature("include") == (CF_WITH_INCLUDE ? CF_TRUE : CF_FALSE),
          "documents that include others");
    check(cf_has_feature("live") == (CF_WITH_LIVE ? CF_TRUE : CF_FALSE), "reloading");
    check(cf_has_feature("members") == (CF_WITH_MEMBERS ? CF_TRUE : CF_FALSE),
          "a contract for a list's tables");
    check(cf_has_feature("stream") == (CF_WITH_STREAM ? CF_TRUE : CF_FALSE),
          "documents read a window at a time");
    check(cf_has_feature("image") == (CF_WITH_IMAGE ? CF_TRUE : CF_FALSE), "an image");
    check(cf_has_feature("insitu") == (CF_WITH_INSITU ? CF_TRUE : CF_FALSE),
          "in-situ reading");
    check(cf_has_feature("lazy") == (CF_WITH_LAZY ? CF_TRUE : CF_FALSE),
          "lazy reading");
    check(cf_has_feature("image-share") == (CF_WITH_IMAGE_SHARE ? CF_TRUE : CF_FALSE),
          "an image shared with a child");
    check(cf_has_feature("report") == (CF_WITH_REPORT ? CF_TRUE : CF_FALSE),
          "a report");
}

static void test_dir(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    /* Optional and absent: with the source, that builds; without it,
       the build still fails, because "optional" is about the directory,
       not about whether this build can read one. */
    cf_builder_dir(b, "conf.d", CF_RANK_SYS_FILE, "cf_feat_absent.d", NULL,
                   CF_FILE_OPTIONAL);
    c = built(b, &err);
#if CF_WITH_DIR
    check(c != NULL, "an optional, absent directory builds");
#else
    check(c == NULL, "a directory source refuses to build without CF_WITH_DIR");
    has(err.message, "CF_WITH_DIR", "and names the option");
#endif
    cf_config_free(c);
}

static void test_dotenv(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;

    check(spill("cf_feat.env", "MYAPP_SERVER__PORT=7000\n"), "wrote a .env file");
    cf_builder_dotenv(b, "dotenv", CF_RANK_USER_FILE, "cf_feat.env", "MYAPP_", 0);
    c = built(b, &err);
#if CF_WITH_DOTENV
    check(c != NULL && cf_get_int(c, "server.port", 0) == 7000, "a .env file is read");
#else
    check(c == NULL, "a .env source refuses to build without CF_WITH_DOTENV");
    has(err.message, "CF_WITH_DOTENV", "and names the option");
#endif
    cf_config_free(c);
    remove("cf_feat.env");
}

static void test_emit(void) {
    cf_error        err = CF_ERROR_INIT;
    cf_config*      c   = small(&err);
    static char     out[1024];
    size_t          n;
    const cf_codec* json = cf_codec_by_name("json");

    check(c != NULL, "a configuration from memory");
    if (c == NULL) {
        return;
    }
    n = cf_emit(c, "json", CF_EMIT_ALL, 0, out, sizeof out, &err);
#if CF_WITH_EMIT
    check(n > 0, "a configuration is written out");
    has(out, "9443", "with its values");
    check(json == NULL || (json->caps & CF_CODEC_WRITE) != 0, "and codecs can write");
#else
    check(n == 0 && out[0] == '\0', "nothing is written without CF_WITH_EMIT");
    has(err.message, "CF_WITH_EMIT", "and the error names the option");
    check(json == NULL || ((json->caps & CF_CODEC_WRITE) == 0 && json->encoder == NULL),
          "and the codecs read without claiming to write");
#endif
    cf_config_free(c);
}

static void test_image(void) {
    static union {
        cf_i64 align;
        char   b[4096];
    } img;
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = small(&err);
    size_t     n;
    cf_image   opened;

    check(c != NULL, "a configuration from memory");
    if (c == NULL) {
        return;
    }
    n = cf_image_write(cf_keys(c), NULL, 0, img.b, sizeof img.b);
#if CF_WITH_IMAGE
    check(n > 0 && n <= sizeof img.b, "an image is written");
    check(cf_image_open(&opened, img.b, n, &err) && cf_image_count(&opened) == 2,
          "and read back");
#else
    check(n == 0, "no image is written without CF_WITH_IMAGE");
    check(!cf_image_open(&opened, img.b, sizeof img.b, &err), "and none is opened");
    has(err.message, "CF_WITH_IMAGE", "and the error names the option");
#endif
    cf_config_free(c);
}

static void test_report(void) {
    cf_error       err = CF_ERROR_INIT;
    cf_config*     c   = small(&err);
    static char    rep[8192];
    cf_report_info info = CF_REPORT_INFO_INIT;
    size_t         n;
    cf_builder*    b;
    cf_config*     back;

    check(c != NULL, "a configuration from memory");
    if (c == NULL) {
        return;
    }
    info.mode = CF_REPORT_FULL;
    n         = cf_report(c, &info, rep, sizeof rep);
#if CF_WITH_REPORT
    check(n > 0 && n < sizeof rep && rep[0] == '{', "a report is written");
    check(spill("cf_feat_report.json", rep), "and saved");
#else
    check(n == 0, "no report is written without CF_WITH_REPORT");
    check(spill("cf_feat_report.json", "{}\n"), "a file to replay all the same");
#endif

    b = cf_build(NULL);
    cf_builder_replay(b, "replay", CF_RANK_ENV, "cf_feat_report.json", 0);
    back = built(b, &err);
#if CF_WITH_REPORT && CF_WITH_JSON
    check(back != NULL && cf_get_int(back, "server.port", 0) == 9443,
          "the report replays to the same value");
#elif !CF_WITH_REPORT
    check(back == NULL, "a replay refuses to build without CF_WITH_REPORT");
    has(err.message, "CF_WITH_REPORT", "and names the option");
#endif
    cf_config_free(back);
    cf_config_free(c);
    remove("cf_feat_report.json");
}

/* The version is what cf_version.h says, and the build id is either
   nothing or what git abbreviates a commit to, "-dirty" allowed. */
static void test_version(void) {
    const char* id = cf_build_id();
    size_t      i  = 0;

    check(strcmp(cf_version(), CF_VERSION_STRING) == 0, "the version is the header's");
    check(cf_version_number() == CF_VERSION_NUMBER, "and so is its number");
    check(id != NULL, "a build id is never NULL");
    if (id == NULL) {
        return;
    }
    while ((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'f')) {
        ++i;
    }
    check(id[0] == '\0' || (i >= 4 && (id[i] == '\0' || strcmp(id + i, "-dirty") == 0)),
          "a build id is empty or a commit hash");
    printf("  version %s, build %s\n", cf_version(),
           (id[0] != '\0') ? id : "(unknown)");
}

/* CF_OPTIONAL is the spelling; CF_FILE_OPTIONAL, from when every such
   source was a file, is the same flag - this test uses it above. */
/* The limits that size cf_error are the build's, and it says what they
   are (D-45). */
static void test_limits(void) {
    check(cf_build_limit("key") == CF_KEY_MAX, "the key limit is the build's");
    check(cf_build_limit("source") == CF_SOURCE_MAX, "the source limit is the build's");
    check(cf_build_limit("message") == CF_MESSAGE_MAX,
          "the message limit is the build's");
    check(cf_build_limit("path") == CF_PATH_MAX, "the path limit is the build's");
    check(cf_build_limit("depth") == CF_MAX_DEPTH, "the depth limit is the build's");
    check(cf_build_limit("nonsense") == 0 && cf_build_limit(NULL) == 0,
          "and a name it does not know is 0");
}

/* Both spellings are one flag: a fact of the build, so it fails the
   build, not a run - a negative array size where they differ. */
typedef char optional_spellings_agree[(CF_OPTIONAL == CF_FILE_OPTIONAL) ? 1 : -1];

static void test_optional_spellings(void) {
    check(sizeof(optional_spellings_agree) == 1, "both spellings are one flag");
}

int main(void) {
    test_version();
    test_optional_spellings();
    test_limits();
    test_listed();
    test_dir();
    test_dotenv();
    test_emit();
    test_image();
    test_report();
    return cf_test_done();
}
