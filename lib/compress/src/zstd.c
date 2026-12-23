/*
 * zstd.c - zstd frames through libzstd, read (Y-17, D-199) and written (Y-20,
 * D-201), with a dictionary where one is given (Y-23-m, D-204). The frames read are
 * walked here first (RFC 8878, 3.1): their windows are held to the bound, and how much
 * they can make is added up, so that the output is one buffer that libzstd decodes
 * straight into, with no window of its own and no copy.
 *
 * Only libzstd's whole-buffer call is used, and only functions its shared
 * library promises. The streaming decoder before 1.6.0 could show stale
 * memory (CVE-2026-124851).
 *
 * Without CF_WITH_ZSTD the method is still there, so a program links and
 * detects a .zst file by name, and unpacking says which option it needs.
 */

#include "configforge/cf_compress.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"

#include <stddef.h>

#if CF_WITH_COMPRESS

/* The window a stock zstd makes at level 19 and below: 8 MiB. */
#define ZS_WINDOW 8388608u

#if CF_WITH_ZSTD

#include <zstd.h>
#include <zstd_errors.h>

#if defined(ZSTD_VERSION_NUMBER) && ZSTD_VERSION_NUMBER < 10500
#error "CF_WITH_ZSTD needs zstd 1.5.0 or later"
#endif
#define ZS_LEAST 10500u

#define ZS_SIZE_MAX ((size_t)-1)
#define ZS_BLOCK_MAX 131072u

/* What a walk over the frames learns. */
typedef struct zs_walk {
    const unsigned char*      in;
    size_t                    n;
    size_t                    at;
    size_t                    most;   /* output bytes at most, saturated */
    size_t                    window; /* the bound on a window; 0: none */
    const cf_zstd_dictionary* dict;   /* or NULL */
    unsigned                  dict_id;
} zs_walk;

static cf_bool zs_corrupt(cf_error* err, const char* what) {
    return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "%s", what);
}

/* A little-endian number of `n` bytes, saturated where size_t is short. */
static size_t le(const unsigned char* p, size_t n) {
    size_t v = 0;

    while (n > 0) {
        --n;
        if (v > (ZS_SIZE_MAX >> 8)) {
            return ZS_SIZE_MAX;
        }
        v = (v << 8) | p[n];
    }
    return v;
}

static size_t add(size_t a, size_t b) {
    return (a > ZS_SIZE_MAX - b) ? ZS_SIZE_MAX : a + b;
}

/* A skippable frame: a mark, a length, and as many bytes of anyone's. */
static cf_bool is_skippable(const zs_walk* w) {
    const unsigned char* p = w->in + w->at;

    return (w->n - w->at >= 4u && (p[0] & 0xf0u) == 0x50u && p[1] == 0x2au &&
            p[2] == 0x4du && p[3] == 0x18u)
               ? CF_TRUE
               : CF_FALSE;
}

static cf_bool is_frame(const zs_walk* w) {
    const unsigned char* p = w->in + w->at;

    return (w->n - w->at >= 4u && p[0] == 0x28u && p[1] == 0xb5u && p[2] == 0x2fu &&
            p[3] == 0xfdu)
               ? CF_TRUE
               : CF_FALSE;
}

/* `n` bytes of the input taken, when it has them. */
static cf_bool take(zs_walk* w, size_t n, cf_error* err) {
    if (w->n - w->at < n) {
        return zs_corrupt(err, "a zstd frame is cut short");
    }
    w->at += n;
    return CF_TRUE;
}

/* A window's descriptor: a power of two from 1 KiB, and eighths of it. */
static size_t window_of(unsigned char b) {
    const unsigned log  = 10u + (b >> 3);
    size_t         base = ZS_SIZE_MAX;

    if (log < sizeof(size_t) * 8u) {
        base = (size_t)1 << log;
    }
    return add(base, (base >> 3) * (b & 7u));
}

/* The dictionary a frame names, 0 none, is the one given. */
static cf_bool dictionary_held(const zs_walk* w, unsigned id, cf_error* err) {
    if (id == 0 || (w->dict != NULL && id == w->dict_id)) {
        return CF_TRUE;
    }
    if (w->dict == NULL) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "it needs dictionary %u, and none is given", id);
    }
    return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "it needs dictionary %u, not %u",
                        id, w->dict_id);
}

/* A frame's header: its window held to the bound, `*says` the length it
   gives, or ZS_SIZE_MAX, `*sum` whether a checksum ends it. */
static cf_bool frame_header(zs_walk* w, size_t* says, cf_bool* sum, cf_error* err) {
    static const unsigned char dict_len[4] = {0, 1, 2, 4};
    static const unsigned char size_len[4] = {0, 2, 4, 8};
    unsigned                   d;
    size_t                     len;

    if (!take(w, 5, err)) {
        return CF_FALSE;
    }
    d    = w->in[w->at - 1u];
    *sum = ((d & 4u) != 0) ? CF_TRUE : CF_FALSE;
    if ((d & 8u) != 0) {
        return zs_corrupt(err, "a zstd frame sets a reserved bit");
    }
    if ((d & 0x20u) == 0) {
        size_t window;
        if (!take(w, 1, err)) {
            return CF_FALSE;
        }
        window = window_of(w->in[w->at - 1u]);
        if (w->window != 0 && window > w->window) {
            (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                               "asks for a window of %zu bytes; the bound is %zu",
                               window, w->window);
            cf_error_place(err, CF_REASON_UNPACK_BOMB, 0, 0);
            return CF_FALSE;
        }
    }
    len = dict_len[d & 3u];
    if (!take(w, len, err) ||
        !dictionary_held(w, (unsigned)le(w->in + w->at - len, len), err)) {
        return CF_FALSE;
    }
    /* One segment and no other size means one byte of it. */
    len = size_len[d >> 6];
    if (len == 0 && (d & 0x20u) != 0) {
        len = 1;
    }
    if (!take(w, len, err)) {
        return CF_FALSE;
    }
    *says = (len == 0) ? ZS_SIZE_MAX
                       : add(le(w->in + w->at - len, len), (len == 2u) ? 256u : 0u);
    return CF_TRUE;
}

/* A frame's blocks: `*made` the most they can make. */
static cf_bool frame_blocks(zs_walk* w, size_t* made, cf_error* err) {
    cf_bool last = CF_FALSE;

    *made = 0;
    while (!last) {
        size_t   head, size;
        unsigned kind;

        if (!take(w, 3, err)) {
            return CF_FALSE;
        }
        head = le(w->in + w->at - 3u, 3);
        last = ((head & 1u) != 0) ? CF_TRUE : CF_FALSE;
        kind = (unsigned)(head >> 1) & 3u;
        size = head >> 3;
        if (kind == 3u || size > ZS_BLOCK_MAX) {
            return zs_corrupt(err, "a zstd block is of no known kind or size");
        }
        *made = add(*made, (kind == 2u) ? ZS_BLOCK_MAX : size);
        /* One byte repeated is one byte here. */
        if (!take(w, (kind == 1u) ? 1u : size, err)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* One frame walked, of either kind. */
static cf_bool walk_frame(zs_walk* w, cf_error* err) {
    size_t  says = 0;
    size_t  made = 0;
    cf_bool sum  = CF_FALSE;

    if (is_skippable(w)) {
        return (take(w, 8, err) && take(w, le(w->in + w->at - 4u, 4), err)) ? CF_TRUE
                                                                            : CF_FALSE;
    }
    if (!is_frame(w)) {
        return zs_corrupt(err, (w->at == 0)
                                   ? "no zstd mark"
                                   : "trailing bytes after the last zstd frame");
    }
    if (!frame_header(w, &says, &sum, err) || !frame_blocks(w, &made, err) ||
        !take(w, sum ? 4u : 0u, err)) {
        return CF_FALSE;
    }
    /* A length that its blocks cannot make is refused when it is decoded. */
    w->most = add(w->most, (says < made) ? says : made);
    return CF_TRUE;
}

/* Every frame decoded, one after another, into `room` bytes at `p`. */
static cf_bool decode(ZSTD_DCtx* d, zs_walk* w, unsigned char* p, size_t room,
                      size_t limit, size_t* used, cf_error* err) {
    *used = 0;
    for (w->at = 0; w->at < w->n;) {
        const size_t  from = w->at;
        const cf_bool skip = is_skippable(w);
        size_t        r;

        if (!walk_frame(w, err)) {
            return CF_FALSE;
        }
        if (skip) {
            continue;
        }
        r = ZSTD_decompressDCtx(d, p + *used, room - *used, w->in + from, w->at - from);
        if (ZSTD_isError(r)) {
            if (ZSTD_getErrorCode(r) == ZSTD_error_dstSize_tooSmall && room > limit) {
                *used = room; /* over the bound: the caller refuses */
                return CF_TRUE;
            }
            return zs_corrupt(err, ZSTD_getErrorName(r));
        }
        *used += r;
    }
    return CF_TRUE;
}

/* The dictionary held to its bound, and its id: what `data` of a copy of the
   method points to. */
static cf_bool dictionary(zs_walk* w, const void* data, cf_error* err) {
    w->dict    = (const cf_zstd_dictionary*)data;
    w->dict_id = 0;
    if (w->dict == NULL) {
        return CF_TRUE;
    }
    if (w->dict->size < sizeof *w->dict ||
        (w->dict->bytes == NULL && w->dict->n != 0)) {
        return zs_corrupt(err, "the dictionary given is not a cf_zstd_dictionary");
    }
    if (w->dict->max_size != 0 && w->dict->n > w->dict->max_size) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "it is given a dictionary of %zu bytes; the bound is %zu",
                            w->dict->n, w->dict->max_size);
    }
    w->dict_id = ZSTD_getDictID_fromDict(w->dict->bytes, w->dict->n);
    return CF_TRUE;
}

/* A context, with the dictionary in it. */
static ZSTD_DCtx* context(const zs_walk* w, cf_error* err) {
    ZSTD_DCtx* d = ZSTD_createDCtx();
    size_t     r = 0;

    if (d != NULL && w->dict != NULL) {
        r = ZSTD_DCtx_loadDictionary(d, w->dict->bytes, w->dict->n);
    }
    if (d == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for the output");
    } else if (ZSTD_isError(r)) {
        /* libzstd calls a damaged one a want of memory. */
        (void)zs_corrupt(err, "the dictionary given cannot be loaded");
    } else {
        return d;
    }
    (void)ZSTD_freeDCtx(d);
    return NULL;
}

static cf_bool zstd_unpack(const cf_unpacker* self, const cf_unpack_options* o,
                           const unsigned char* in, size_t n, size_t limit,
                           cf_arena* ar, unsigned char** out, size_t* out_n,
                           cf_error* err) {
    const unsigned version = ZSTD_versionNumber();
    zs_walk        w;
    ZSTD_DCtx*     d;
    unsigned char* p;
    size_t         room;
    cf_bool        ok;

    if (version < ZS_LEAST) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                            "the zstd in use is %u.%u.%u; ConfigForge needs 1.5.0 or "
                            "later",
                            version / 10000u, version / 100u % 100u, version % 100u);
    }
    w.in     = in;
    w.n      = n;
    w.at     = 0;
    w.most   = 0;
    w.window = o->window;
    if (!dictionary(&w, self->data, err)) {
        return CF_FALSE;
    }
    if (n == 0) {
        return zs_corrupt(err, "no zstd mark");
    }
    while (w.at < n) {
        if (!walk_frame(&w, err)) {
            return CF_FALSE;
        }
    }
    /* One byte past the limit is enough to know that it is passed. */
    room = (w.most > limit) ? limit + 1u : w.most;
    p    = (unsigned char*)cf_arena_alloc(ar, (room == 0) ? 1u : room);
    if (p == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for the output");
    }
    d = context(&w, err);
    if (d == NULL) {
        return CF_FALSE;
    }
    ok = decode(d, &w, p, room, limit, out_n, err);
    (void)ZSTD_freeDCtx(d);
    *out = p;
    return ok;
}

/* The largest power of two that is at most `window`, as its exponent. Never 0,
   which zstd takes for a window of its own choice: 1 is refused, as every other
   window too small for it is. */
static int window_log(size_t window) {
    int log = 0;

    while (window > 1u) {
        window >>= 1;
        ++log;
    }
    return (log > 0) ? log : 1;
}

static cf_bool zstd_pack(const cf_packer* self, const cf_pack_options* o,
                         const unsigned char* in, size_t n, cf_arena* ar,
                         unsigned char** out, size_t* out_n, cf_error* err) {
    const size_t   room = ZSTD_compressBound(n);
    ZSTD_CCtx*     c;
    unsigned char* p;
    size_t         r;

    (void)self;
    if (o->level < 1 || o->level > 19) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "a level is 1 to 19, not %d",
                            o->level);
    }
    if (ZSTD_isError(room)) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "it is too long for zstd");
    }
    p = (unsigned char*)cf_arena_alloc(ar, room);
    c = (p != NULL) ? ZSTD_createCCtx() : NULL;
    if (c == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for the output");
    }
    /* The content's size is written, and no thread started, by default. */
    r = ZSTD_CCtx_setParameter(c, ZSTD_c_compressionLevel, o->level);
    if (!ZSTD_isError(r)) {
        r = ZSTD_CCtx_setParameter(c, ZSTD_c_checksumFlag, 1);
    }
    if (!ZSTD_isError(r) && o->window != 0) {
        r = ZSTD_CCtx_setParameter(c, ZSTD_c_windowLog, window_log(o->window));
    }
    if (!ZSTD_isError(r)) {
        r = ZSTD_compress2(c, p, room, in, n);
    }
    (void)ZSTD_freeCCtx(c);
    if (ZSTD_isError(r)) {
        if (ZSTD_getErrorCode(r) == ZSTD_error_memory_allocation) {
            return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for zstd");
        }
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "%s", ZSTD_getErrorName(r));
    }
    *out   = p;
    *out_n = r;
    return CF_TRUE;
}

#else

static cf_bool zstd_unpack(const cf_unpacker* self, const cf_unpack_options* o,
                           const unsigned char* in, size_t n, size_t limit,
                           cf_arena* ar, unsigned char** out, size_t* out_n,
                           cf_error* err) {
    (void)self;
    (void)o;
    (void)in;
    (void)n;
    (void)limit;
    (void)ar;
    (void)out;
    (void)out_n;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                        "this build has no zstd: it needs CF_WITH_ZSTD");
}

static cf_bool zstd_pack(const cf_packer* self, const cf_pack_options* o,
                         const unsigned char* in, size_t n, cf_arena* ar,
                         unsigned char** out, size_t* out_n, cf_error* err) {
    (void)self;
    (void)o;
    (void)in;
    (void)n;
    (void)ar;
    (void)out;
    (void)out_n;
    return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                        "this build has no zstd: it needs CF_WITH_ZSTD");
}

#endif /* CF_WITH_ZSTD */

const cf_unpacker* cf_zstd_unpacker(void) {
    static const unsigned char magic[] = {0x28u, 0xb5u, 0x2fu, 0xfdu};
    static const cf_unpacker method = {sizeof(cf_unpacker),
                                       "zstd",
                                       ".zst;.zstd",
                                       magic,
                                       sizeof magic,
                                       {sizeof(cf_unpack_options),
                                        CF_UNPACK_DEFAULT_MAX, CF_UNPACK_DEFAULT_RATIO,
                                        CF_UNPACK_DEFAULT_FLOOR, ZS_WINDOW},
                                       zstd_unpack,
                                       NULL,
                                       NULL,
                                       NULL,
                                       NULL};

    return &method;
}

const cf_packer* cf_zstd_packer(void) {
    static const cf_packer method = {sizeof(cf_packer),
                                     "zstd",
                                     ".zst;.zstd",
                                     {sizeof(cf_pack_options), 3, 0, 0},
                                     zstd_pack,
                                     NULL,
                                     NULL,
                                     NULL,
                                     NULL,
                                     NULL};

    return &method;
}

#endif /* CF_WITH_COMPRESS */
