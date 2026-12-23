/*
 * test_gzip.c - gzip through zlib (Y-16, D-198) or the built-in inflate
 * (Y-21-m, D-202): the framing read here, the check values, the members in a
 * loop, the bound, zlib's least version, and what a build with neither says.
 */

#include <configforge/cf_compress.h>

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "unpack_test.h"

/* "port = 8080\n" */
static const unsigned char good[] = {0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00,
                                     0x02, 0x03, 0x2b, 0xc8, 0x2f, 0x2a, 0x51, 0xb0,
                                     0x55, 0xb0, 0x30, 0xb0, 0x30, 0xe0, 0x02, 0x00,
                                     0xc8, 0x21, 0xbf, 0x80, 0x0c, 0x00, 0x00, 0x00};

static void test_named(void) {
    const cf_unpacker* list[1];

    list[0] = cf_gzip_unpacker();
    check(list[0] != NULL && list[0] == cf_gzip_unpacker(), "gzip: a constant");
    check(cf_unpack_detect(list, 1, NULL, 0, "a.toml.GZ") == list[0],
          "gzip: found by its extension");
    check(cf_unpack_detect(list, 1, good, sizeof good, "a.toml") == list[0],
          "gzip: found by its first bytes");
    check(cf_unpack_limit(list[0], NULL, 10) == 640u + CF_UNPACK_DEFAULT_FLOOR,
          "gzip: the default bound");
}

#if CF_WITH_ZLIB || CF_WITH_INFLATE

/* The same, with an extra field, a name, a comment and a header CRC. */
static const unsigned char fields[] = {
    0x1f, 0x8b, 0x08, 0x1e, 0x00, 0x00, 0x00, 0x00, 0x02, 0x03, 0x03, 0x00, 0x61,
    0x62, 0x63, 0x61, 0x2e, 0x74, 0x6f, 0x6d, 0x6c, 0x00, 0x6e, 0x6f, 0x74, 0x65,
    0x00, 0x12, 0x34, 0x2b, 0xc8, 0x2f, 0x2a, 0x51, 0xb0, 0x55, 0xb0, 0x30, 0xb0,
    0x30, 0xe0, 0x02, 0x00, 0xc8, 0x21, 0xbf, 0x80, 0x0c, 0x00, 0x00, 0x00};

/* 10000 zero bytes. */
static const unsigned char zeros[] = {
    0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x03, 0xed, 0xc1,
    0x01, 0x0d, 0x00, 0x00, 0x00, 0xc2, 0xa0, 0xf7, 0x4f, 0x6d, 0x0e, 0x37,
    0xa0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xe0, 0xdf,
    0x00, 0x2e, 0xca, 0x3b, 0x4d, 0x10, 0x27, 0x00, 0x00};

/* No bytes at all. */
static const unsigned char empty[] = {0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00,
                                      0x00, 0x02, 0x03, 0x03, 0x00, 0x00, 0x00,
                                      0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

static void test_members(void) {
    unsigned char two[2 * sizeof good + sizeof empty];

    unpacks(cf_gzip_unpacker(), good, sizeof good, "port = 8080\n", "gzip: one member");
    unpacks(cf_gzip_unpacker(), fields, sizeof fields, "port = 8080\n",
            "gzip: every optional field");
    unpacks(cf_gzip_unpacker(), empty, sizeof empty, "", "gzip: an empty document");
    memcpy(two, good, sizeof good);
    memcpy(two + sizeof good, empty, sizeof empty);
    memcpy(two + sizeof good + sizeof empty, good, sizeof good);
    unpacks(cf_gzip_unpacker(), two, sizeof two, "port = 8080\nport = 8080\n",
            "gzip: three members");
    two[sizeof good] = 'x';
    refuses(cf_gzip_unpacker(), two, sizeof good + 1u,
            "trailing bytes after the last gzip member",
            "gzip: bytes after the last member");
    refuses(cf_gzip_unpacker(), two, sizeof two,
            "trailing bytes after the last gzip member",
            "gzip: a second member without its mark");
}

/* `good` with one byte changed. */
static void changed(size_t at, unsigned char to, const char* says, const char* what) {
    unsigned char b[sizeof good];

    memcpy(b, good, sizeof good);
    b[at] = to;
    refuses(cf_gzip_unpacker(), b, sizeof b, says, what);
}

static void test_damaged(void) {
    unsigned char* big;

    refuses_every_cut(cf_gzip_unpacker(), fields, sizeof fields,
                      "gzip: cut anywhere, it is refused as damaged");
    changed(0, 0x1e, "no gzip mark", "gzip: no mark");
    changed(2, 7, "method is not deflate", "gzip: another method");
    changed(3, 0x20, "reserved flag", "gzip: a reserved flag");
    changed(10, 0xff, "not deflate", "gzip: a body that is not deflate");
    changed(sizeof good - 8u, 0xc9, "CRC-32 does not match", "gzip: a wrong CRC-32");
    changed(sizeof good - 4u, 0x0d, "length does not match", "gzip: a wrong length");

    /* A name of 5000 bytes, and one of the 4096 allowed. */
    big = (unsigned char*)malloc(10u + 5001u + sizeof good);
    if (big == NULL) {
        check(0, "gzip: room for a long name");
        return;
    }
    memcpy(big, good, 10);
    big[3] = 0x08;
    memset(big + 10, 'n', 5000);
    big[5010] = '\0';
    memcpy(big + 5011, good + 10, sizeof good - 10u);
    refuses(cf_gzip_unpacker(), big, 5001u + sizeof good, "over 4096 bytes",
            "gzip: a name too long");
    big[4106] = '\0';
    memcpy(big + 4107, good + 10, sizeof good - 10u);
    unpacks(cf_gzip_unpacker(), big, 4097u + sizeof good, "port = 8080\n",
            "gzip: the longest name");
    free(big);
}

static void test_bound(void) {
    cf_error          err = CF_ERROR_INIT;
    cf_unpack_options o;
    cf_arena*         ar    = cf_arena_new(NULL, 0);
    unsigned char*    out   = NULL;
    size_t            out_n = 0;
    unsigned char     lies[sizeof zeros];

    cf_unpack_options_init(&o);
    o.min_floor = 0;
    check(ar != NULL && !cf_unpack(cf_gzip_unpacker(), &o, zeros, sizeof zeros, ar,
                                   &out, &out_n, &err),
          "gzip: 10000 bytes from 45 are over a ratio of 64");
    check(err.reason == CF_REASON_UNPACK_BOMB, "gzip: the reason unpack-bomb");
    check_text(err.message,
               "'gzip' would make more than 2880 bytes (the bound for 45 compressed "
               "bytes)",
               "gzip: the bound in the message");
    o.max_ratio = 0;
    o.max_size  = 9999;
    check(!cf_unpack(cf_gzip_unpacker(), &o, zeros, sizeof zeros, ar, &out, &out_n,
                     &err) &&
              err.reason == CF_REASON_UNPACK_BOMB,
          "gzip: one byte over the bound");
    o.max_size = 10000;
    check(cf_unpack(cf_gzip_unpacker(), &o, zeros, sizeof zeros, ar, &out, &out_n,
                    &err) &&
              out_n == 10000u && out[0] == 0 && out[9999] == 0,
          "gzip: the bound to the byte");
    o.max_size = 0;
    check(cf_unpack(cf_gzip_unpacker(), &o, zeros, sizeof zeros, ar, &out, &out_n,
                    &err) &&
              out_n == 10000u,
          "gzip: no bound at all");
    /* A trailer's length is a claim: a small one costs a copy, and a large
       one no memory; either is refused at the end. */
    memcpy(lies, zeros, sizeof zeros);
    lies[sizeof zeros - 4u] = 1;
    lies[sizeof zeros - 3u] = 0;
    refuses(cf_gzip_unpacker(), lies, sizeof lies, "length does not match",
            "gzip: a length too small");
    memset(lies + sizeof zeros - 4u, 0xff, 4);
    refuses(cf_gzip_unpacker(), lies, sizeof lies, "length does not match",
            "gzip: a length too large");
    cf_arena_free(ar);
    ar = cf_arena_new(NULL, 0);
    check(ar != NULL &&
              !cf_unpack(cf_gzip_unpacker(), &o, lies, sizeof lies, ar, &out, &out_n,
                         &err) &&
              cf_arena_used(ar) < 100000u,
          "gzip: 4 GB claimed with no bound take no more than what is there");
    cf_arena_free(ar);
}

#if CF_WITH_ZLIB
static cf_bool with_version(const char* version, cf_error* err) {
    cf_unpacker    u     = *cf_gzip_unpacker();
    cf_arena*      ar    = cf_arena_new(NULL, 0);
    unsigned char* out   = NULL;
    size_t         out_n = 0;
    cf_bool        ok;

    u.data = version;
    ok = (ar != NULL && cf_unpack(&u, NULL, good, sizeof good, ar, &out, &out_n, err))
             ? CF_TRUE
             : CF_FALSE;
    cf_arena_free(ar);
    return ok;
}

static void test_version(void) {
    cf_error err = CF_ERROR_INIT;

    check(with_version("1.2.13", &err) && with_version("1.3", &err) &&
              with_version("2", &err) && with_version("1.3.1.zlib-ng", &err),
          "gzip: 1.2.13 and later");
    check(!with_version("1.2.12", &err) && err.code == CF_E_CAPABILITY,
          "gzip: 1.2.12 is refused");
    check_text(err.message,
               "'gzip' cannot unpack: the zlib in use is 1.2.12; ConfigForge needs "
               "1.2.13 or later",
               "gzip: both versions in the message");
    check(!with_version("1.2", &err) && !with_version("0.9.9", &err) &&
              !with_version("", &err),
          "gzip: older ones, and none");
}
#endif

int main(void) {
    unpack_case c;

    test_named();
    test_members();
    test_damaged();
    test_bound();
#if CF_WITH_ZLIB
    test_version();
#endif
    c.u  = cf_gzip_unpacker();
    c.in = zeros;
    c.n  = sizeof zeros;
    (void)cf_oom_sweep("cf_unpack gzip", try_unpack, &c);
    return unpack_test_done();
}

#else

int main(void) {
    test_named();
    not_built(cf_gzip_unpacker(), good, sizeof good,
              "'gzip' cannot unpack: this build has no gzip: it needs CF_WITH_ZLIB "
              "or CF_WITH_INFLATE");
    return unpack_test_done();
}

#endif
