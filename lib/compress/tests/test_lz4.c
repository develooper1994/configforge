/*
 * test_lz4.c - lz4 frames through liblz4 (Y-22-m, D-203): the walk over the
 * frames, blocks that lean on the one before, the hashes, the bounds, and what
 * a build without CF_WITH_LZ4 says.
 */

#include <configforge/cf_compress.h>

#include <stddef.h>
#include <string.h>

#include "unpack_test.h"

#define LINE "port = 8080\n"

/* LINE, by `lz4`. */
static const unsigned char good[] = {0x04, 0x22, 0x4d, 0x18, 0x64, 0x40, 0xa7, 0x0c,
                                     0x00, 0x00, 0x80, 0x70, 0x6f, 0x72, 0x74, 0x20,
                                     0x3d, 0x20, 0x38, 0x30, 0x38, 0x30, 0x0a, 0x00,
                                     0x00, 0x00, 0x00, 0x67, 0x89, 0xaf, 0x2b};

static void test_named(void) {
    const cf_unpacker* list[2];

    list[0] = cf_gzip_unpacker();
    list[1] = cf_lz4_unpacker();
    check(list[1] != NULL && list[1] == cf_lz4_unpacker(), "lz4: a constant");
    check(cf_unpack_detect(list, 2, NULL, 0, "a.toml.LZ4") == list[1],
          "lz4: found by its extension");
    check(cf_unpack_detect(list, 2, good, sizeof good, "a.toml") == list[1],
          "lz4: found by its first bytes");
}

#if CF_WITH_LZ4

#include <lz4frame.h>

/* LINE with its size, a hash after each block and blocks of 4 MiB; and with
   no hash, blocks of 64 KiB, each leaning on the one before. */
static const unsigned char full[] = {
    0x04, 0x22, 0x4d, 0x18, 0x7c, 0x70, 0x0c, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x67, 0x0c, 0x00, 0x00, 0x80, 0x70, 0x6f, 0x72,
    0x74, 0x20, 0x3d, 0x20, 0x38, 0x30, 0x38, 0x30, 0x0a, 0x67, 0x89,
    0xaf, 0x2b, 0x00, 0x00, 0x00, 0x00, 0x67, 0x89, 0xaf, 0x2b};
static const unsigned char bare[] = {
    0x04, 0x22, 0x4d, 0x18, 0x60, 0x40, 0x82, 0x0c, 0x00, 0x00, 0x80, 0x70, 0x6f, 0x72,
    0x74, 0x20, 0x3d, 0x20, 0x38, 0x30, 0x38, 0x30, 0x0a, 0x00, 0x00, 0x00, 0x00};

/* 10000 zero bytes, and no bytes at all. */
static const unsigned char zeros[] = {
    0x04, 0x22, 0x4d, 0x18, 0x64, 0x40, 0xa7, 0x32, 0x00, 0x00, 0x00, 0x1f, 0x00, 0x01,
    0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x1e, 0x50,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x42, 0x01, 0xa2, 0xf0};
static const unsigned char empty[] = {0x04, 0x22, 0x4d, 0x18, 0x64, 0x40, 0xa7, 0x00,
                                      0x00, 0x00, 0x00, 0x05, 0x5d, 0xcc, 0x02};

/* A skippable frame of three bytes. */
static const unsigned char skipped[] = {0x5a, 0x2a, 0x4d, 0x18, 0x03, 0x00,
                                        0x00, 0x00, 'a',  'b',  'c'};

static void test_frames(void) {
    unsigned char      b[sizeof full + sizeof skipped + sizeof bare + sizeof empty + 1];
    const cf_unpacker* u = cf_lz4_unpacker();
    size_t             n = 0;

    unpacks(u, good, sizeof good, LINE, "lz4: one frame");
    unpacks(u, full, sizeof full, LINE, "lz4: every optional part");
    unpacks(u, bare, sizeof bare, LINE, "lz4: and none");
    unpacks(u, empty, sizeof empty, "", "lz4: an empty document");
    unpacks(u, skipped, sizeof skipped, "", "lz4: a skippable frame alone");
    memcpy(b, full, sizeof full);
    n += sizeof full;
    memcpy(b + n, skipped, sizeof skipped);
    n += sizeof skipped;
    memcpy(b + n, bare, sizeof bare);
    n += sizeof bare;
    memcpy(b + n, empty, sizeof empty);
    n += sizeof empty;
    unpacks(u, b, n, LINE LINE, "lz4: four frames");
    b[n] = 'x';
    refuses(u, b, n + 1u, "trailing bytes after the last lz4 frame",
            "lz4: a byte after the last frame");
}

/* `full` with one byte changed. */
static void changed(size_t at, unsigned flip, const char* says, const char* what) {
    unsigned char b[sizeof full];

    memcpy(b, full, sizeof full);
    b[at] = (unsigned char)(b[at] ^ flip);
    refuses(cf_lz4_unpacker(), b, sizeof b, says, what);
}

static void test_damaged(void) {
    size_t i;

    refuses_every_cut(cf_lz4_unpacker(), full, sizeof full, "lz4: cut anywhere");
    changed(0, 1u, "no lz4 mark", "lz4: no mark");
    changed(4, 0x80u, "no known kind", "lz4: another version of the format");
    changed(4, 1u, "needs a dictionary", "lz4: a dictionary's frame");
    changed(5, 0x40u, "no known kind", "lz4: a block size there is not");
    changed(18, 0x7fu, "longer than its frame allows", "lz4: a block too long");
    for (i = 0; i < sizeof full; ++i) {
        changed(i, 0x10u, "is damaged", "lz4: any byte changed");
    }
}

static cf_bool with(const cf_unpack_options* o, const unsigned char* in, size_t n,
                    cf_arena* ar, size_t* made, cf_error* err) {
    unsigned char* out = NULL;

    *made = 0;
    return (ar != NULL && cf_unpack(cf_lz4_unpacker(), o, in, n, ar, &out, made, err))
               ? CF_TRUE
               : CF_FALSE;
}

static void test_bounds(void) {
    cf_error          err = CF_ERROR_INIT;
    cf_arena*         ar  = cf_arena_new(NULL, 0);
    cf_unpack_options o;
    size_t            made;

    cf_unpack_options_init(&o);
    o.window = 65536;
    check(!with(&o, full, sizeof full, ar, &made, &err) &&
              err.reason == CF_REASON_UNPACK_BOMB,
          "lz4: a larger block than the bound");
    has(err.message, "asks for blocks of 4194304 bytes; the bound is 65536",
        "lz4: both in the message");
    check(with(&o, bare, sizeof bare, ar, &made, &err), "lz4: a block at the bound");
    o.window = 0;
    check(with(&o, full, sizeof full, ar, &made, &err), "lz4: no bound on it");
    check(cf_arena_used(ar) < 20000u,
          "lz4: a small block takes no more than it could make");

    o.min_floor = 0;
    check(!with(&o, zeros, sizeof zeros, ar, &made, &err) &&
              err.reason == CF_REASON_UNPACK_BOMB,
          "lz4: past the ratio");
    o.max_ratio = 0;
    o.max_size  = 9999;
    check(!with(&o, zeros, sizeof zeros, ar, &made, &err) &&
              err.reason == CF_REASON_UNPACK_BOMB,
          "lz4: one byte past the size");
    o.max_size = 10000;
    check(with(&o, zeros, sizeof zeros, ar, &made, &err) && made == 10000u,
          "lz4: to the byte");
    cf_arena_free(ar);
}

/* 200,000 bytes in blocks of 64 KiB, each leaning on the one before. */
static void test_linked(void) {
    cf_error           err = CF_ERROR_INIT;
    cf_arena*          ar  = cf_arena_new(NULL, 0);
    LZ4F_preferences_t how;
    unsigned char*     text;
    unsigned char*     packed;
    unsigned char*     out   = NULL;
    size_t             out_n = 0;
    size_t             room, n, i;

    memset(&how, 0, sizeof how);
    how.frameInfo.blockSizeID         = LZ4F_max64KB;
    how.frameInfo.blockMode           = LZ4F_blockLinked;
    how.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;
    how.frameInfo.blockChecksumFlag   = LZ4F_blockChecksumEnabled;
    room                              = LZ4F_compressFrameBound(200000u, &how);
    text   = (ar != NULL) ? (unsigned char*)cf_arena_alloc(ar, 200000u) : NULL;
    packed = (ar != NULL) ? (unsigned char*)cf_arena_alloc(ar, room) : NULL;
    check(text != NULL && packed != NULL, "lz4: room for a long document");
    if (text != NULL && packed != NULL) {
        for (i = 0; i < 200000u; ++i) {
            text[i] = (unsigned char)('a' + (i * i / 97u) % 23u);
        }
        n = LZ4F_compressFrame(packed, room, text, 200000u, &how);
        check(
            !LZ4F_isError(n) &&
                cf_unpack(cf_lz4_unpacker(), NULL, packed, n, ar, &out, &out_n, &err) &&
                out_n == 200000u && memcmp(out, text, out_n) == 0,
            "lz4: blocks that lean on the one before");
    }
    cf_arena_free(ar);
}

int main(void) {
    unpack_case c;

    test_named();
    test_frames();
    test_damaged();
    test_bounds();
    test_linked();
    c.u  = cf_lz4_unpacker();
    c.in = zeros;
    c.n  = sizeof zeros;
    (void)cf_oom_sweep("cf_unpack lz4", try_unpack, &c);
    return unpack_test_done();
}

#else

int main(void) {
    test_named();
    not_built(cf_lz4_unpacker(), good, sizeof good,
              "'lz4' cannot unpack: this build has no lz4: it needs CF_WITH_LZ4");
    return unpack_test_done();
}

#endif
