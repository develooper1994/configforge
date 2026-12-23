/*
 * test_bombs.c - the corpus of compressed documents that ask for too much, or
 * are damaged (Y-19). Each file of bombs/ has a .expect beside it with two
 * reasons: what cf_unpack says of the file, and what a configuration that
 * reads it says ("none": it is read). Its directory is the argument.
 */

#include <configforge/configforge.h>
#include <configforge/cf_compress.h>

#include <stdio.h>
#include <string.h>

#include "cf_test.h"

static const char* const files[] = {
    "gzip-good.gz",    "gzip-1000x.gz",  "gzip-nested.gz", "gzip-truncated.gz",
    "gzip-bad-crc.gz", "zstd-1000x.zst", "zstd-window.zst"};

/* The first line of `path` as two words. */
static cf_bool expected(const char* path, char* unpack, char* source) {
    FILE* f = fopen(path, "r");
    int   n = 0;

    if (f != NULL) {
        n = fscanf(f, "%63s %63s", unpack, source);
        (void)fclose(f);
    }
    return (cf_bool)(n == 2);
}

static void same(const char* file, const char* who, const char* want, cf_bool ok,
                 const cf_error* err) {
    const char* got = cf_reason_name(ok ? CF_REASON_NONE : err->reason);

    if (strcmp(got, want) != 0 || ok != (cf_bool)(strcmp(want, "none") == 0)) {
        printf("%s, %s: expected %s, got %s: %s\n", file, who, want, got, err->message);
        check(CF_FALSE, "the reason is the one the corpus expects");
        return;
    }
    check(CF_TRUE, "the reason is the one the corpus expects");
}

static void one(const char* dir, const char* file, const cf_unpacker* u) {
    static char    path[1024];
    static char    want[1040];
    char           by_unpack[64];
    char           by_source[64];
    cf_error       err  = CF_ERROR_INIT;
    cf_error       read = CF_ERROR_INIT;
    cf_arena*      ar   = cf_arena_new(NULL, 0);
    cf_blob        blob;
    unsigned char* out = NULL;
    size_t         n   = 0;
    cf_bool        ok;
    cf_builder*    b;
    cf_config*     cfg;
    const int      failed = g_fail;

    memset(&blob, 0, sizeof blob);
    (void)cf_fmt(path, sizeof path, "%s/%s", dir, file);
    (void)cf_fmt(want, sizeof want, "%s.expect", path);
    check(expected(want, by_unpack, by_source), "the file has its two reasons");
    check(ar != NULL && cf_blob_file(&blob, ar, path, &err), "the file is read");
    if (g_fail > failed) {
        cf_arena_free(ar);
        return;
    }
    ok = cf_unpack(u, NULL, (const unsigned char*)blob.p, blob.n, ar, &out, &n, &err);
    same(file, "cf_unpack", by_unpack, ok, &err);
    cf_error_clear(&err);
    cf_arena_free(ar);

    b = cf_build(NULL);
    cf_builder_int(b, "server.port", 1, 0, 65535, 0);
    cf_builder_file(b, "corpus", CF_RANK_USER_FILE, path, "toml", 0);
    cfg = cf_builder_create(b, &read);
    same(file, "a file source", by_source, (cf_bool)(cfg != NULL), &read);
    if (cfg != NULL) {
        check(cf_get_int(cfg, "server.port", 0) == 8080,
              "the good file's value is read");
    }
    cf_config_free(cfg);
    cf_error_clear(&read);
}

int main(int argc, char** argv) {
    size_t i;

    if (argc != 2) {
        printf("test_bombs <the directory of the corpus>\n");
        return 2;
    }
    for (i = 0; i < sizeof files / sizeof files[0]; ++i) {
        const cf_bool gzip = (cf_bool)(files[i][0] == 'g');

        if (cf_has_feature(gzip ? "zlib" : "zstd")) {
            one(argv[1], files[i], gzip ? cf_gzip_unpacker() : cf_zstd_unpacker());
        } else {
            printf("skipped: %s: its method is not in this build\n", files[i]);
        }
    }
    return cf_test_done();
}
