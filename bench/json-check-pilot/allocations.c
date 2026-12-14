/* Audit build only. Track linked-object malloc/free, not libc's internal heap. */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
void* __real_malloc(size_t);
void  __real_free(void*);
struct row {
    void*  p;
    size_t n;
};
static struct row live[32768];
static size_t     calls, requested, present, peak, rows, missed;
void*             __wrap_malloc(size_t n) {
    void*  p = __real_malloc(n);
    size_t i;
    if (!p)
        return NULL;
    ++calls;
    requested += n;
    for (i = 0; i < rows; ++i)
        if (!live[i].p)
            break;
    if (i == 32768u) {
        ++missed;
        return p;
    }
    if (i == rows)
        ++rows;
    live[i].p = p;
    live[i].n = n;
    present += n;
    if (present > peak)
        peak = present;
    return p;
}
void __wrap_free(void* p) {
    size_t i;
    if (p)
        for (i = 0; i < rows; ++i)
            if (live[i].p == p) {
                present -= live[i].n;
                live[i].p = NULL;
                break;
            }
    __real_free(p);
}
static void report(void) __attribute__((destructor));
static void report(void) {
    fprintf(stderr,
            "{\042malloc_calls\042:%zu,\042requested_bytes\042:%zu,\042peak_live_"
            "bytes\042:%zu,\042retained_bytes\042:%zu,\042untracked\042:%zu}\n",
            calls, requested, peak, present, missed);
}
