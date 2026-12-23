/*
 * test_xz_version.c - the liblzma that a shared library brings may not be the
 * one compiled against (Y-22-m, D-203): the method is built here with another
 * answer to what version it runs with.
 */

#define lzma_version_number lzma_version_faked
#include "../src/xz.c" /* NOLINT(bugprone-suspicious-include) */

#include "cf_test.h"

#if CF_WITH_COMPRESS && CF_WITH_LZMA

static uint32_t g_version;

uint32_t lzma_version_faked(void) {
    return g_version;
}

/* An empty document's stream. */
static cf_bool with_version(uint32_t version, cf_error* err) {
    static const unsigned char empty[] = {
        0xfd, 0x37, 0x7a, 0x58, 0x5a, 0x00, 0x00, 0x04, 0xe6, 0xd6, 0xb4,
        0x46, 0x00, 0x00, 0x00, 0x00, 0x1c, 0xdf, 0x44, 0x21, 0x1f, 0xb6,
        0xf3, 0x7d, 0x01, 0x00, 0x00, 0x00, 0x00, 0x04, 0x59, 0x5a};
    cf_arena*      ar    = cf_arena_new(NULL, 0);
    unsigned char* out   = NULL;
    size_t         out_n = 0;
    cf_bool        ok;

    g_version = version;
    ok = (ar != NULL &&
          cf_unpack(cf_xz_unpacker(), NULL, empty, sizeof empty, ar, &out, &out_n, err))
             ? CF_TRUE
             : CF_FALSE;
    cf_arena_free(ar);
    return ok;
}

int main(void) {
    static const uint32_t bad[] = {50060000u, 50060002u, 50060012u};
    cf_error              err   = CF_ERROR_INIT;
    size_t                i;

    check(with_version(50020002u, &err), "xz: 5.2.0");
    check(with_version(50040052u, &err), "xz: 5.4.5");
    check(with_version(50060022u, &err), "xz: 5.6.2");
    for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        check(!with_version(bad[i], &err) && err.code == CF_E_CAPABILITY,
              "xz: 5.6.0 and 5.6.1 are refused");
        check_text(err.message,
                   "'xz' cannot unpack: liblzma 5.6.0 and 5.6.1 are refused "
                   "(CVE-2024-3094)",
                   "xz: and why");
    }
    check(!with_version(50000082u, &err), "xz: 5.0.8 is refused");
    check_text(err.message,
               "'xz' cannot unpack: the liblzma in use is 5.0.8; ConfigForge needs "
               "5.2.0 or later",
               "xz: both versions in the message");
    return cf_test_done();
}

#else

int main(void) {
    return cf_test_done();
}

#endif
