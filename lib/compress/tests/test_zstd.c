/*
 * test_zstd.c - zstd through libzstd (Y-17, D-199): the walk over the frames,
 * a window past the bound, the checksum, the frames in a loop, the bound on
 * the output, libzstd's least version, and what a build without
 * CF_WITH_ZSTD says.
 */

#include <configforge/cf_compress.h>

#include <stddef.h>
#include <string.h>

#include "unpack_test.h"

/* "port = 8080\n", its length in the header and a checksum after it. */
static const unsigned char good[] = {
    0x28, 0xb5, 0x2f, 0xfd, 0x24, 0x0c, 0x61, 0x00, 0x00, 0x70, 0x6f, 0x72, 0x74,
    0x20, 0x3d, 0x20, 0x38, 0x30, 0x38, 0x30, 0x0a, 0xec, 0x6b, 0x57, 0xd6};

static void test_named(void) {
    const cf_unpacker* list[2];

    list[0] = cf_gzip_unpacker();
    list[1] = cf_zstd_unpacker();
    check(list[1] != NULL && list[1] == cf_zstd_unpacker(), "zstd: a constant");
    check(cf_unpack_detect(list, 2, NULL, 0, "a.toml.zst") == list[1] &&
              cf_unpack_detect(list, 2, NULL, 0, "a.toml.ZSTD") == list[1],
          "zstd: found by its extensions");
    check(cf_unpack_detect(list, 2, good, sizeof good, NULL) == list[1],
          "zstd: found by its first bytes");
}

#if CF_WITH_ZSTD

/* The same line twenty times, written as a stream: no length, a 2 MiB window. */
static const unsigned char streamed[] = {
    0x28, 0xb5, 0x2f, 0xfd, 0x00, 0x58, 0x9d, 0x00, 0x00, 0x60, 0x70, 0x6f, 0x72, 0x74,
    0x20, 0x3d, 0x20, 0x38, 0x30, 0x38, 0x30, 0x0a, 0x01, 0x00, 0xe1, 0x53, 0x25, 0x09};

/* The same with a 16 MiB window. */
static const unsigned char wide[] = {
    0x28, 0xb5, 0x2f, 0xfd, 0x00, 0x70, 0x9d, 0x00, 0x00, 0x60, 0x70, 0x6f, 0x72, 0x74,
    0x20, 0x3d, 0x20, 0x38, 0x30, 0x38, 0x30, 0x0a, 0x01, 0x00, 0xe1, 0x53, 0x25, 0x09};

/* 10000 zero bytes. */
static const unsigned char zeros[] = {0x28, 0xb5, 0x2f, 0xfd, 0x60, 0x10, 0x26,
                                      0x4d, 0x00, 0x00, 0x10, 0x00, 0x00, 0x01,
                                      0x00, 0x0b, 0x87, 0x07, 0x58};

/* No bytes at all. */
static const unsigned char empty[] = {0x28, 0xb5, 0x2f, 0xfd, 0x20,
                                      0x00, 0x01, 0x00, 0x00};

/* A skippable frame of four bytes. */
static const unsigned char skipped[] = {0x5f, 0x2a, 0x4d, 0x18, 4,    0,
                                        0,    0,    0xde, 0xad, 0xbe, 0xef};

#define LINE "port = 8080\n"
#define LINES5 LINE LINE LINE LINE LINE
#define LINES20 LINES5 LINES5 LINES5 LINES5

static void test_frames(void) {
    const cf_unpacker* u = cf_zstd_unpacker();
    unsigned char      b[2 * sizeof skipped + sizeof good + sizeof streamed + 1];
    size_t             n = 0;

    unpacks(u, good, sizeof good, LINE, "zstd: one frame");
    unpacks(u, streamed, sizeof streamed, LINES20, "zstd: a frame of no known length");
    unpacks(u, empty, sizeof empty, "", "zstd: an empty document");
    unpacks(u, skipped, sizeof skipped, "", "zstd: only a skippable frame");
    memcpy(b, skipped, sizeof skipped);
    n += sizeof skipped;
    memcpy(b + n, good, sizeof good);
    n += sizeof good;
    memcpy(b + n, skipped, sizeof skipped);
    n += sizeof skipped;
    memcpy(b + n, streamed, sizeof streamed);
    n += sizeof streamed;
    unpacks(u, b, n, LINE LINES20, "zstd: frames, and skippable ones among them");
    b[n] = 0x28;
    refuses(u, b, n + 1u, "trailing bytes after the last zstd frame",
            "zstd: bytes after the last frame");
}

/* `good` with one byte changed. */
static void changed(size_t at, unsigned char to, const char* says, const char* what) {
    unsigned char b[sizeof good];

    memcpy(b, good, sizeof good);
    b[at] = to;
    refuses(cf_zstd_unpacker(), b, sizeof b, says, what);
}

static void test_damaged(void) {
    const cf_unpacker* u = cf_zstd_unpacker();

    refuses_every_cut(u, good, sizeof good, "zstd: cut anywhere");
    refuses_every_cut(u, streamed, sizeof streamed, "zstd: a stream cut anywhere");
    refuses_every_cut(u, skipped, sizeof skipped, "zstd: a skippable frame cut");
    changed(0, 0x27, "no zstd mark", "zstd: no mark");
    changed(4, 0x2c, "reserved bit", "zstd: a reserved bit");
    changed(5, 13, "is damaged", "zstd: a length its blocks do not make");
    changed(5, 11, "is damaged", "zstd: a length its blocks pass");
    changed(6, 0x67, "no known kind", "zstd: a block of no kind");
    changed(sizeof good - 1u, 0xd7, "checksum", "zstd: a wrong checksum");
}

static void test_window(void) {
    cf_error          err = CF_ERROR_INIT;
    cf_unpack_options o;
    cf_arena*         ar    = cf_arena_new(NULL, 0);
    unsigned char*    out   = NULL;
    size_t            out_n = 0;

    cf_unpack_options_init(&o);
    check(ar != NULL &&
              !cf_unpack(cf_zstd_unpacker(), &o, wide, sizeof wide, ar, &out, &out_n,
                         &err) &&
              err.code == CF_E_SOURCE && err.reason == CF_REASON_UNPACK_BOMB,
          "zstd: a 16 MiB window is refused as a bomb");
    check_text(err.message,
               "'zstd' asks for a window of 16777216 bytes; the bound is 8388608",
               "zstd: both windows in the message");
    o.window = 16777216;
    check(
        cf_unpack(cf_zstd_unpacker(), &o, wide, sizeof wide, ar, &out, &out_n, &err) &&
            out_n == 240u,
        "zstd: and read when the caller allows it");
    o.window = 0;
    check(cf_unpack(cf_zstd_unpacker(), &o, wide, sizeof wide, ar, &out, &out_n, &err),
          "zstd: or sets no bound");
    cf_arena_free(ar);
}

static void test_bound(void) {
    cf_error          err = CF_ERROR_INIT;
    cf_unpack_options o;
    cf_arena*         ar    = cf_arena_new(NULL, 0);
    unsigned char*    out   = NULL;
    size_t            out_n = 0;
    unsigned char     lies[sizeof zeros + 2u];

    cf_unpack_options_init(&o);
    o.max_ratio = 0;
    o.max_size  = 9999;
    check(ar != NULL &&
              !cf_unpack(cf_zstd_unpacker(), &o, zeros, sizeof zeros, ar, &out, &out_n,
                         &err) &&
              err.reason == CF_REASON_UNPACK_BOMB,
          "zstd: one byte over the bound");
    has(err.message, "more than 9999 bytes", "zstd: the bound in the message");
    o.max_size = 10000;
    check(cf_unpack(cf_zstd_unpacker(), &o, zeros, sizeof zeros, ar, &out, &out_n,
                    &err) &&
              out_n == 10000u && out[0] == 0 && out[9999] == 0,
          "zstd: the bound to the byte");
    o.max_size = 239;
    check(!cf_unpack(cf_zstd_unpacker(), &o, streamed, sizeof streamed, ar, &out,
                     &out_n, &err) &&
              err.reason == CF_REASON_UNPACK_BOMB,
          "zstd: over the bound, with no length in the header");
    o.max_size = 240;
    check(cf_unpack(cf_zstd_unpacker(), &o, streamed, sizeof streamed, ar, &out, &out_n,
                    &err) &&
              out_n == 240u,
          "zstd: the bound to the byte, with no length in the header");
    cf_arena_free(ar);
    /* A length past what the blocks can make takes no memory. */
    memcpy(lies, zeros, 4);
    memcpy(lies + 4, "\xa0\0\0\0\x40", 5); /* one segment of 1 GiB, it says */
    memcpy(lies + 9, zeros + 7, sizeof zeros - 7u);
    ar         = cf_arena_new(NULL, 0);
    o.max_size = 0;
    check(ar != NULL &&
              !cf_unpack(cf_zstd_unpacker(), &o, lies, sizeof lies, ar, &out, &out_n,
                         &err) &&
              cf_arena_used(ar) < 1000000u,
          "zstd: a claimed length takes no more than the blocks could make");
    cf_arena_free(ar);
}

static cf_bool with_version(const unsigned* version, cf_error* err) {
    cf_unpacker    u     = *cf_zstd_unpacker();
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
    static const unsigned least = 10500, older = 10410;
    cf_error              err = CF_ERROR_INIT;

    check(with_version(&least, &err), "zstd: 1.5.0");
    check(!with_version(&older, &err) && err.code == CF_E_CAPABILITY,
          "zstd: 1.4.10 is refused");
    check_text(err.message,
               "'zstd' cannot unpack: the zstd in use is 1.4.10; ConfigForge needs "
               "1.5.0 or later",
               "zstd: both versions in the message");
}

int main(void) {
    unpack_case c;

    test_named();
    test_frames();
    test_damaged();
    test_window();
    test_bound();
    test_version();
    c.u  = cf_zstd_unpacker();
    c.in = zeros;
    c.n  = sizeof zeros;
    (void)cf_oom_sweep("cf_unpack zstd", try_unpack, &c);
    return unpack_test_done();
}

#else

int main(void) {
    test_named();
    not_built(cf_zstd_unpacker(), good, sizeof good,
              "'zstd' cannot unpack: this build has no zstd: it needs CF_WITH_ZSTD");
    return unpack_test_done();
}

#endif
