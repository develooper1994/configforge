/* Hosted test oracle only; production formatter stays C89/freestanding. */
#include "configforge/cf_port.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static int compare(unsigned int value) {
    char   want[(sizeof value * CHAR_BIT + 3) / 4 + 2];
    char   got[sizeof want];
    size_t cap;
    for (cap = 0; cap <= sizeof want; ++cap) {
        int    expected;
        size_t actual;
        memset(want, '!', sizeof want);
        memset(got, '!', sizeof got);
        expected = snprintf(want, cap, "%x", value);
        actual = cf_fmt(got, cap, "%x", value);
        if (expected < 0 || actual != (size_t)expected ||
            memcmp(want, got, sizeof want) != 0)
            return 0;
    }
    return 1;
}

int main(void) {
    cf_u32 i;
    cf_u32 r = 1;
    for (i = 0; i < 65536; ++i) {
        r = r * (cf_u32)1664525u + (cf_u32)1013904223u;
        if (!compare((unsigned int)i) || !compare((unsigned int)r))
            return 1;
    }
    if (!compare(UINT_MAX))
        return 1;
    printf("131073 values match snprintf at every capacity 0..%zu\n",
           (sizeof(unsigned int) * CHAR_BIT + 3) / 4 + 2);
    return 0;
}
