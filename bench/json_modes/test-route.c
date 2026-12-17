#include "route.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned checks;
static void     expect(enum want want, unsigned caps, int owned, size_t bytes,
                       size_t budget, enum route mode, enum why why) {
    route_choice c = choose_route(want, caps, owned, bytes, budget);
    ++checks;
    if (c.mode != mode || c.reason != why) {
        fprintf(stderr, "check %u: route %d reason %d\n", checks, (int)c.mode,
                (int)c.reason);
        exit(1);
    }
}
int main(void) {
    unsigned f;
    for (f = 0; f < 16; ++f) {
        int events = (f & HAVE_EVENTS) != 0, tree = (f & HAVE_TREE) != 0;
        int select = (f & HAVE_SELECT) != 0, index = (f & HAVE_INDEX) != 0;
        expect(AUTO_EVENTS, f, 0, 100, 10, events ? ROUTE_SAX : ROUTE_NO,
               events ? EXACT_EVENTS : MISSING_BACKEND);
        expect(AUTO_SETTINGS, f, 1, 800, 1000, events ? ROUTE_SAX : ROUTE_NO,
               events ? EXACT_EVENTS : MISSING_BACKEND);
        expect(AUTO_TREE, f, 1, 0, 0, tree ? ROUTE_DOM : ROUTE_NO,
               tree ? EXACT_TREE : MISSING_BACKEND);
        expect(AUTO_FIELDS, f, 0, 100, 10,
               select   ? ROUTE_SELECT
               : events ? ROUTE_SAX
                        : ROUTE_NO,
               select   ? EXACT_FIELDS
               : events ? FIELD_EVENT_FALLBACK
                        : MISSING_BACKEND);
        expect(AUTO_RANGES, f, 1, 100, 100, index ? ROUTE_INDEX : ROUTE_NO,
               index ? EXACT_RANGES : MISSING_BACKEND);
        expect(AUTO_RANGES, f, 1, 101, 100, ROUTE_NO,
               index ? BUDGET_LIMIT : MISSING_BACKEND);
        expect(AUTO_RANGES, f, 0, 1, 100, ROUTE_NO,
               index ? NEED_OWNED_CAPTURE : MISSING_BACKEND);
    }
    printf("%u policy checks passed\n", checks);
    return 0;
}
