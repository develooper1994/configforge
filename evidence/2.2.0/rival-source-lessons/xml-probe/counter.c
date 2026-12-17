#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
size_t __real_cf_text_hash(size_t, const char*, size_t);
static size_t calls;
static void report(void) {
    fprintf(stderr, "hash_calls=%zu\n", calls);
}
size_t __wrap_cf_text_hash(size_t seed, const char* p, size_t n) {
    if (calls++ == 0) {
        (void)atexit(report);
    }
    return __real_cf_text_hash(seed, p, n);
}
