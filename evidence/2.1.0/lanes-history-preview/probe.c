/* Standalone, audit-only direct exercise of the actual lanes operation table. */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "lanes/lanes.h"

static volatile size_t sink;
static unsigned char buffer[4096];
static double sample(const lanes_ops* ops) {
    clock_t start = clock();
    size_t i, sum = 0;
    for (i = 0; i < 32768u; ++i)
        sum += ops->ascii_run(buffer, sizeof buffer);
    sink = sum;
    return 1e3 * (double)(clock() - start) / CLOCKS_PER_SEC;
}

int main(int argc, char** argv) {
    const lanes_ops* scalar = lanes_scalar();
    const lanes_ops* word = lanes_swar();
    size_t offset, n, stop, trial;
    int timing = argc == 2 && strcmp(argv[1], "time") == 0;
    if (argc != 2 || (!timing && strcmp(argv[1], "audit") != 0)) return 2;
    if (word == NULL) {
        puts("unavailable: swar");
        return 77;
    }
    printf("%s\n", word->name);
    for (offset = 0; offset < 16; ++offset)
        for (n = 0; n <= 257; ++n)
            for (trial = 0; trial < 4; ++trial) {
                memset(buffer, 'a', sizeof buffer);
                stop = trial == 0 ? n : trial == 1 ? 0 : trial == 2 ? n / 2 : (n ? n - 1 : 0);
                buffer[offset + stop] = 0xc3;
                if (scalar->ascii_run(buffer+offset, n) != stop ||
                    word->ascii_run(buffer+offset, n) != stop) return 1;
            }
    if (!timing) return 0;
    memset(buffer, 'a', sizeof buffer);
    for (trial = 0; trial < 11; ++trial) {
        double a, b;
        if (trial % 2) { b = sample(word); a = sample(scalar); }
        else { a = sample(scalar); b = sample(word); }
        if (a <= 0 || b <= 0) return 2;
        printf("%.6f %.6f\n", a, b);
    }
    return 0;
}
