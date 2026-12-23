/*
 * test_pack.c - the built-in packers (Y-20, D-201): what they write is read
 * back by the unpackers, is the same bytes on every run, and names neither a
 * file nor a time.
 */

#include <configforge/cf_compress.h>

#include <stdlib.h>
#include <string.h>

#include "cf_test.h"
#if CF_WITH_ZLIB || CF_WITH_ZSTD
#include "cf_oom.h"
#endif

typedef struct method {
    const cf_packer*   p;
    const cf_unpacker* u;
    int                last; /* its highest level */
} method;

/* Text that repeats and never quite does, and at last bytes that do not
   pack. */
static void fill(unsigned char* p, size_t n) {
    unsigned long x = 12345ul;
    size_t        i;

    for (i = 0; i < n; ++i) {
        x    = (x * 1103515245ul + 12345ul) & 0x7ffffffful;
        p[i] = (unsigned char)((i < n / 2u) ? 'a' + (int)((x >> 16) % 7u)
                                            : (int)((x >> 16) & 0xffu));
    }
}

#if CF_WITH_ZLIB || CF_WITH_ZSTD

static void test_round_trip(const method* m, const unsigned char* in) {
    static const size_t sizes[] = {0, 1, 4096, 3145728};
    cf_error            err     = CF_ERROR_INIT;
    size_t              i;

    for (i = 0; i < sizeof sizes / sizeof sizes[0]; ++i) {
        cf_arena*       ar   = cf_arena_new(NULL, 0);
        unsigned char*  a    = NULL;
        unsigned char*  b    = NULL;
        unsigned char*  back = NULL;
        size_t          na = 0, nb = 0, n = 0;
        cf_pack_options o;

        cf_pack_options_init(&o);
        check(ar != NULL && cf_pack(m->p, NULL, in, sizes[i], ar, &a, &na, &err),
              "packed");
        check(cf_unpack(m->u, NULL, a, na, ar, &back, &n, &err) && n == sizes[i] &&
                  (n == 0 || memcmp(back, in, n) == 0),
              "and read back, the same bytes");
        check(cf_pack(m->p, NULL, in, sizes[i], ar, &b, &nb, &err) && na == nb &&
                  a != NULL && memcmp(a, b, na) == 0,
              "twice the same output");
        o.level = m->p->defaults.level;
        check(cf_pack(m->p, &o, in, sizes[i], ar, &b, &nb, &err) && na == nb &&
                  a != NULL && memcmp(a, b, na) == 0,
              "the default level is the one its value names");
        for (o.level = 1; o.level <= m->last && sizes[i] <= 4096u; ++o.level) {
            check(cf_pack(m->p, &o, in, sizes[i], ar, &b, &nb, &err) &&
                      cf_unpack(m->u, NULL, b, nb, ar, &back, &n, &err) &&
                      n == sizes[i] && (n == 0 || memcmp(back, in, n) == 0),
                  "every level is read back");
        }
        o.level = m->last + 1;
        check(!cf_pack(m->p, &o, in, 1, ar, &b, &nb, &err) && err.code == CF_E_SOURCE,
              "a level past the last");
        has(err.message, "a level is 1 to", "in those words");
        o.level = 0;
        check(!cf_pack(m->p, &o, in, 1, ar, &b, &nb, &err), "and none below 1");
        cf_arena_free(ar);
    }
    check(sizes[3] > 3000000u, "the largest takes more than one buffer");
}

static int try_pack(void* ctx, const cf_allocator* a, cf_u64* digest, cf_error* err) {
    static unsigned char in[20000];
    cf_arena*            ar  = cf_arena_new(a, 64);
    unsigned char*       out = NULL;
    size_t               n   = 0;
    cf_bool              ok;

    fill(in, sizeof in);
    if (ar == NULL) {
        (void)cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for an arena");
        return CF_OOM_FAILED;
    }
    ok = cf_pack(((const method*)ctx)->p, NULL, in, sizeof in, ar, &out, &n, err);
    cf_arena_free(ar);
    *digest = ok ? (cf_u64)n : 0;
    return ok ? CF_OOM_DONE : CF_OOM_FAILED;
}

#endif

#if !CF_WITH_ZLIB || !CF_WITH_ZSTD
static void not_built(const cf_packer* p, const char* message) {
    cf_error       err = CF_ERROR_INIT;
    cf_arena*      ar  = cf_arena_new(NULL, 0);
    unsigned char* out = NULL;
    size_t         n   = 0;

    check(ar != NULL &&
              !cf_pack(p, NULL, (const unsigned char*)"x", 1, ar, &out, &n, &err) &&
              err.code == CF_E_CAPABILITY,
          "not in this build");
    check_text(err.message, message, "the option it needs, in the message");
    cf_arena_free(ar);
}
#endif

#if CF_WITH_ZLIB
/* The header's ten bytes, whole: no name, no time, no system. */
static void test_gzip_header(void) {
    static const unsigned char want[3][10] = {{0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 4, 0xff},
                                              {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 0xff},
                                              {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 2, 0xff}};
    static const int           level[3]    = {1, 6, 9};
    cf_error                   err         = CF_ERROR_INIT;
    cf_arena*                  ar          = cf_arena_new(NULL, 0);
    size_t                     i;

    for (i = 0; ar != NULL && i < 3; ++i) {
        unsigned char*  out = NULL;
        size_t          n   = 0;
        cf_pack_options o;

        cf_pack_options_init(&o);
        o.level = level[i];
        check(cf_pack(cf_gzip_packer(), &o, (const unsigned char*)"port = 1\n", 9, ar,
                      &out, &n, &err) &&
                  n > 18 && memcmp(out, want[i], 10) == 0,
              "a gzip header that says nothing of where or when");
    }
    cf_arena_free(ar);
}
#endif

#if CF_WITH_ZSTD
/* A window is a bound on the reader's memory: held to, it is read under it. */
static void test_zstd_window(const unsigned char* in) {
    cf_error          err = CF_ERROR_INIT;
    cf_arena*         ar  = cf_arena_new(NULL, 0);
    unsigned char*    out = NULL;
    unsigned char*    got = NULL;
    size_t            n = 0, m = 0;
    cf_pack_options   o;
    cf_unpack_options r;

    cf_pack_options_init(&o);
    cf_unpack_options_init(&r);
    r.window = 65536u;
    check(ar != NULL &&
              cf_pack(cf_zstd_packer(), &o, in, 3000000, ar, &out, &n, &err) &&
              !cf_unpack(cf_zstd_unpacker(), &r, out, n, ar, &got, &m, &err),
          "a frame's window past the reader's");
    o.window = 100000u; /* 64 KiB is the largest power of two in it */
    check(ar != NULL &&
              cf_pack(cf_zstd_packer(), &o, in, 3000000, ar, &out, &n, &err) &&
              cf_unpack(cf_zstd_unpacker(), &r, out, n, ar, &got, &m, &err) &&
              m == 3000000u,
          "and one packed for it");
    for (o.window = 1; o.window <= 2u; ++o.window) {
        check(ar != NULL &&
                  !cf_pack(cf_zstd_packer(), &o, in, 10, ar, &out, &n, &err) &&
                  err.code == CF_E_SOURCE,
              "a window zstd does not have");
    }
    cf_arena_free(ar);
}
#endif

int main(void) {
    unsigned char* in = (unsigned char*)malloc(3145728);

    if (in == NULL) {
        check(0, "the input");
        return cf_test_done();
    }
    fill(in, 3145728);
    check_text(cf_gzip_packer()->name, "gzip", "the packers' names");
    check_text(cf_zstd_packer()->name, "zstd", "are the unpackers'");
#if CF_WITH_ZLIB
    {
        method m;

        m.p    = cf_gzip_packer();
        m.u    = cf_gzip_unpacker();
        m.last = 9;
        test_round_trip(&m, in);
        test_gzip_header();
        (void)cf_oom_sweep("cf_pack, gzip", try_pack, &m);
    }
#else
    not_built(cf_gzip_packer(),
              "'gzip' cannot pack: this build writes no gzip: it needs CF_WITH_ZLIB");
#endif
#if CF_WITH_ZSTD
    {
        method m;

        m.p    = cf_zstd_packer();
        m.u    = cf_zstd_unpacker();
        m.last = 19;
        test_round_trip(&m, in);
        test_zstd_window(in);
        (void)cf_oom_sweep("cf_pack, zstd", try_pack, &m);
    }
#else
    not_built(cf_zstd_packer(),
              "'zstd' cannot pack: this build has no zstd: it needs CF_WITH_ZSTD");
#endif
    free(in);
    return cf_test_done();
}
