/*
 * test_zstd.c - zstd through libzstd (Y-17, D-199): the walk over the frames,
 * a window past the bound, the checksum, the frames in a loop, the bound on
 * the output, a dictionary (Y-23-m, D-204), and what a build without
 * CF_WITH_ZSTD says. libzstd's least version is test_zstd_version.c's.
 */

#include <configforge/cf_compress.h>

#include <stddef.h>
#include <stdlib.h>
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

/* `zstd --train` over sixty small TOML files, --maxdict=300 --dictID=77. */
static const unsigned char dict77[] = {
    0x37, 0xa4, 0x30, 0xec, 0x4d, 0x00, 0x00, 0x00, 0x2d, 0x10, 0xb0, 0x5c, 0x3a, 0x30,
    0x0c, 0xc3, 0x30, 0x0c, 0xc3, 0x30, 0x0c, 0xc3, 0x30, 0x0c, 0x14, 0x89, 0x04, 0x80,
    0x65, 0x66, 0x66, 0x66, 0x66, 0x90, 0xbd, 0xf7, 0x4e, 0x49, 0x26, 0x77, 0x45, 0x44,
    0x84, 0x2a, 0x22, 0x22, 0x22, 0x22, 0x22, 0x54, 0x11, 0x11, 0x11, 0x05, 0x23, 0x23,
    0x10, 0x08, 0x04, 0x02, 0x32, 0xb2, 0x95, 0x24, 0x49, 0x07, 0x34, 0x60, 0xc0, 0x80,
    0x81, 0x01, 0x04, 0x0a, 0x03, 0x0a, 0x22, 0x03, 0x20, 0x3f, 0x03, 0x03, 0x03, 0x03,
    0x18, 0x43, 0x13, 0x3b, 0xa3, 0xc2, 0x00, 0x31, 0x10, 0x0d, 0x4c, 0x31, 0x3c, 0xc6,
    0x28, 0x83, 0x99, 0x31, 0x66, 0x66, 0x66, 0x66, 0xb6, 0x6d, 0xf4, 0xb1, 0xa9, 0x3a,
    0x0c, 0xc3, 0x30, 0xc6, 0x18, 0x63, 0x8c, 0x31, 0xc6, 0x18, 0x63, 0x8c, 0x31, 0x33,
    0x33, 0x33, 0xb3, 0x6d, 0x03, 0x01, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x08,
    0x00, 0x00, 0x00, 0x65, 0x33, 0x2e, 0x65, 0x78, 0x61, 0x6d, 0x70, 0x6c, 0x65, 0x2e,
    0x6f, 0x72, 0x67, 0x22, 0x0a, 0x70, 0x6f, 0x72, 0x74, 0x20, 0x3d, 0x20, 0x38, 0x30,
    0x30, 0x33, 0x0a, 0x74, 0x69, 0x6d, 0x65, 0x6f, 0x75, 0x74, 0x5f, 0x6d, 0x73, 0x20,
    0x3d, 0x20, 0x31, 0x30, 0x30, 0x30, 0x0a, 0x0a, 0x5b, 0x6c, 0x6f, 0x65, 0x72, 0x5d,
    0x0a, 0x68, 0x6f, 0x73, 0x74, 0x20, 0x3d, 0x20, 0x22, 0x6e, 0x6f, 0x64, 0x65, 0x32,
    0x32, 0x2e, 0x65, 0x78, 0x61, 0x6d, 0x70, 0x6c, 0x65, 0x2e, 0x6f, 0x72, 0x67, 0x22,
    0x0a, 0x70, 0x6f, 0x72, 0x74, 0x20, 0x3d, 0x20, 0x38, 0x30, 0x32, 0x32, 0x0a, 0x74,
    0x69, 0x6d, 0x65, 0x6f, 0x75, 0x20, 0x38, 0x30, 0x33, 0x38, 0x0a, 0x74, 0x69, 0x6d,
    0x65, 0x6f, 0x75, 0x74, 0x5f, 0x6d, 0x73, 0x20, 0x3d, 0x20, 0x35, 0x30, 0x30, 0x0a,
    0x0a, 0x5b, 0x6c, 0x6f, 0x67, 0x5d, 0x0a, 0x6c, 0x65, 0x76, 0x65, 0x6c, 0x20, 0x3d,
    0x20, 0x22, 0x64, 0x65, 0x62, 0x75, 0x67, 0x22, 0x0a, 0x66, 0x69, 0x6c, 0x65, 0x20,
    0x38, 0x30, 0x31, 0x31, 0x0a, 0x74,
};

/* `zstd -19 -D` of one of them, and with another dictionary, of id 78. */
static const unsigned char with77[] = {
    0x28, 0xb5, 0x2f, 0xfd, 0x25, 0x4d, 0x75, 0xad, 0x01, 0x00, 0x24, 0x02, 0x5b, 0x73,
    0x65, 0x72, 0x76, 0x37, 0x37, 0x32, 0x35, 0x77, 0x61, 0x72, 0x6e, 0x69, 0x6e, 0x2f,
    0x76, 0x61, 0x72, 0x2f, 0x6c, 0x6f, 0x67, 0x2f, 0x61, 0x70, 0x70, 0x37, 0x2e, 0x6c,
    0x6f, 0x67, 0x22, 0x0a, 0x06, 0xf0, 0x04, 0x00, 0xa0, 0x09, 0xcc, 0x7b, 0x2e, 0x8b,
    0x16, 0xd8, 0x37, 0x23, 0x4c, 0x09, 0x03, 0x2e, 0x0e, 0x44, 0xc2,
};
static const unsigned char with78[] = {
    0x28, 0xb5, 0x2f, 0xfd, 0x25, 0x4e, 0x75, 0x85, 0x01, 0x00, 0xf0, 0x5b, 0x73,
    0x65, 0x72, 0x76, 0x65, 0x72, 0x5d, 0x0a, 0x68, 0x6f, 0x73, 0x22, 0x37, 0x30,
    0x37, 0x77, 0x61, 0x72, 0x6e, 0x69, 0x6e, 0x67, 0x37, 0x2e, 0x6c, 0x6f, 0x67,
    0x22, 0x0a, 0x06, 0xf0, 0x7d, 0xa5, 0x3e, 0x64, 0x16, 0x6f, 0x7e, 0x0b, 0x5a,
    0xf2, 0x63, 0x5c, 0x9f, 0x50, 0x06, 0x2e, 0x0e, 0x44, 0xc2,
};
static const char in_dict[] = "[server]\n"
                              "host = \"node7.example.org\"\n"
                              "port = 8007\n"
                              "timeout_ms = 250\n"
                              "\n"
                              "[log]\n"
                              "level = \"warning\"\n"
                              "file = \"/var/log/app7.log\"\n";

static const cf_unpacker* with_dictionary(cf_unpacker* u, cf_zstd_dictionary* d) {
    memset(d, 0, sizeof *d);
    d->size     = sizeof *d;
    d->bytes    = dict77;
    d->n        = sizeof dict77;
    d->max_size = CF_UNPACK_DICT_MAX;
    *u          = *cf_zstd_unpacker();
    u->data     = d;
    return u;
}

static void test_dictionary(void) {
    cf_unpacker        u = *cf_zstd_unpacker();
    cf_zstd_dictionary d;
    unsigned char*     big;

    refuses(&u, with77, sizeof with77, "needs dictionary 77, and none is given",
            "zstd: a dictionary's frame without it");
    (void)with_dictionary(&u, &d);
    unpacks(&u, with77, sizeof with77, in_dict, "zstd: with its dictionary");
    refuses(&u, with78, sizeof with78, "needs dictionary 78, not 77",
            "zstd: with another's dictionary");
    unpacks(&u, good, sizeof good, LINE, "zstd: a frame that names none");
    d.n = 20;
    refuses(&u, with77, sizeof with77, "the dictionary given cannot be loaded",
            "zstd: a dictionary cut short");

    /* Bytes that are no trained dictionary are plain content, of id 0. */
    big = (unsigned char*)calloc(1u, 2097152u);
    check(big != NULL, "zstd: room for a large dictionary");
    if (big != NULL) {
        d.bytes = big;
        d.n     = 2097152u;
        refuses(&u, good, sizeof good,
                "a dictionary of 2097152 bytes; the bound is 1048576",
                "zstd: a dictionary over its bound");
        d.max_size = 0;
        unpacks(&u, good, sizeof good, LINE, "zstd: a dictionary with no bound");
        refuses(&u, with77, sizeof with77, "needs dictionary 77, not 0",
                "zstd: content is not the dictionary it needs");
        free(big);
    }
}

int main(void) {
    unpack_case        c;
    cf_unpacker        u;
    cf_zstd_dictionary d;

    test_named();
    test_frames();
    test_damaged();
    test_window();
    test_bound();
    test_dictionary();
    c.u  = cf_zstd_unpacker();
    c.in = zeros;
    c.n  = sizeof zeros;
    (void)cf_oom_sweep("cf_unpack zstd", try_unpack, &c);
    c.u  = with_dictionary(&u, &d);
    c.in = with77;
    c.n  = sizeof with77;
    (void)cf_oom_sweep("cf_unpack zstd with a dictionary", try_unpack, &c);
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
