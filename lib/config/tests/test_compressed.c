/*
 * test_compressed.c - a compressed file is read through the sources (Y-18,
 * D-200): found by its flag, its last extension or its first bytes, shown
 * with its method, and unpacked once. The method is a program's own, a run
 * length one, so the test asks nothing of zlib or libzstd; what a build with
 * neither, or without CF_WITH_COMPRESS, says is here too.
 */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200112L /* setenv */
#endif

#include <configforge/configforge.h>
#include <configforge/cf_image.h>
#include <configforge/cf_report.h>
#if CF_WITH_COMPRESS
#include <configforge/cf_compress.h>
#include <configforge/cf_emit.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#define remove_dir(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define make_dir(p) mkdir(p, 0755)
#define remove_dir(p) rmdir(p)
#endif

#include "cf_test.h"

#define TEXT "port = 8080\nname = \"web\"\n"

static void put(const char* path, const void* p, size_t n) {
    FILE*   f  = fopen(path, "wb");
    cf_bool ok = (cf_bool)(f != NULL && fwrite(p, 1, n, f) == n);

    if (f != NULL && fclose(f) != 0) {
        ok = CF_FALSE;
    }
    check(ok, "the file is written");
}

/* The two keys every configuration here has. */
static cf_builder* begin(void) {
    cf_builder* b = cf_build(NULL);

    cf_builder_int(b, "port", 1, 0, 65535, 0);
    cf_builder_text(b, "name", "none", 0);
    return b;
}

#if CF_WITH_COMPRESS && CF_WITH_TOML

static const unsigned char rl_magic[] = {'\1', 'R', 'L'};

/* The mark, then a byte and how often, again and again. */
static cf_bool rl_unpack(const cf_unpacker* self, const cf_unpack_options* o,
                         const unsigned char* in, size_t n, size_t limit, cf_arena* ar,
                         unsigned char** out, size_t* out_n, cf_error* err) {
    size_t         i, w = 0;
    unsigned char* p;

    (void)self;
    (void)o;
    (void)limit;
    if (n < 3 || n % 2 == 0 || memcmp(in, rl_magic, 3) != 0) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "no RL mark");
    }
    p = (unsigned char*)cf_arena_alloc(ar, n * 128u);
    if (p == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room");
    }
    for (i = 3; i + 1 < n; i += 2) {
        memset(p + w, in[i], in[i + 1]);
        w += in[i + 1];
    }
    *out   = p;
    *out_n = w;
    return CF_TRUE;
}

static const cf_unpacker rl = {sizeof(cf_unpacker),
                               "rle",
                               ".rl",
                               rl_magic,
                               sizeof rl_magic,
                               {sizeof(cf_unpack_options), 0, 0, 0, 0},
                               rl_unpack,
                               NULL,
                               NULL,
                               NULL,
                               NULL};

static size_t rl_pack(const void* in, size_t n, unsigned char* out) {
    const unsigned char* p = (const unsigned char*)in;
    size_t               i;

    memcpy(out, rl_magic, sizeof rl_magic);
    for (i = 0; i < n; ++i) {
        out[3 + 2 * i] = p[i];
        out[4 + 2 * i] = 1;
    }
    return 3 + 2 * n;
}

static void put_rl(const char* path, const char* text) {
    unsigned char packed[512];
    const size_t  n = rl_pack(text, strlen(text), packed);

    put(path, packed, n);
}

/* The configuration of one file, or NULL with `err`. */
static cf_config* one(const char* path, const char* format, unsigned flags,
                      cf_error* err) {
    cf_builder* b = begin();

    cf_builder_unpacker(b, &rl);
    cf_builder_file(b, "file", CF_RANK_USER_FILE, path, format, flags);
    return cf_builder_create(b, err);
}

static void refused(const char* path, const char* format, unsigned flags, int reason,
                    const char* says, const char* what) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c   = one(path, format, flags, &err);

    check(c == NULL && err.reason == reason, what);
    has(err.message, says, what);
    cf_config_free(c);
    cf_error_clear(&err);
}

static void test_found(void) {
    cf_error       err = CF_ERROR_INIT;
    static char    buf[8192];
    cf_report_info info = CF_REPORT_INFO_INIT;
    cf_config*     c;
    cf_config*     plain;

    put_rl("cf_ct.toml.rl", TEXT);
    put_rl("cf_ct.toml", TEXT);
    put_rl("cf_ct.none", TEXT);
    put("cf_ct_plain.toml", TEXT, strlen(TEXT));

    c = one("cf_ct.toml.rl", NULL, 0, &err);
    check(c != NULL && cf_get_int(c, "port", -1) == 8080, "by its extension");
    info.mode = CF_REPORT_FULL;
    check(cf_report(c, &info, buf, sizeof buf) < sizeof buf, "its report fits");
#if CF_WITH_REPORT
    has(buf, "cf_ct.toml.rl (rle):1", "a value's place names the method");
    has(buf, "\"compression\": \"rle\"", "and so does the source");
    has(buf, "\"format_how\": \"extension\"", "the inner extension chose the format");
#endif
    plain = one("cf_ct_plain.toml", NULL, 0, &err);
    check(plain != NULL && cf_fingerprint(plain) == cf_fingerprint(c),
          "the fingerprint is of what it holds, not of how it is packed");
    check(cf_report(plain, &info, buf, sizeof buf) < sizeof buf &&
              strstr(buf, "compression") == NULL,
          "a plain file says nothing of it");
    cf_config_free(plain);
    cf_config_free(c);

    c = one("cf_ct.toml", NULL, 0, &err);
    check(c != NULL && cf_get_int(c, "port", -1) == 8080, "by its first bytes");
    cf_config_free(c);
    c = one("cf_ct.none", NULL, 0, &err);
    check(c != NULL && cf_get_int(c, "port", -1) == 8080,
          "and the format by what it holds");
    cf_config_free(c);
    c = one("cf_ct.toml.rl", "toml", 0, &err);
    check(c != NULL && cf_get_int(c, "port", -1) == 8080, "with a format named");
    cf_config_free(c);
}

static void test_refused(void) {
    unsigned char once[256], twice[512];
    size_t        n;

    refused("cf_ct.toml", NULL, CF_COMPRESSED_NONE, CF_REASON_NONE,
            "is compressed and this source takes none", "a source that takes none");
    refused("cf_ct_plain.toml", NULL, CF_COMPRESSED_GZIP, CF_REASON_UNPACK_CORRUPT,
            "'cf_ct_plain.toml' is not gzip", "bytes that are not what a flag says");
    refused("cf_ct_plain.toml", NULL, CF_COMPRESSED_ZSTD, CF_REASON_UNPACK_CORRUPT,
            "'cf_ct_plain.toml' is not zstd", "the same of zstd");
    /* A zstd document may begin with a skippable frame: zstd's reader has it,
       and says which bytes are none. */
    put("cf_ct_bad.toml", "\x5f\x2a\x4d\x18\1\0\0\0-tail", 13u);
#if CF_WITH_ZSTD
    refused("cf_ct_bad.toml", NULL, CF_COMPRESSED_ZSTD, CF_REASON_UNPACK_CORRUPT,
            "after the last zstd frame", "a skippable frame first");
#else
    refused("cf_ct_bad.toml", NULL, CF_COMPRESSED_ZSTD, CF_REASON_NONE, "CF_WITH_ZSTD",
            "a skippable frame first");
#endif
    put("cf_ct_bad.toml.rl", TEXT, strlen(TEXT));
    refused("cf_ct_bad.toml.rl", NULL, 0, CF_REASON_UNPACK_CORRUPT, "'rle' is damaged",
            "bytes that are not what the extension says");
    put_rl("cf_ct_bad.toml.rl", "port = 1\nname = =\n");
    refused("cf_ct_bad.toml.rl", NULL, 0, CF_REASON_SYNTAX,
            "cf_ct_bad.toml.rl (rle):2:", "an error's place is in what was unpacked");
    n = rl_pack("port = 1\n", 9, once);
    n = rl_pack(once, n, twice);
    put("cf_ct_bad.toml.rl", twice, n);
    refused("cf_ct_bad.toml.rl", NULL, 0, CF_REASON_NESTED, "one layer only",
            "compressed twice");
}

/* A variable whose bytes start as a method's do: they are not unpacked. */
static void test_variable(void) {
    cf_error      err = CF_ERROR_INIT;
    unsigned char packed[128];
    size_t        n = rl_pack(TEXT, strlen(TEXT), packed);
    cf_builder*   b = begin();
    cf_config*    c;

    packed[n] = '\0';
#ifdef _WIN32
    _putenv_s("CF_CT_DOC", (const char*)packed);
#else
    setenv("CF_CT_DOC", (const char*)packed, 1);
#endif
    cf_builder_unpacker(b, &rl);
    cf_builder_env_document(b, "env", CF_RANK_ENV, "CF_CT_DOC", "toml", 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a variable that holds packed bytes");
    has(err.message, "'CF_CT_DOC' is compressed and this source takes none",
        "is refused, and says so");
    cf_config_free(c);
    cf_error_clear(&err);
#ifdef _WIN32
    _putenv_s("CF_CT_DOC", "");
#else
    unsetenv("CF_CT_DOC");
#endif
}

static void test_others(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  c;
    cf_unpacker other;

    b = begin();
    cf_builder_env_document(b, "env", CF_RANK_ENV, "CF_CT_DOC", "toml",
                            CF_OPTIONAL | CF_COMPRESSED_GZIP);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a variable's text is never compressed");
    has(err.message, "flags 0x20000000 are not source flags",
        "the flag in the message");
    cf_config_free(c);
    b = begin();
    cf_builder_dotenv(b, "env", CF_RANK_ENV, "cf_ct.env", NULL,
                      CF_OPTIONAL | CF_COMPRESSED_NONE);
    c = cf_builder_create(b, &err);
    check(c == NULL, "and neither is a .env file");
    has(err.message, "flags 0x10000000 are not source flags",
        "the flag in the message");
    cf_config_free(c);

    b = begin();
    cf_builder_unpacker(b, &rl);
    cf_builder_unpacker(b, &rl);
    c = cf_builder_create(b, &err);
    check(c == NULL, "two methods of one name");
    has(err.message, "already has an unpacker called 'rle'", "the name in the message");
    cf_config_free(c);
    b          = begin();
    other      = rl;
    other.size = 0;
    cf_builder_unpacker(b, &other);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_SOURCE, "a method with no size");
    cf_config_free(c);
    cf_error_clear(&err);
}

#if CF_WITH_DIR
static void test_dir(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b;
    cf_config*  c;

    (void)make_dir("cf_ct_d");
    put_rl("cf_ct_d/10-a.toml.rl", "port = 1\nname = \"first\"\n");
    put("cf_ct_d/20-b.toml", "port = 2\n", 9);
    b = begin();
    cf_builder_unpacker(b, &rl);
    cf_builder_dir(b, "d", CF_RANK_USER_FILE, "cf_ct_d", NULL, 0);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_get_int(c, "port", -1) == 2 &&
              strcmp(cf_get_text(c, "name", ""), "first") == 0,
          "a directory's files, packed and plain, in order");
    cf_config_free(c);
    put_rl("cf_ct_d/30-c.toml.bak.rl", "port = 3\n");
    b = begin();
    cf_builder_unpacker(b, &rl);
    cf_builder_dir(b, "d", CF_RANK_USER_FILE, "cf_ct_d", NULL, 0);
    c = cf_builder_create(b, &err);
    check(c == NULL, "a packed backup copy is refused as a plain one is");
    has(err.message, "cannot tell the format", "for its inner extension");
    cf_config_free(c);
    cf_error_clear(&err);
    (void)remove("cf_ct_d/10-a.toml.rl");
    (void)remove("cf_ct_d/20-b.toml");
    (void)remove("cf_ct_d/30-c.toml.bak.rl");
    (void)remove_dir("cf_ct_d");
}
#endif

static void test_include(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_config* c;

    put_rl("cf_ct_top.cfx.toml.rl", "\"$include\" = \"cf_ct_in.toml.rl\"\nport = 7\n");
    put_rl("cf_ct_in.toml.rl", "name = \"included\"\n");
    c = one("cf_ct_top.cfx.toml.rl", NULL, 0, &err);
    check(c != NULL && cf_get_int(c, "port", -1) == 7 &&
              strcmp(cf_get_text(c, "name", ""), "included") == 0,
          "a packed file includes another");
    if (c == NULL) {
        printf("  %s\n", err.message);
    }
    cf_config_free(c);
    refused("cf_ct_top.cfx.toml", NULL, 0, CF_REASON_NONE, "",
            "a file that is not there");
    (void)remove("cf_ct_top.cfx.toml.rl");
    (void)remove("cf_ct_in.toml.rl");
}

#if CF_WITH_WRITEBACK
static void test_overrides(void) {
    cf_error               err = CF_ERROR_INIT;
    cf_builder*            b   = begin();
    cf_file_source_options o;
    cf_config*             c;

    cf_file_source_options_init(&o);
    o.format   = "toml";
    o.writable = CF_TRUE;
    o.flags    = CF_OPTIONAL;
    cf_builder_unpacker(b, &rl);
    cf_builder_file_with(b, "o", CF_RANK_USER_FILE, "cf_ct_absent.toml.rl", &o);
    c = cf_builder_create(b, &err);
    check(c == NULL, "an overrides file is never compressed");
    has(err.message, "not written back", "and says why");
    cf_config_free(c);
    b = begin();
    cf_builder_unpacker(b, &rl);
    cf_builder_file_with(b, "o", CF_RANK_USER_FILE, "cf_ct.toml", &o);
    c = cf_builder_create(b, &err);
    check(c == NULL, "nor by its bytes");
    has(err.message, "is compressed", "and says so");
    cf_config_free(c);
    cf_error_clear(&err);
}
#endif

#if CF_WITH_IMAGE
static void test_image(void) {
    static const cf_unpacker* const list[] = {&rl};
    static char                     image[4096];
    static unsigned char            packed[2 * sizeof image + 3];
    static union {
        char   b[1024];
        double align;
    } state;
    cf_error    err = CF_ERROR_INIT;
    cf_config*  c   = one("cf_ct_plain.toml", NULL, 0, &err);
    cf_arena*   ar  = cf_arena_new(NULL, 0);
    cf_keyspace ks;
    cf_source   s;
    size_t      n;

    n = cf_image_write(cf_keys(c), NULL, 0, image, sizeof image);
    check(n > 0 && n <= sizeof image, "an image is made");
    put("cf_ct.img", packed, rl_pack(image, n, packed));
    check(cf_ks_init(&ks, ar, 16) &&
              cf_source_image_file(&s, "i", 5, "cf_ct.img", &state, sizeof state),
          "its source");
    cf_source_image_unpackers(&s, list, 1);
    check(cf_source_load(&s, &ks) && cf_ks_resolve(&ks) &&
              cf_ks_find(&ks, "port", 4) != NULL,
          "a packed image is read");
    if (cf_source_image_error(&s) != NULL) {
        printf("  %s\n", cf_source_image_error(&s)->message);
    }
    cf_arena_free(ar);
    cf_config_free(c);
    (void)remove("cf_ct.img");
}
#endif

#if CF_WITH_ZLIB || CF_WITH_INFLATE
static void test_gzip(void) {
    /* "port = 8080\n" */
    static const unsigned char gz[] = {0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00,
                                       0x02, 0x03, 0x2b, 0xc8, 0x2f, 0x2a, 0x51, 0xb0,
                                       0x55, 0xb0, 0x30, 0xb0, 0x30, 0xe0, 0x02, 0x00,
                                       0xc8, 0x21, 0xbf, 0x80, 0x0c, 0x00, 0x00, 0x00};
    cf_error                   err  = CF_ERROR_INIT;
    cf_builder*                b    = begin();
    cf_config*                 c;

    put("cf_ct.toml.gz", gz, sizeof gz);
    cf_builder_file(b, "f", CF_RANK_USER_FILE, "cf_ct.toml.gz", NULL,
                    CF_COMPRESSED_GZIP);
    cf_builder_document(b, "doc", CF_RANK_USER_FILE, (const char*)gz, sizeof gz, "toml",
                        0);
    c = cf_builder_create(b, &err);
    check(c != NULL && cf_get_int(c, "port", -1) == 8080,
          "gzip, with no method registered");
    cf_config_free(c);
    (void)remove("cf_ct.toml.gz");
}
#endif

#if CF_WITH_EMIT
/* What cf_emit_file writes to a name of `method`'s, it reads back; a build
   without the method writes nothing. */
static void emitted(const char* path, const char* method, cf_bool built) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = begin();
    cf_config*  c;
    cf_config*  back;

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, TEXT, sizeof TEXT - 1, "toml", 0);
    c = cf_builder_create(b, &err);
    check(c != NULL, "a configuration to write");
    if (!built) {
        check(!cf_write_file(c, path, NULL, &err) && err.code == CF_E_CAPABILITY,
              "a method that is not built");
        has(err.message, path, "with the file's name");
        cf_config_free(c);
        return;
    }
    check(cf_write_file(c, path, NULL, &err), "written packed, its format by its name");
    check(!cf_write_new_file(c, path, NULL, &err), "a file that is there is kept");
    b = begin();
    cf_builder_file(b, "f", CF_RANK_USER_FILE, path, NULL,
                    (strcmp(method, "gzip") == 0) ? CF_COMPRESSED_GZIP
                                                  : CF_COMPRESSED_ZSTD);
    back = cf_builder_create(b, &err);
    check(back != NULL && cf_get_int(back, "port", -1) == 8080,
          "and read back, by a flag that takes nothing else");
    check(back != NULL && cf_fingerprint(back) == cf_fingerprint(c),
          "with the fingerprint of what was written");
    cf_config_free(back);
    cf_config_free(c);
    (void)remove(path);
}

static void test_emitted(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = begin();
    cf_config*  c;

    cf_builder_document(b, "doc", CF_RANK_USER_FILE, TEXT, sizeof TEXT - 1, "toml", 0);
    c = cf_builder_create(b, &err);
    emitted("cf_ct_out.toml.gz", "gzip", CF_WITH_ZLIB);
    emitted("cf_ct_out.toml.zst", "zstd", CF_WITH_ZSTD);
    check(!cf_write_file(c, "cf_ct_out.gz", NULL, &err) && err.code == CF_E_CAPABILITY,
          "a name with a method and no format");
    has(err.message, "cannot tell the format of 'cf_ct_out.gz'", "says so");
    check(!cf_write_file(c, "cf_ct_out.toml.xz", NULL, &err) &&
              err.code == CF_E_CAPABILITY,
          "a method that is only read");
    has(err.message, "'cf_ct_out.toml.xz': xz is read and not written", "says so");
    check(remove("cf_ct_out.toml.xz") != 0, "and nothing is there");
    cf_config_free(c);
}
#endif

int main(void) {
    test_found();
    test_refused();
    test_variable();
    test_others();
#if CF_WITH_DIR
    test_dir();
#endif
    test_include();
#if CF_WITH_WRITEBACK
    test_overrides();
#endif
#if CF_WITH_IMAGE
    test_image();
#endif
#if CF_WITH_ZLIB || CF_WITH_INFLATE
    test_gzip();
#endif
#if CF_WITH_EMIT
    test_emitted();
#endif
    (void)remove("cf_ct.toml.rl");
    (void)remove("cf_ct.toml");
    (void)remove("cf_ct.none");
    (void)remove("cf_ct_plain.toml");
    (void)remove("cf_ct_bad.toml.rl");
    return cf_test_done();
}

#else

#if !CF_WITH_COMPRESS && CF_WITH_EMIT && CF_WITH_JSON &&                               \
    !(defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE)
/* Whether the file is the four bytes that were there. */
static cf_bool untouched(const char* path) {
    char    got[8] = "";
    FILE*   f      = fopen(path, "rb");
    cf_bool same   = (cf_bool)(f != NULL && fread(got, 1, sizeof got, f) == 4u &&
                               memcmp(got, "kept", 4) == 0);

    if (f != NULL && fclose(f) != 0) {
        same = CF_FALSE;
    }
    return same;
}

/* No plain document under a compressed file's name. */
static void test_named_packed(void) {
    static const char* const paths[] = {"cf_ct_o.json.gz", "cf_ct_o.json.ZST",
                                        "cf_ct_o.json.zstd", "cf_ct_o.xz",
                                        "cf_ct_o.json.lz4"};
    cf_error                 err     = CF_ERROR_INIT;
    cf_config*               c       = cf_builder_create(begin(), &err);
    size_t                   i;

    check(c != NULL, "an empty configuration");
    for (i = 0; i < sizeof paths / sizeof paths[0]; ++i) {
        put(paths[i], "kept", 4);
        check(!cf_write_file(c, paths[i], "json", &err) && err.code == CF_E_CAPABILITY,
              paths[i]);
        has(err.message, "CF_WITH_COMPRESS", "naming the option");
        check(untouched(paths[i]), "the file there is kept");
        (void)remove(paths[i]);
        check(!cf_write_new_file(c, paths[i], "json", &err) &&
                  err.code == CF_E_CAPABILITY,
              "nor a new one");
        check(remove(paths[i]) != 0, "nothing is written");
    }
    check(cf_write_file(c, "cf_ct_gz", "json", &err), "a name with no extension");
    check(remove("cf_ct_gz") == 0, "is written");
    cf_config_free(c);
}
#endif

/* Nothing is unpacked, and what asks for it is refused. */
int main(void) {
    cf_error    err = CF_ERROR_INIT;
    cf_builder* b   = begin();
    cf_config*  c;

#if !CF_WITH_COMPRESS && CF_WITH_EMIT && CF_WITH_JSON &&                               \
    !(defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE)
    test_named_packed();
#endif
#if !CF_WITH_COMPRESS
    cf_builder_unpacker(b, NULL);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_CAPABILITY, "a method in a build without them");
    has(err.message, "CF_WITH_COMPRESS", "naming the option");
    cf_config_free(c);
    put("cf_ct_plain.json", "{}", 2);
    b = begin();
    cf_builder_file(b, "f", CF_RANK_USER_FILE, "cf_ct_plain.json", NULL,
                    CF_COMPRESSED_GZIP);
    c = cf_builder_create(b, &err);
    check(c == NULL && err.code == CF_E_CAPABILITY, "a flag in a build without them");
    (void)remove("cf_ct_plain.json");
#else
    c = cf_builder_create(b, &err);
    check(c != NULL, "a build without TOML");
    (void)put;
#endif
    cf_config_free(c);
    return cf_test_done();
}

#endif
