/*
 * test_zstd_version.c - a libzstd older than the one compiled against, as a
 * shared library may be (Y-17, D-199): the method is built here with another
 * answer to what version it runs with.
 */

#define ZSTD_versionNumber zstd_version_faked
#include "../src/zstd.c" /* NOLINT(bugprone-suspicious-include) */

#include "cf_test.h"

#if CF_WITH_COMPRESS && CF_WITH_ZSTD

static unsigned g_version;

unsigned zstd_version_faked(void) {
    return g_version;
}

static cf_bool with_version(unsigned version, cf_error* err) {
    /* "port = 8080\n" */
    static const unsigned char good[] = {
        0x28, 0xb5, 0x2f, 0xfd, 0x24, 0x0c, 0x61, 0x00, 0x00, 0x70, 0x6f, 0x72, 0x74,
        0x20, 0x3d, 0x20, 0x38, 0x30, 0x38, 0x30, 0x0a, 0xec, 0x6b, 0x57, 0xd6};
    cf_arena*      ar    = cf_arena_new(NULL, 0);
    unsigned char* out   = NULL;
    size_t         out_n = 0;
    cf_bool        ok;

    g_version = version;
    ok = (ar != NULL &&
          cf_unpack(cf_zstd_unpacker(), NULL, good, sizeof good, ar, &out, &out_n, err))
             ? CF_TRUE
             : CF_FALSE;
    cf_arena_free(ar);
    return ok;
}

int main(void) {
    cf_error err = CF_ERROR_INIT;

    check(with_version(10500u, &err), "zstd: 1.5.0");
    check(!with_version(10410u, &err) && err.code == CF_E_CAPABILITY,
          "zstd: 1.4.10 is refused");
    check_text(err.message,
               "'zstd' cannot unpack: the zstd in use is 1.4.10; ConfigForge needs "
               "1.5.0 or later",
               "zstd: both versions in the message");
    return cf_test_done();
}

#else

int main(void) {
    return cf_test_done();
}

#endif
