/* A short forced-backend benchmark of all operations on one selected table. */
#include "lanes/lanes.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static volatile size_t sink;
static unsigned char   bytes[8192 + 64];

enum operation { BYTE, ANY, LT, ASCII, UTF8, COUNT, DIGITS };
struct workload {
    const char*    label;
    enum operation op;
    size_t         len;
    size_t         offset;
    unsigned char  token;
    lanes_set      set;
};

static size_t call(const lanes_ops* ops, const struct workload* w) {
    const unsigned char* p     = bytes + w->offset;
    unsigned long        value = 0;
    switch (w->op) {
    case BYTE:
        return ops->find_byte(p, w->len, w->token);
    case ANY:
        return ops->find_any(p, w->len, &w->set);
    case LT:
        return ops->find_lt(p, w->len, w->token);
    case ASCII:
        return ops->ascii_run(p, w->len);
    case UTF8:
        return ops->utf8_valid(p, w->len);
    case COUNT:
        return ops->count_byte(p, w->len, w->token);
    default:
        if (ops->digits8(p, &value))
            return value;
        return 0u;
    }
}

static double timed(const lanes_ops* ops, const struct workload* w, size_t loops) {
    size_t  i;
    size_t  sum   = 0;
    clock_t start = clock();
    for (i = 0; i < loops; ++i)
        sum += call(ops, w);
    sink = sum;
    return (double)(clock() - start) * 1e9 / (CLOCKS_PER_SEC * (double)loops);
}

int main(void) {
    static const size_t      lengths[] = {16, 64, 4096};
    static const char* const names[]   = {"find_byte", "find_any",        "find_lt",
                                          "ascii_run", "utf8_ascii",      "count_byte",
                                          "digits8",   "find_byte_early", "utf8_dense"};
    const lanes_ops*         tables[3];
    unsigned                 item, len, order, rep;
    tables[0] = lanes_scalar();
    tables[1] = lanes_swar();
    tables[2] = lanes_by_isa(LANES_ISA_AVX2);
    if (!tables[1] || !tables[2]) {
        puts("required backend unavailable");
        return 77;
    }
    puts("operation,length,variant,repetition,ns_per_call");
    for (item = 0; item < 9; ++item)
        for (len = 0; len < 3; ++len) {
            struct workload w;
            unsigned char   stops[34];
            size_t          i, loops, want;
            if (item == DIGITS && len != 0)
                continue;
            w.label  = names[item];
            w.op     = (enum operation)(item == 7 ? BYTE : item == 8 ? UTF8 : item);
            w.len    = item == DIGITS ? 8 : lengths[len];
            w.offset = 5;
            w.token  = w.op == LT ? 32 : (unsigned char)'!';
            memset(bytes, 'a', sizeof bytes);
            for (i = 0; i < 32u; ++i)
                stops[i] = (unsigned char)i;
            stops[32] = (unsigned char)'"';
            stops[33] = w.token;
            lanes_set_init(&w.set, stops, sizeof stops);
            if (item == DIGITS)
                memcpy(bytes + w.offset, "12345678", 8);
            if (item == 7)
                bytes[w.offset + 1] = w.token;
            if (item == 8)
                for (i = 0; i + 1 < w.len; i += 2) {
                    bytes[w.offset + i]     = 0xc3u;
                    bytes[w.offset + i + 1] = 0xa9u;
                }
            if (w.op == COUNT)
                for (i = 0; i < w.len; i += 7)
                    bytes[w.offset + i] = w.token;
            want = call(tables[0], &w);
            if (call(tables[1], &w) != want || call(tables[2], &w) != want)
                return 1;
            loops = 16777216u / w.len;
            if (loops > 131072u)
                loops = 131072u;
            for (rep = 0; rep < 21; ++rep)
                for (order = 0; order < 3; ++order) {
                    unsigned k  = (rep + order) % 3;
                    double   ns = timed(tables[k], &w, loops);
                    if (ns <= 0.0)
                        return 2;
                    printf("%s,%lu,%s,%u,%.3f\n", w.label, (unsigned long)w.len,
                           tables[k]->name, rep, ns);
                }
        }
    return 0;
}
