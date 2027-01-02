/*
 * adapters.c - what every adapter does last: the report of what it recorded, on
 * stdout. C89.
 */

#include "adapters.h"

#include <stdio.h>
#include <stdlib.h>

int doctor_write_report(cf_provenance* p, const cf_report_info* info,
                        unsigned long skipped, const char* first) {
    const size_t n   = cf_provenance_report(p, info, NULL, 0);
    char*        out = (n != 0u) ? (char*)malloc(n + 1u) : NULL;

    if (out == NULL) {
        fprintf(stderr, "doctor: out of memory writing\n");
        return 3;
    }
    (void)cf_provenance_report(p, info, out, n + 1u);
    (void)fwrite(out, 1, n, stdout);
    free(out);
    if (skipped > 0) {
        /* Said, not hidden: a key left out is a key no rule looked at. */
        fprintf(stderr,
                "doctor: %lu key(s) left out because a report key cannot carry "
                "them, e.g. %s\n",
                skipped, first);
    }
    return 0;
}
