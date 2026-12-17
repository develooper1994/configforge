#ifndef CF_AUTO_PILOT_ROUTE_H
#define CF_AUTO_PILOT_ROUTE_H

#include <stddef.h>

enum want { AUTO_SETTINGS, AUTO_EVENTS, AUTO_TREE, AUTO_FIELDS, AUTO_RANGES };
enum route { ROUTE_NO, ROUTE_SAX, ROUTE_DOM, ROUTE_SELECT, ROUTE_INDEX };
enum features { HAVE_EVENTS = 1, HAVE_TREE = 2, HAVE_SELECT = 4, HAVE_INDEX = 8 };
enum why {
    EXACT_EVENTS,
    EXACT_TREE,
    EXACT_FIELDS,
    EXACT_RANGES,
    FIELD_EVENT_FALLBACK,
    MISSING_BACKEND,
    NEED_OWNED_CAPTURE,
    BUDGET_LIMIT
};

typedef struct route_choice {
    enum route mode;
    enum why   reason;
} route_choice;

/* Pure policy: known API contract, capabilities and budget. No input bytes
   or content statistics enter this choice. Native live settings still run
   the flattener and policy layer; this only selects a decoding strategy. */
static route_choice choose_route(enum want want, unsigned have, int owned, size_t bytes,
                                 size_t budget) {
    route_choice c;
    c.mode   = ROUTE_NO;
    c.reason = MISSING_BACKEND;
    switch (want) {
    case AUTO_TREE:
        if (have & HAVE_TREE) {
            c.mode   = ROUTE_DOM;
            c.reason = EXACT_TREE;
        }
        break;
    case AUTO_FIELDS:
        if (have & HAVE_SELECT) {
            c.mode   = ROUTE_SELECT;
            c.reason = EXACT_FIELDS;
        } else if (have & HAVE_EVENTS) {
            c.mode   = ROUTE_SAX;
            c.reason = FIELD_EVENT_FALLBACK;
        }
        break;
    case AUTO_RANGES:
        if (!(have & HAVE_INDEX))
            break;
        if (!owned)
            c.reason = NEED_OWNED_CAPTURE;
        else if (bytes > budget)
            c.reason = BUDGET_LIMIT;
        else {
            c.mode   = ROUTE_INDEX;
            c.reason = EXACT_RANGES;
        }
        break;
    case AUTO_SETTINGS:
    case AUTO_EVENTS:
        if (have & HAVE_EVENTS) {
            c.mode   = ROUTE_SAX;
            c.reason = EXACT_EVENTS;
        }
        break;
    }
    return c;
}
#endif
