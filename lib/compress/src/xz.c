/*
 * xz.c - .xz files through liblzma, read (Y-22-m, D-203). liblzma's own
 * decoder reads the streams, checks them and holds itself to a bound on its
 * memory; here is the loop around it. Its memory comes from the arena's
 * allocator and goes back when liblzma gives it back, zeroed: a bound on what
 * it holds at once says nothing of an arena, which would keep each stream's
 * dictionary beside the next.
 *
 * Without CF_WITH_LZMA the method is still there, so a program links and
 * detects a .xz file by name, and unpacking says which option it needs.
 */

#include "configforge/cf_compress.h"
#include "configforge/cf_alloc.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"

#include <stddef.h>

#if CF_WITH_COMPRESS

/* What `xz -6`, its default level, needs is 9 MiB; -7 needs 17. */
#define XZ_WINDOW 16777216u

#if CF_WITH_LZMA

#include <lzma.h>

#include <string.h>

#if defined(LZMA_VERSION) && LZMA_VERSION < 50020002
#error "CF_WITH_LZMA needs liblzma 5.2.0 or later"
#endif
#if defined(LZMA_VERSION) && LZMA_VERSION >= 50060000 && LZMA_VERSION < 50060020
#error "liblzma 5.6.0 and 5.6.1 are refused (CVE-2024-3094)"
#endif

/* Versions as liblzma counts them: 5.2.0, 5.6.0 and 5.6.2, stable or not. */
#define XZ_LEAST 50020002UL
#define XZ_BAD_FROM 50060000UL
#define XZ_BAD_TO 50060020UL

#define XZ_SIZE_MAX ((size_t)-1)
/* The first buffer: at least this, and four times the input. */
#define XZ_FIRST 4096u

typedef struct xz_run {
    lzma_stream    s;
    cf_arena*      ar;
    unsigned char* out;
    size_t         used;
    size_t         room;
    size_t         most; /* one byte past the limit: enough to refuse */
} xz_run;

/* Before each block of liblzma's, its size: a block goes back zeroed, as an
   arena's does. */
#define XZ_HEAD 16u

/* Through a pointer the compiler must read, so that zeroing what is about to
   be freed is not dropped. */
static void* (*const volatile xz_memset)(void*, int, size_t) = memset;

static void* xz_alloc(void* ctx, size_t items, size_t size) {
    const cf_allocator* a = (const cf_allocator*)ctx;
    unsigned char*      p;
    size_t              n;

    if (size != 0 && items > (XZ_SIZE_MAX - XZ_HEAD) / size) {
        return NULL;
    }
    n = items * size;
    p = (unsigned char*)a->alloc(a->ctx, n + XZ_HEAD);
    if (p == NULL) {
        return NULL;
    }
    memcpy(p, &n, sizeof n);
    return p + XZ_HEAD;
}

static void xz_free(void* ctx, void* p) {
    const cf_allocator* a = (const cf_allocator*)ctx;
    unsigned char*      block;
    size_t              n;

    if (p == NULL) {
        return;
    }
    block = (unsigned char*)p - XZ_HEAD;
    memcpy(&n, block, sizeof n);
    (void)xz_memset(block, 0, n + XZ_HEAD);
    a->release(a->ctx, block);
}

/* The liblzma in use, which a shared one can change after the build. */
static cf_bool xz_version_ok(cf_error* err) {
    const unsigned long v = (unsigned long)lzma_version_number();

    if (v >= XZ_BAD_FROM && v < XZ_BAD_TO) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                            "liblzma 5.6.0 and 5.6.1 are refused (CVE-2024-3094)");
    }
    if (v < XZ_LEAST) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                            "the liblzma in use is %u.%u.%u; ConfigForge needs "
                            "5.2.0 or later",
                            (unsigned)(v / 10000000UL),
                            (unsigned)(v / 10000UL % 1000UL),
                            (unsigned)(v / 10UL % 1000UL));
    }
    return CF_TRUE;
}

/* More room, doubled up to the most the caller allows. */
static cf_bool xz_grow(xz_run* x, size_t in_n, cf_error* err) {
    size_t         want = (x->room > x->most / 2u) ? x->most : x->room * 2u;
    unsigned char* p;

    if (x->out == NULL) {
        want = (in_n > (XZ_SIZE_MAX - XZ_FIRST) / 4u) ? x->most : in_n * 4u + XZ_FIRST;
        want = (want > x->most) ? x->most : want;
    }
    p = (unsigned char*)cf_arena_alloc(x->ar, want);
    if (p == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for the output");
    }
    if (x->used != 0) {
        memcpy(p, x->out, x->used);
    }
    x->out  = p;
    x->room = want;
    return CF_TRUE;
}

/* What liblzma refused, in words. */
static cf_bool xz_refuse(const xz_run* x, lzma_ret rc, size_t window, cf_error* err) {
    const char* what = "the xz data is damaged";

    if (rc == LZMA_MEM_ERROR) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for liblzma");
    }
    if (rc == LZMA_MEMLIMIT_ERROR) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, NULL,
                           "needs %zu KiB of memory; the bound is %zu",
                           (size_t)(lzma_memusage(&x->s) / 1024u), window / 1024u);
        cf_error_place(err, CF_REASON_UNPACK_BOMB, 0, 0);
        return CF_FALSE;
    }
    if (rc == LZMA_FORMAT_ERROR) {
        what = "no xz mark";
    } else if (rc == LZMA_OPTIONS_ERROR) {
        what = "the xz data asks for what this liblzma does not have";
    } else if (rc == LZMA_UNSUPPORTED_CHECK) {
        what = "the xz data's check is of no known kind";
    } else if (rc == LZMA_BUF_ERROR) {
        what = "the xz data is cut short";
    }
    return cf_error_set(err, CF_E_SOURCE, NULL, NULL, "%s", what);
}

/* Every stream, one after another, into one output. It may stop one byte past
   the limit: the caller sees it and refuses. */
static cf_bool xz_streams(xz_run* x, size_t in_n, size_t window, cf_error* err) {
    lzma_ret rc = LZMA_OK;

    while (rc != LZMA_STREAM_END) {
        size_t take;

        if (x->used == x->room) {
            if (x->room == x->most) {
                return CF_TRUE;
            }
            if (!xz_grow(x, in_n, err)) {
                return CF_FALSE;
            }
        }
        take           = x->room - x->used;
        x->s.next_out  = x->out + x->used;
        x->s.avail_out = take;
        rc             = lzma_code(&x->s, LZMA_FINISH);
        x->used += take - x->s.avail_out;
        if (rc != LZMA_OK && rc != LZMA_STREAM_END) {
            return xz_refuse(x, rc, window, err);
        }
    }
    return CF_TRUE;
}

static cf_bool xz_unpack(const cf_unpacker* self, const cf_unpack_options* o,
                         const unsigned char* in, size_t n, size_t limit, cf_arena* ar,
                         unsigned char** out, size_t* out_n, cf_error* err) {
    static const lzma_stream fresh = LZMA_STREAM_INIT;
    const cf_allocator*      a     = cf_arena_allocator(ar);
    cf_allocator             from;
    lzma_allocator           own;
    lzma_ret                 rc;
    xz_run                   x;
    cf_bool                  ok;

    (void)self;
    if (!xz_version_ok(err)) {
        return CF_FALSE;
    }
    if (a == NULL) {
        a = cf_default_allocator(); /* a fixed arena has none to lend */
    }
    if (a == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for liblzma");
    }
    from          = *a;
    own.alloc     = xz_alloc;
    own.free      = xz_free;
    own.opaque    = &from;
    x.s           = fresh;
    x.s.allocator = &own;
    x.s.next_in   = in;
    x.s.avail_in  = n;
    x.ar          = ar;
    x.out         = NULL;
    x.used        = 0;
    x.room        = 0;
    x.most        = (limit == XZ_SIZE_MAX) ? limit : limit + 1u;

    rc = lzma_stream_decoder(&x.s, (o->window == 0) ? UINT64_MAX : (uint64_t)o->window,
                             LZMA_CONCATENATED | LZMA_TELL_UNSUPPORTED_CHECK);
    ok = (rc == LZMA_OK) ? xz_streams(&x, n, o->window, err)
                         : xz_refuse(&x, rc, o->window, err);
    lzma_end(&x.s);
    *out   = x.out;
    *out_n = x.used;
    return ok;
}

#else

static cf_bool xz_unpack(const cf_unpacker* self, const cf_unpack_options* o,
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
                        "this build has no xz: it needs CF_WITH_LZMA");
}

#endif /* CF_WITH_LZMA */

const cf_unpacker* cf_xz_unpacker(void) {
    static const unsigned char magic[] = {0xfdu, 0x37u, 0x7au, 0x58u, 0x5au, 0x00u};
    static const cf_unpacker method = {sizeof(cf_unpacker),
                                       "xz",
                                       ".xz",
                                       magic,
                                       sizeof magic,
                                       {sizeof(cf_unpack_options),
                                        CF_UNPACK_DEFAULT_MAX, CF_UNPACK_DEFAULT_RATIO,
                                        CF_UNPACK_DEFAULT_FLOOR, XZ_WINDOW},
                                       xz_unpack,
                                       NULL,
                                       NULL,
                                       NULL,
                                       NULL};

    return &method;
}

#endif /* CF_WITH_COMPRESS */
