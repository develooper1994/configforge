/*
 * unpack_test.h - what the tests of the built-in methods share: bytes that
 * unpack to a text, and bytes that are refused as damaged.
 */

#ifndef CONFIGFORGE_TESTS_UNPACK_TEST_H
#define CONFIGFORGE_TESTS_UNPACK_TEST_H

#include <configforge/cf_compress.h>

#include <stddef.h>
#include <string.h>

#include "cf_oom.h"
#include "cf_test.h"

/* The `n` bytes at `in` unpack to `want`. */
static void unpacks(const cf_unpacker* u, const unsigned char* in, size_t n,
                    const char* want, const char* what) {
    cf_error       err   = CF_ERROR_INIT;
    cf_arena*      ar    = cf_arena_new(NULL, 0);
    unsigned char* out   = NULL;
    size_t         out_n = 0;
    const cf_bool ok = (ar != NULL && cf_unpack(u, NULL, in, n, ar, &out, &out_n, &err))
                           ? CF_TRUE
                           : CF_FALSE;

    check(ok && out_n == strlen(want) && memcmp(out, want, out_n) == 0, what);
    if (!ok) {
        printf("  %s\n", err.message);
    }
    cf_arena_free(ar);
}

/* They are refused as damaged, in words that hold `says`. */
static void refuses(const cf_unpacker* u, const unsigned char* in, size_t n,
                    const char* says, const char* what) {
    cf_error       err   = CF_ERROR_INIT;
    cf_arena*      ar    = cf_arena_new(NULL, 0);
    unsigned char* out   = NULL;
    size_t         out_n = 0;

    check(ar != NULL && !cf_unpack(u, NULL, in, n, ar, &out, &out_n, &err) &&
              err.code == CF_E_SOURCE && err.reason == CF_REASON_UNPACK_CORRUPT,
          what);
    has(err.message, says, what);
    cf_arena_free(ar);
}

/* `n` bytes at `in` cut anywhere are refused as damaged. */
static void refuses_every_cut(const cf_unpacker* u, const unsigned char* in, size_t n,
                              const char* what) {
    size_t i;

    for (i = 0; i < n; ++i) {
        refuses(u, in, i, "is damaged", what);
    }
}

/* What a sweep unpacks: every allocation refused in turn. */
typedef struct unpack_case {
    const cf_unpacker*   u;
    const unsigned char* in;
    size_t               n;
} unpack_case;

static int try_unpack(void* ctx, const cf_allocator* a, cf_u64* digest, cf_error* err) {
    const unpack_case* c   = (const unpack_case*)ctx;
    cf_arena*          ar  = cf_arena_new(a, 64);
    unsigned char*     out = NULL;
    size_t             n   = 0;
    int                rc  = CF_OOM_FAILED;

    *digest = 0;
    if (ar == NULL) {
        cf_error_set(err, CF_E_MEMORY, NULL, NULL, "no room for an arena");
        return CF_OOM_FAILED;
    }
    if (cf_unpack(c->u, NULL, c->in, c->n, ar, &out, &n, err)) {
        *digest = (cf_u64)n;
        rc      = CF_OOM_DONE;
    }
    cf_arena_free(ar);
    return rc;
}

/* The method unpacks nothing in this build, and says which option it needs. */
static void not_built(const cf_unpacker* u, const unsigned char* in, size_t n,
                      const char* message) {
    cf_error       err   = CF_ERROR_INIT;
    cf_arena*      ar    = cf_arena_new(NULL, 0);
    unsigned char* out   = NULL;
    size_t         out_n = 0;

    check(ar != NULL && !cf_unpack(u, NULL, in, n, ar, &out, &out_n, &err) &&
              err.code == CF_E_CAPABILITY,
          "not in this build");
    check_text(err.message, message, "the option it needs, in the message");
    cf_arena_free(ar);
}

/* Names every helper, so a program that uses only some still compiles. */
static int unpack_test_done(void) {
    (void)unpacks;
    (void)refuses;
    (void)refuses_every_cut;
    (void)try_unpack;
    (void)not_built;
    (void)cf_oom_sweep;
    return cf_test_done();
}

#endif /* CONFIGFORGE_TESTS_UNPACK_TEST_H */
