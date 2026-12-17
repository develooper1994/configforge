#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
extern clock_t cf_xml_lab_scan_ticks;
extern clock_t cf_xml_lab_emit_ticks;
size_t __real_cf_text_hash(size_t, const char*, size_t);
static size_t calls;
static void report(void) {
    fprintf(stderr, "hash_calls=%zu first_ticks=%ld second_ticks=%ld rate=%ld\n", calls,(long)cf_xml_lab_scan_ticks,(long)cf_xml_lab_emit_ticks,(long)CLOCKS_PER_SEC);
}
size_t __wrap_cf_text_hash(size_t seed, const char* p, size_t n) {
    if (calls++ == 0) {
        (void)atexit(report);
    }
    return __real_cf_text_hash(seed, p, n);
}
