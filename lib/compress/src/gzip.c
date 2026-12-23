/*
 * gzip.c - gzip through zlib, read (Y-16, D-198) and written (Y-20, D-201), or
 * read by a decoder of our own (Y-21-m, D-202). RFC 1952's framing is read here,
 * never by zlib's own header parser: the fields are the untrusted part, and a raw
 * inflate needs none of them. zlib does the deflate bodies and the CRC-32, takes
 * its memory from the caller's arena, and is refused below 1.2.13
 * (CVE-2022-37434). With CF_WITH_INFLATE inflate.c does the bodies, and nothing
 * is written.
 *
 * With neither the method is still there, so a program links and detects a .gz
 * file by name, and unpacking says which option it needs.
 */

#include "configforge/cf_compress.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"

#include <stddef.h>
#include <string.h>

#if CF_WITH_COMPRESS

#if CF_WITH_ZLIB && CF_WITH_INFLATE
#error "CF_WITH_INFLATE and CF_WITH_ZLIB both provide gzip"
#endif

#if CF_WITH_ZLIB

#define ZLIB_CONST /* next_in points to const bytes */
#include <zlib.h>

#if defined(ZLIB_VERNUM) && ZLIB_VERNUM < 0x12d0
#error "CF_WITH_ZLIB needs zlib 1.2.13 or later"
#endif

#elif CF_WITH_INFLATE

#include "inflate.h"

#endif

#if CF_WITH_ZLIB || CF_WITH_INFLATE

#define GZ_SIZE_MAX ((size_t)-1)
/* The first buffer when the trailer does not say more. */
#define GZ_FIRST 4096u
/* The longest name or comment skipped. */
#define GZ_TEXT_MAX 4096u
/* Deflate makes at most 1032 bytes of one: a trailer that claims more
   lies, and is not believed for the first buffer. */
#define GZ_RATIO 1032u

/* A member's flags (RFC 1952, 2.3.1). */
#define GZ_FHCRC 0x02u
#define GZ_FEXTRA 0x04u
#define GZ_FNAME 0x08u
#define GZ_FCOMMENT 0x10u
#define GZ_RESERVED 0xe0u

/* One unpacking: the input and how far it is read, the output and its room. */
typedef struct gz_run {
    const unsigned char* in;
    size_t               n;
    size_t               at;
    cf_arena*            ar;
    unsigned char*       out;
    size_t               used;
    size_t               room;
    size_t               most; /* one byte past the limit: enough to refuse */
#if CF_WITH_ZLIB
    z_stream zs;
#else
    void*   work;      /* what cfi_inflate needs beside the output */
    cf_bool no_memory; /* why `more` gave no room */
#endif
} gz_run;

static cf_bool gz_corrupt(cf_error* err, const char* what) {
    return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "%s", what);
}

static cf_bool no_room(cf_error* err) {
    return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for the output");
}

static unsigned long le32(const unsigned char* p) {
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
           ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

/* A NUL-ended field of the header, skipped. */
static cf_bool skip_text(gz_run* g, cf_error* err) {
    const size_t         left = g->n - g->at;
    const size_t         look = (left > GZ_TEXT_MAX + 1u) ? GZ_TEXT_MAX + 1u : left;
    const unsigned char* end =
        (look == 0) ? NULL : (const unsigned char*)memchr(g->in + g->at, 0, look);

    if (end == NULL) {
        return gz_corrupt(err,
                          (left > GZ_TEXT_MAX)
                              ? "a gzip header's name or comment is over 4096 bytes"
                              : "a gzip header is cut short");
    }
    g->at = (size_t)(end - g->in) + 1u;
    return CF_TRUE;
}

/* A member's header, read up to its deflate body. */
static cf_bool member_header(gz_run* g, cf_error* err) {
    const unsigned char* h = g->in + g->at;
    unsigned             flags;

    if (g->n - g->at < 10u) {
        return gz_corrupt(err, "a gzip header is cut short");
    }
    if (h[0] != 0x1fu || h[1] != 0x8bu) {
        return gz_corrupt(err, "no gzip mark");
    }
    if (h[2] != 8u) {
        return gz_corrupt(err, "a gzip member's method is not deflate");
    }
    flags = h[3];
    if ((flags & GZ_RESERVED) != 0) {
        return gz_corrupt(err, "a gzip header sets a reserved flag");
    }
    g->at += 10u; /* the time, the level and the system tell nothing here */
    if ((flags & GZ_FEXTRA) != 0) {
        size_t len;
        if (g->n - g->at < 2u) {
            return gz_corrupt(err, "a gzip header is cut short");
        }
        len = (size_t)g->in[g->at] | ((size_t)g->in[g->at + 1u] << 8);
        g->at += 2u;
        if (g->n - g->at < len) {
            return gz_corrupt(err, "a gzip header is cut short");
        }
        g->at += len;
    }
    if ((flags & GZ_FNAME) != 0 && !skip_text(g, err)) {
        return CF_FALSE;
    }
    if ((flags & GZ_FCOMMENT) != 0 && !skip_text(g, err)) {
        return CF_FALSE;
    }
    if ((flags & GZ_FHCRC) != 0) {
        if (g->n - g->at < 2u) {
            return gz_corrupt(err, "a gzip header is cut short");
        }
        g->at += 2u;
    }
    return CF_TRUE;
}

/* The first buffer: what the last member's trailer says it holds, when the
   input could hold it, so that a sound file is unpacked without a copy. */
static size_t first_room(const gz_run* g) {
    size_t room = GZ_FIRST;

    if (g->n >= 18u) {
        const unsigned long says = le32(g->in + g->n - 4u);
        if (says / GZ_RATIO <= g->n && says < GZ_SIZE_MAX && says + 1u > room) {
            room = (size_t)says + 1u;
        }
    }
    return (room > g->most) ? g->most : room;
}

/* More room, doubled up to the most the caller allows. */
static cf_bool grow(gz_run* g, cf_error* err) {
    size_t         want = (g->room > g->most / 2u) ? g->most : g->room * 2u;
    unsigned char* p;

    if (g->out == NULL) {
        want = first_room(g);
    }
    p = (unsigned char*)cf_arena_alloc(g->ar, want);
    if (p == NULL) {
        return no_room(err);
    }
    if (g->out != NULL && g->used != 0) {
        memcpy(p, g->out, g->used);
    }
    g->out  = p;
    g->room = want;
    return CF_TRUE;
}

#if CF_WITH_ZLIB

/* What one call gives zlib, whose counts are an unsigned int. */
#define GZ_CHUNK ((size_t)1 << 30)

/* zlib's memory is the arena's, freed with it. */
static voidpf gz_alloc(voidpf ctx, uInt items, uInt size) {
    if (size != 0 && items > GZ_SIZE_MAX / size) {
        return Z_NULL;
    }
    return cf_arena_alloc((cf_arena*)ctx, (size_t)items * size);
}

static void gz_free(voidpf ctx, voidpf p) {
    (void)ctx;
    (void)p;
}

/* Is a zlib version text 1.2.13 or later? zlib-ng's compatible build says
   "1.3.1.zlib-ng" and is read the same way. */
static cf_bool version_ok(const char* v) {
    static const unsigned long least[3] = {1, 2, 13};
    int                        i;

    for (i = 0; i < 3; ++i) {
        unsigned long part = 0;
        while (*v >= '0' && *v <= '9' && part < 100000ul) {
            part = part * 10u + (unsigned long)(*v - '0');
            ++v;
        }
        if (part != least[i]) {
            return part > least[i] ? CF_TRUE : CF_FALSE;
        }
        if (*v == '.') {
            ++v;
        }
    }
    return CF_TRUE;
}

/* A deflate body inflated after what is there. The output may stop one byte
   past the limit: the caller sees it and refuses. */
static cf_bool member_body(gz_run* g, cf_bool* over, cf_error* err) {
    int rc = Z_OK;

    *over = CF_FALSE;
    while (rc != Z_STREAM_END) {
        size_t give = g->n - g->at;
        size_t take;

        if (g->used == g->room) {
            if (g->room == g->most) {
                *over = CF_TRUE;
                return CF_TRUE;
            }
            if (!grow(g, err)) {
                return CF_FALSE;
            }
        }
        take            = g->room - g->used;
        give            = (give > GZ_CHUNK) ? GZ_CHUNK : give;
        take            = (take > GZ_CHUNK) ? GZ_CHUNK : take;
        g->zs.next_in   = g->in + g->at;
        g->zs.avail_in  = (uInt)give;
        g->zs.next_out  = g->out + g->used;
        g->zs.avail_out = (uInt)take;
        rc              = inflate(&g->zs, Z_NO_FLUSH);
        g->at += give - g->zs.avail_in;
        g->used += take - g->zs.avail_out;
        if (rc == Z_MEM_ERROR) {
            return no_room(err);
        }
        if (rc == Z_BUF_ERROR || (rc == Z_OK && g->at == g->n && g->used < g->room)) {
            return gz_corrupt(err, "the compressed data is cut short");
        }
        if (rc != Z_OK && rc != Z_STREAM_END) {
            return gz_corrupt(err, "the compressed data is not deflate");
        }
    }
    return CF_TRUE;
}

static unsigned long gz_crc(const unsigned char* p, size_t n) {
    unsigned long crc = crc32(0ul, Z_NULL, 0);

    while (n != 0) {
        const size_t len = (n > GZ_CHUNK) ? GZ_CHUNK : n;
        crc              = crc32(crc, p, (uInt)len);
        p += len;
        n -= len;
    }
    return crc;
}

/* `data` of a copy of the method may hold a version text, which is checked in
   place of zlib's own: how the tests reach the refusal. */
static cf_bool body_begin(gz_run* g, const cf_unpacker* self, cf_error* err) {
    const char* version =
        (self->data != NULL) ? (const char*)self->data : zlibVersion();

    if (!version_ok(version)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                            "the zlib in use is %s; ConfigForge needs 1.2.13 or later",
                            version);
    }
    g->zs.zalloc = gz_alloc;
    g->zs.zfree  = gz_free;
    g->zs.opaque = g->ar;
    return (inflateInit2(&g->zs, -MAX_WBITS) == Z_OK) ? CF_TRUE : no_room(err);
}

static cf_bool body_again(gz_run* g, cf_error* err) {
    return (inflateReset(&g->zs) == Z_OK)
               ? CF_TRUE
               : gz_corrupt(err, "zlib refused to start again");
}

static void body_end(gz_run* g) {
    (void)inflateEnd(&g->zs);
}

#else /* CF_WITH_INFLATE */

/* cfi_inflate's `more`: false at the limit, or with no memory left. */
static cf_bool gz_more(cfi_inflate_io* io) {
    gz_run*  g   = (gz_run*)io->ctx;
    cf_error err = CF_ERROR_INIT;

    if (g->room == g->most) {
        return CF_FALSE;
    }
    g->used = io->used;
    if (!grow(g, &err)) {
        g->no_memory = CF_TRUE;
        return CF_FALSE;
    }
    io->out  = g->out;
    io->room = g->room;
    return CF_TRUE;
}

/* A deflate body inflated after what is there. The output may stop one byte
   past the limit: the caller sees it and refuses. */
static cf_bool member_body(gz_run* g, cf_bool* over, cf_error* err) {
    cfi_inflate_io io;
    cfi_inflated   got;

    *over = CF_FALSE;
    if (g->work == NULL) {
        g->work = cf_arena_alloc(g->ar, cfi_inflate_work());
        if (g->work == NULL) {
            return no_room(err);
        }
    }
    io.in   = g->in;
    io.n    = g->n;
    io.at   = g->at;
    io.out  = g->out;
    io.used = g->used;
    io.room = g->room;
    io.more = gz_more;
    io.ctx  = g;
    got     = cfi_inflate(&io, g->work);
    g->at   = io.at;
    g->used = io.used;
    if (got == CFI_INFLATE_FULL && !g->no_memory) {
        *over = CF_TRUE;
        return CF_TRUE;
    }
    if (got == CFI_INFLATE_FULL) {
        return no_room(err);
    }
    if (got == CFI_INFLATE_SHORT) {
        return gz_corrupt(err, "the compressed data is cut short");
    }
    if (got == CFI_INFLATE_BAD) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                            "the compressed data is not deflate (in block %u)",
                            io.block);
    }
    return CF_TRUE;
}

/* CRC-32 four bits at a time: 64 bytes of table. */
static unsigned long gz_crc(const unsigned char* p, size_t n) {
    static const cf_u32 table[16] = {
        0x00000000u, 0x1db71064u, 0x3b6e20c8u, 0x26d930acu, 0x76dc4190u, 0x6b6b51f4u,
        0x4db26158u, 0x5005713cu, 0xedb88320u, 0xf00f9344u, 0xd6d6a3e8u, 0xcb61b38cu,
        0x9b64c2b0u, 0x86d3d2d4u, 0xa00ae278u, 0xbdbdf21cu};
    cf_u32 crc = 0xffffffffu;

    while (n-- != 0) {
        crc ^= *p++;
        crc = (crc >> 4) ^ table[crc & 15u];
        crc = (crc >> 4) ^ table[crc & 15u];
    }
    return (unsigned long)(crc ^ 0xffffffffu);
}

static cf_bool body_begin(gz_run* g, const cf_unpacker* self, cf_error* err) {
    (void)g;
    (void)self;
    (void)err;
    return CF_TRUE;
}

static cf_bool body_again(gz_run* g, cf_error* err) {
    (void)g;
    (void)err;
    return CF_TRUE;
}

static void body_end(gz_run* g) {
    (void)g;
}

#endif

/* A member's trailer: its CRC-32 and its length, against what was made. */
static cf_bool member_trailer(gz_run* g, size_t from, cf_error* err) {
    const unsigned char* t    = g->in + g->at;
    const size_t         made = g->used - from;

    if (g->n - g->at < 8u) {
        return gz_corrupt(err, "a gzip trailer is cut short");
    }
    if (gz_crc(g->out + from, made) != le32(t)) {
        return gz_corrupt(err, "a gzip member's CRC-32 does not match its data");
    }
    if (((unsigned long)made & 0xfffffffful) != le32(t + 4)) {
        return gz_corrupt(err, "a gzip member's length does not match its data");
    }
    g->at += 8u;
    return CF_TRUE;
}

/* Every member, one after another, into one output. */
static cf_bool members(gz_run* g, cf_error* err) {
    do {
        const size_t from = g->used;
        cf_bool      over;

        if (!member_header(g, err) || !member_body(g, &over, err)) {
            return CF_FALSE;
        }
        if (over) {
            return CF_TRUE;
        }
        if (!member_trailer(g, from, err)) {
            return CF_FALSE;
        }
        if (g->at < g->n && (g->n - g->at < 2u || g->in[g->at] != 0x1fu ||
                             g->in[g->at + 1u] != 0x8bu)) {
            return gz_corrupt(err, "trailing bytes after the last gzip member");
        }
        if (!body_again(g, err)) {
            return CF_FALSE;
        }
    } while (g->at < g->n);
    return CF_TRUE;
}

static cf_bool gzip_unpack(const cf_unpacker* self, const cf_unpack_options* o,
                           const unsigned char* in, size_t n, size_t limit,
                           cf_arena* ar, unsigned char** out, size_t* out_n,
                           cf_error* err) {
    gz_run  g;
    cf_bool ok;

    (void)o; /* the window is deflate's: 32 KB at most */
    memset(&g, 0, sizeof g);
    g.in   = in;
    g.n    = n;
    g.ar   = ar;
    g.most = (limit == GZ_SIZE_MAX) ? limit : limit + 1u;
    if (!body_begin(&g, self, err)) {
        return CF_FALSE;
    }
    ok = (grow(&g, err) && members(&g, err)) ? CF_TRUE : CF_FALSE;
    body_end(&g);
    if (ok) {
        *out   = g.out;
        *out_n = g.used;
    }
    return ok;
}

#if CF_WITH_ZLIB

static void gz_put(gz_run* g, unsigned long v, unsigned bytes) {
    while (bytes-- != 0) {
        g->out[g->used++] = (unsigned char)(v & 0xffu);
        v >>= 8;
    }
}

/* The input deflated after the header, with room for the trailer. */
static cf_bool gz_deflate(gz_run* g, unsigned long* crc, cf_error* err) {
    int rc = Z_OK;

    *crc = crc32(0ul, Z_NULL, 0);
    while (rc != Z_STREAM_END) {
        size_t give = g->n - g->at;
        size_t take;

        if (g->room - g->used <= 8u && !grow(g, err)) {
            return CF_FALSE;
        }
        take            = g->room - g->used - 8u;
        give            = (give > GZ_CHUNK) ? GZ_CHUNK : give;
        take            = (take > GZ_CHUNK) ? GZ_CHUNK : take;
        g->zs.next_in   = (give != 0) ? g->in + g->at : Z_NULL;
        g->zs.avail_in  = (uInt)give;
        g->zs.next_out  = g->out + g->used;
        g->zs.avail_out = (uInt)take;
        rc = deflate(&g->zs, (give == g->n - g->at) ? Z_FINISH : Z_NO_FLUSH);
        give -= g->zs.avail_in;
        if (give != 0) {
            *crc = crc32(*crc, g->in + g->at, (uInt)give);
        }
        g->at += give;
        g->used += take - g->zs.avail_out;
        if (rc != Z_OK && rc != Z_STREAM_END && rc != Z_BUF_ERROR) {
            return gz_corrupt(err, "zlib refused to go on");
        }
    }
    return CF_TRUE;
}

static cf_bool gzip_pack(const cf_packer* self, const cf_pack_options* o,
                         const unsigned char* in, size_t n, cf_arena* ar,
                         unsigned char** out, size_t* out_n, cf_error* err) {
    unsigned long crc;
    gz_run        g;
    cf_bool       ok;

    (void)self;
    if (o->level < 1 || o->level > 9) {
        return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "a level is 1 to 9, not %d",
                            o->level);
    }
    memset(&g, 0, sizeof g);
    g.in        = in;
    g.n         = n;
    g.ar        = ar;
    g.most      = GZ_SIZE_MAX;
    g.zs.zalloc = gz_alloc;
    g.zs.zfree  = gz_free;
    g.zs.opaque = ar;
    /* The first buffer: half the input is more than most texts pack to. */
    g.room = GZ_FIRST + n / 2u;
    g.out  = (unsigned char*)cf_arena_alloc(ar, g.room);
    if (g.out == NULL || deflateInit2(&g.zs, o->level, Z_DEFLATED, -MAX_WBITS, 8,
                                      Z_DEFAULT_STRATEGY) != Z_OK) {
        return no_room(err);
    }
    gz_put(&g, 0x00088b1ful, 4); /* the mark, deflate, no flags */
    gz_put(&g, 0ul, 4);          /* no time */
    gz_put(&g, (o->level == 9) ? 2ul : (o->level == 1) ? 4ul : 0ul, 1);
    gz_put(&g, 0xfful, 1); /* no system named */
    ok = gz_deflate(&g, &crc, err);
    (void)deflateEnd(&g.zs);
    if (ok) {
        gz_put(&g, crc, 4);
        gz_put(&g, (unsigned long)n & 0xfffffffful, 4);
        *out   = g.out;
        *out_n = g.used;
    }
    return ok;
}

#endif /* CF_WITH_ZLIB */

#else

static cf_bool gzip_unpack(const cf_unpacker* self, const cf_unpack_options* o,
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
                        "this build has no gzip: it needs CF_WITH_ZLIB or "
                        "CF_WITH_INFLATE");
}

#endif /* CF_WITH_ZLIB || CF_WITH_INFLATE */

#if !CF_WITH_ZLIB

static cf_bool gzip_pack(const cf_packer* self, const cf_pack_options* o,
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
                        "this build writes no gzip: it needs CF_WITH_ZLIB");
}

#endif /* !CF_WITH_ZLIB */

const cf_unpacker* cf_gzip_unpacker(void) {
    static const unsigned char magic[] = {0x1fu, 0x8bu, 0x08u};
    static const cf_unpacker method = {sizeof(cf_unpacker),
                                       "gzip",
                                       ".gz",
                                       magic,
                                       sizeof magic,
                                       {sizeof(cf_unpack_options),
                                        CF_UNPACK_DEFAULT_MAX, CF_UNPACK_DEFAULT_RATIO,
                                        CF_UNPACK_DEFAULT_FLOOR, 0},
                                       gzip_unpack,
                                       NULL,
                                       NULL,
                                       NULL,
                                       NULL};

    return &method;
}

const cf_packer* cf_gzip_packer(void) {
    static const cf_packer method = {sizeof(cf_packer),
                                     "gzip",
                                     ".gz",
                                     {sizeof(cf_pack_options), 6, 0, 0},
                                     gzip_pack,
                                     NULL,
                                     NULL,
                                     NULL,
                                     NULL,
                                     NULL};

    return &method;
}

#endif /* CF_WITH_COMPRESS */
