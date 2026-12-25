/*
 * lz4.c - LZ4 frames through liblz4, read (Y-22-m, D-203). The frames are
 * walked here first, as zstd.c does: what their blocks can make at most is
 * added up, so that the output is one buffer, and nothing is believed of a
 * length that is only claimed. liblz4 decodes the blocks and checks the
 * hashes.
 *
 * Without CF_WITH_LZ4 the method is still there, so a program links and
 * detects a .lz4 file by name, and unpacking says which option it needs.
 */

#include "configforge/cf_compress.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"

#include <stddef.h>

#if CF_WITH_COMPRESS

/* The largest block a frame can name: 4 MiB. */
#define L4_BLOCK_MAX 4194304u

#if CF_WITH_LZ4

#include <lz4.h>
#include <lz4frame.h>

#include <string.h>

#if LZ4_VERSION_NUMBER < 10904
#error "CF_WITH_LZ4 needs lz4 1.9.4 or later"
#endif
#define L4_LEAST 10904

#define L4_SIZE_MAX ((size_t)-1)
/* No byte of a block makes more than 255. */
#define L4_RATIO 255u

/* What a walk over the frames learns. */
typedef struct l4_walk {
    const unsigned char* in;
    size_t               n;
    size_t               at;
    size_t               most;   /* output bytes at most, saturated */
    size_t               window; /* the bound on a block; 0: none */
} l4_walk;

static cf_bool l4_corrupt(cf_error* err, const char* what) {
    return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "%s", what);
}

static unsigned long l4_le32(const unsigned char* p) {
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
           ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

/* `n` bytes of the input taken, when it has them. */
static cf_bool l4_take(l4_walk* w, size_t n, cf_error* err) {
    if (w->n - w->at < n) {
        return l4_corrupt(err, "an lz4 frame is cut short");
    }
    w->at += n;
    return CF_TRUE;
}

/* A skippable frame: a mark, a length, and as many bytes of anyone's. */
static cf_bool l4_skippable(const l4_walk* w) {
    return (w->n - w->at >= 4u &&
            (l4_le32(w->in + w->at) & 0xfffffff0UL) == 0x184d2a50UL)
               ? CF_TRUE
               : CF_FALSE;
}

/* A frame's blocks, each of at most `block` bytes, `sums` after each. */
static cf_bool l4_blocks(l4_walk* w, size_t block, size_t sums, cf_error* err) {
    for (;;) {
        unsigned long head;
        size_t        size, made;

        if (!l4_take(w, 4, err)) {
            return CF_FALSE;
        }
        head = l4_le32(w->in + w->at - 4u);
        if (head == 0) {
            return CF_TRUE;
        }
        size = (size_t)(head & 0x7fffffffUL);
        if (size > block) {
            return l4_corrupt(err, "an lz4 block is longer than its frame allows");
        }
        made = size;
        if ((head & 0x80000000UL) == 0) {
            made = (size > block / L4_RATIO) ? block : size * L4_RATIO;
        }
        w->most = (w->most > L4_SIZE_MAX - made) ? L4_SIZE_MAX : w->most + made;
        if (!l4_take(w, size, err) || !l4_take(w, sums, err)) {
            return CF_FALSE;
        }
    }
}

/* One frame walked, of either kind. */
static cf_bool l4_frame(l4_walk* w, cf_error* err) {
    const unsigned char* h = w->in + w->at;
    unsigned             flags, code;
    size_t               block;

    if (l4_skippable(w)) {
        return (l4_take(w, 8, err) && l4_take(w, (size_t)l4_le32(h + 4), err))
                   ? CF_TRUE
                   : CF_FALSE;
    }
    if (w->n - w->at < 4u || l4_le32(h) != 0x184d2204UL) {
        return l4_corrupt(err, (w->at == 0)
                                   ? "no lz4 mark"
                                   : "trailing bytes after the last lz4 frame");
    }
    if (!l4_take(w, 6, err)) {
        return CF_FALSE;
    }
    flags = h[4];
    code  = ((unsigned)h[5] >> 4) & 7u;
    if ((flags & 0xc0u) != 0x40u || code < 4u) {
        return l4_corrupt(err, "an lz4 frame's header is of no known kind");
    }
    if ((flags & 1u) != 0) {
        return l4_corrupt(err,
                          "an lz4 frame needs a dictionary, and none can be given");
    }
    block = (size_t)1 << (8u + 2u * code);
    if (w->window != 0 && block > w->window) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "asks for blocks of %zu bytes; the bound is %zu", block,
                           w->window);
        cf_error_place(err, CF_REASON_UNPACK_BOMB, 0, 0);
        return CF_FALSE;
    }
    /* The content's size, if it is there, and the header's own check. */
    return (l4_take(w, ((flags & 8u) != 0) ? 9u : 1u, err) &&
            l4_blocks(w, block, ((flags & 16u) != 0) ? 4u : 0u, err) &&
            l4_take(w, ((flags & 4u) != 0) ? 4u : 0u, err))
               ? CF_TRUE
               : CF_FALSE;
}

/* One frame decoded into `room` bytes at `p`; `*over` when they are full
   before it ends. */
static cf_bool l4_decode(LZ4F_dctx* d, const unsigned char* in, size_t n,
                         unsigned char* p, size_t room, size_t* used, cf_bool* over,
                         cf_error* err) {
    LZ4F_decompressOptions_t how;
    size_t                   at = 0;
    size_t                   r  = 1;

    memset(&how, 0, sizeof how);
    how.stableDst = 1; /* what is made stays where it is: no window kept */
    *over         = CF_FALSE;
    while (r != 0) {
        size_t made = room - *used;
        size_t read = n - at;

        r = LZ4F_decompress(d, p + *used, &made, in + at, &read, &how);
        if (LZ4F_isError(r)) {
            const char* name = LZ4F_getErrorName(r);
            if (strcmp(name, "ERROR_allocation_failed") == 0) {
                return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for liblz4");
            }
            return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                                "liblz4 refuses the data: %s", name);
        }
        *used += made;
        at += read;
        if (r != 0 && made == 0 && read == 0) {
            *over = (*used == room) ? CF_TRUE : CF_FALSE;
            return *over ? CF_TRUE : l4_corrupt(err, "an lz4 frame is cut short");
        }
    }
    return CF_TRUE;
}

static cf_bool lz4_unpack(const cf_unpacker* self, const cf_unpack_options* o,
                          const unsigned char* in, size_t n, size_t limit, cf_arena* ar,
                          unsigned char** out, size_t* out_n, cf_error* err) {
    const int      version = LZ4_versionNumber();
    LZ4F_dctx*     d       = NULL;
    cf_bool        ok      = CF_TRUE;
    cf_bool        over    = CF_FALSE;
    l4_walk        w;
    unsigned char* p;
    size_t         room;

    (void)self;
    if (version < L4_LEAST) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                            "the lz4 in use is %d.%d.%d; ConfigForge needs 1.9.4 or "
                            "later",
                            version / 10000, version / 100 % 100, version % 100);
    }
    w.in     = in;
    w.n      = n;
    w.at     = 0;
    w.most   = 0;
    w.window = o->window;
    do {
        if (!l4_frame(&w, err)) {
            return CF_FALSE;
        }
    } while (w.at < n);
    /* One byte past the limit is enough to know that it is passed. */
    room = (w.most > limit) ? limit + 1u : w.most;
    p    = (unsigned char*)cf_arena_alloc(ar, (room == 0) ? 1u : room);
    if (p == NULL || LZ4F_isError(LZ4F_createDecompressionContext(&d, LZ4F_VERSION))) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for the output");
    }
    *out_n = 0;
    for (w.at = 0; ok && !over && w.at < n;) {
        const size_t  from = w.at;
        const cf_bool skip = l4_skippable(&w);

        ok = l4_frame(&w, err);
        if (ok && !skip) {
            ok = l4_decode(d, in + from, w.at - from, p, room, out_n, &over, err);
        }
    }
    (void)LZ4F_freeDecompressionContext(d);
    *out = p;
    return ok;
}

#else

static cf_bool lz4_unpack(const cf_unpacker* self, const cf_unpack_options* o,
                          const unsigned char* in, size_t n, size_t limit, cf_arena* ar,
                          unsigned char** out, size_t* out_n, cf_error* err) {
    (void)self;
    (void)o;
    (void)in;
    (void)n;
    (void)limit;
    (void)ar;
    (void)out;
    *out_n = 0u;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                        "this build has no lz4: it needs CF_WITH_LZ4");
}

#endif /* CF_WITH_LZ4 */

const cf_unpacker* cf_lz4_unpacker(void) {
    static const unsigned char magic[] = {0x04u, 0x22u, 0x4du, 0x18u};
    static const cf_unpacker method = {sizeof(cf_unpacker),
                                       "lz4",
                                       ".lz4",
                                       magic,
                                       sizeof magic,
                                       {sizeof(cf_unpack_options),
                                        CF_UNPACK_DEFAULT_MAX, CF_UNPACK_DEFAULT_RATIO,
                                        CF_UNPACK_DEFAULT_FLOOR, L4_BLOCK_MAX},
                                       lz4_unpack,
                                       NULL,
                                       NULL,
                                       NULL,
                                       NULL};

    return &method;
}

#endif /* CF_WITH_COMPRESS */
