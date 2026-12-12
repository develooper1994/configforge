/*
 * yamldiff's verdict on a scan side's copy, held without the readers:
 * agreement shows no difference, an uncovered side shows one, a covered
 * side shows none, and a copy too large to compare shows one, so that a
 * scan side never waives a difference it could not check.
 */
#include "yamldiff_verdict.h"

#include <stdio.h>

static int g_failed = 0;

static void expect(const char* what, int got, int want) {
    if (got != want) {
        fprintf(stderr, "yamldiff verdict: %s: %d, expected %d\n", what, got, want);
        g_failed = 1;
    }
}

int main(void) {
    expect("agree", yd_uncovered(YD_AGREE, 0), 0);
    expect("events, uncovered", yd_uncovered(YD_EVENTS, 0), 1);
    expect("events, covered", yd_uncovered(YD_EVENTS, 1), 0);
    expect("lib-refuses, uncovered", yd_uncovered(YD_LIB_REFUSES, 0), 1);
    expect("bi-refuses, covered", yd_uncovered(YD_BI_REFUSES, 1), 0);
    expect("not comparable", yd_uncovered(YD_NOT_COMPARABLE, 0), 1);
    expect("not comparable, covered ignored", yd_uncovered(YD_NOT_COMPARABLE, 1), 1);
    return g_failed;
}
