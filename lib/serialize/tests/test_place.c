/*
 * test_place.c - "<name>, byte <n>" (window_internal.h), which is counted on from the
 * place before it: the text is what sprintf gives, whatever the step to it was.
 */

#include "configforge/cf_build_options.h"

#include "cf_test.h"

#include <stdio.h>
#include <string.h>

#include "../src/window.c"

static cfi_place place;

/* 1 when the place of `off` is another text. */
static unsigned wrong(const char* name, size_t off) {
    char          want[96];
    const cf_loc* at = cfi_place_at(&place, name, off);

    (void)sprintf(want, "%s, byte %lu", name, (unsigned long)off);
    return (strcmp(want, at->file) != 0) ? 1u : 0u;
}

/* Every step up to 100,000, and with every step the four digits above it. */
static void test_steps(void) {
    unsigned bad = 0u;
    size_t   step;

    for (step = 0u; step < 100000u; ++step) {
        cfi_place_none(&place, NULL, "x");
        bad += wrong("f", 100000000u);
        bad += wrong("f", 100000000u + step);
        bad += wrong("f", 100000000u + step + (step * 997u));
    }
    check(bad == 0u, "every step");
}

/* A value may stand before the one that was read last, and far behind it. */
static void test_ways(void) {
    static const size_t off[] = {0u,          9u,         10u,        99u,
                                 7u,          100000000u, 99999999u,  100000001u,
                                 5u,          299999999u, 300000000u, 199999999u,
                                 250000000u,  249999999u, 1u,         4294967295u,
                                 4294967294u, 99999999u,  12345678u,  12345677u};
    unsigned            bad   = 0u;
    size_t              i, k;

    for (i = 0; i < sizeof off / sizeof off[0]; ++i) {
        for (k = 0; k < sizeof off / sizeof off[0]; ++k) {
            cfi_place_none(&place, NULL, "x");
            bad += wrong("name", off[i]);
            bad += wrong("name", off[k]);
            bad += wrong("name", off[k] - ((off[k] != 0u) ? 1u : 0u));
        }
    }
    check(bad == 0u, "back and far");
}

int main(void) {
    test_steps();
    test_ways();
    return cf_test_done();
}
