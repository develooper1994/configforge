/*
 * whole.c - the main of every program of the whole comparison (D-281).
 *
 *     whole_<library> --print <file> [option...]   the settings, one a line
 *     whole_<library> --time <file> [option...]    {"load_us", "lookup_ns"}
 *     whole_<library> --peak <file> [option...]    {"peak_kib"}
 *
 * Exits 3 when the settings are refused and 2 for a wrong call.
 */
#include "whole.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define RUNS 9
#define RUN_NS 200e6

/* How the library parts a section from a key in a path. */
#ifndef WHOLE_DOT
#define WHOLE_DOT "."
#endif

static const struct {
    const char* key;
    whole_kind  kind;
} keys[] = {
#define WHOLE_INT(s, n, d, lo, hi) {#s WHOLE_DOT #n, WHOLE_KIND_INT},
#define WHOLE_BOOL(s, n, d) {#s WHOLE_DOT #n, WHOLE_KIND_BOOL},
#define WHOLE_REAL(s, n, d) {#s WHOLE_DOT #n, WHOLE_KIND_REAL},
#define WHOLE_TEXT(s, n, d) {#s WHOLE_DOT #n, WHOLE_KIND_TEXT},
#define WHOLE_BEGIN(s)
#define WHOLE_END(s)
#include "whole_keys.def"
};

#define KEYS (sizeof keys / sizeof keys[0])

static double now_ns(void) {
    struct timespec t;

    (void)clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}

static int by_size(const void* a, const void* b) {
    double x = *(const double*)a;
    double y = *(const double*)b;

    return (x > y) - (x < y);
}

static double median(double* runs) {
    qsort(runs, RUNS, sizeof runs[0], by_size);
    return runs[RUNS / 2];
}

static void print(const whole_settings* s) {
#define WHOLE_INT(sec, n, d, lo, hi) printf("%s.%s = %ld\n", #sec, #n, s->sec##_##n);
#define WHOLE_BOOL(sec, n, d)                                                          \
    printf("%s.%s = %s\n", #sec, #n, s->sec##_##n ? "true" : "false");
#define WHOLE_REAL(sec, n, d) printf("%s.%s = %.17g\n", #sec, #n, s->sec##_##n);
#define WHOLE_TEXT(sec, n, d) printf("%s.%s = \"%s\"\n", #sec, #n, s->sec##_##n);
#define WHOLE_BEGIN(sec)
#define WHOLE_END(sec)
#include "whole_keys.def"
}

/* One load, everything given back; exits where it is refused. */
static void load_once(const char* file, int argc, char** argv, whole_settings* s) {
    void* kept = NULL;

    if (!whole_load(file, argc, argv, s, &kept)) {
        exit(3);
    }
    whole_free(kept);
}

static double load_us(const char* file, int argc, char** argv, whole_settings* s) {
    double runs[RUNS];
    int    r;

    for (r = 0; r < RUNS; ++r) {
        double start = now_ns();
        double spent;
        long   n = 0;

        do {
            load_once(file, argc, argv, s);
            ++n;
            spent = now_ns() - start;
        } while (spent < RUN_NS);
        runs[r] = spent / (double)n / 1000.0;
    }
    return median(runs);
}

static double lookup_ns(void* kept) {
    double          runs[RUNS];
    volatile double sum = 0.0;
    int             r;

    for (r = 0; r < RUNS; ++r) {
        double start = now_ns();
        double spent;
        long   n = 0;

        do {
            size_t i;
            int    turn;
            for (turn = 0; turn < 64; ++turn) { /* the clock is no part of it */
                for (i = 0; i < KEYS; ++i) {
                    whole_value v = {0, 0.0, NULL};
                    if (whole_lookup(kept, keys[i].key, keys[i].kind, &v)) {
                        sum = sum + (double)v.i + v.r + (v.t != NULL ? v.t[0] : 0);
                    }
                }
            }
            n += 64 * (long)KEYS;
            spent = now_ns() - start;
        } while (spent < RUN_NS);
        runs[r] = spent / (double)n;
    }
    return median(runs);
}

/* The peak of this process's own memory in KiB. Not getrusage, whose peak has that
   of the program that started this one in it. */
static long peak_kib(void) {
    FILE* f = fopen("/proc/self/status", "r");
    char  line[128];
    long  kib = -1;

    while (f != NULL && fgets(line, sizeof line, f) != NULL) {
        if (sscanf(line, "VmHWM: %ld", &kib) == 1) {
            break;
        }
    }
    if (f != NULL) {
        (void)fclose(f);
    }
    return kib;
}

int main(int argc, char** argv) {
    static whole_settings s;
    void*                 kept = NULL;
    const char*           what = argc > 1 ? argv[1] : "";
    const char*           file = argc > 2 ? argv[2] : NULL;
    long                  before;

    if (file == NULL) {
        fputs("whole: --print, --time or --peak, a file, and options\n", stderr);
        return 2;
    }
    argv[2] = argv[0]; /* the options as a program of its own has them */
    argc -= 2;
    argv += 2;
    if (strcmp(what, "--print") == 0) {
        load_once(file, argc, argv, &s);
        print(&s);
    } else if (strcmp(what, "--time") == 0) {
        double load = load_us(file, argc, argv, &s);
        if (!whole_load(file, argc, argv, &s, &kept)) {
            return 3;
        }
        printf("{\"load_us\":%.3f,\"lookup_ns\":%.2f}\n", load, lookup_ns(kept));
        whole_free(kept);
    } else if (strcmp(what, "--peak") == 0) {
        before = peak_kib();
        load_once(file, argc, argv, &s);
        printf("{\"peak_kib\":%ld}\n", peak_kib() - before);
    } else {
        fputs("whole: --print, --time or --peak\n", stderr);
        return 2;
    }
    return 0;
}
