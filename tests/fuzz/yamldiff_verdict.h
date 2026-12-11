/*
 * yamldiff's sides and its verdict on one comparison, apart from the
 * readers, so that a test can hold the verdict without running them.
 */
#ifndef CONFIGFORGE_YAMLDIFF_VERDICT_H
#define CONFIGFORGE_YAMLDIFF_VERDICT_H

/* The side of a difference, or what a comparison shows instead of one. */
enum {
    YD_NOT_COMPARABLE = -2, /* an output was too large to compare */
    YD_AGREE          = -1,
    YD_LIB_REFUSES,
    YD_BI_REFUSES,
    YD_EVENTS,
    YD_SIDES
};

/* Whether a comparison of the copy a scan side made still shows an
   uncovered difference. A copy that could not be compared shows one, so
   the scan side covers nothing on it: the waiver fails closed. `covered`
   is read only for a side. */
static int yd_uncovered(int side, int covered) {
    if (side == YD_NOT_COMPARABLE) {
        return 1;
    }
    return side >= 0 && !covered;
}

#endif
