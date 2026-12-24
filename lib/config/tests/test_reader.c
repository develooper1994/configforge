/*
 * test_reader.c - cf_live_reader (Y-11, D-193): a worker's handle that
 * caches the snapshot it was last given. The same pointer while nothing
 * swapped; the new one after a reload and after a rollback; a release
 * and a get again; a snapshot another holder keeps is not freed when the
 * reader moves on; the refusal of a NULL live; and, where there are
 * threads, four workers each with a reader while the main thread
 * reloads, run under ThreadSanitizer by `ctest --preset tsan`.
 */

#include <configforge/configforge.h>

#include <stddef.h>
#include <stdio.h>

#include "cf_test.h"

/* What the next build declares: server.port's default is the value, so a
   reload with another g_port is a change and a swap. Read only by the
   build, which runs on the driving (main) thread. */
static cf_i64 g_port = 8000;

static cf_builder* build(void* user) {
    cf_builder* b = cf_build(NULL);
    (void)user;
    cf_builder_int(b, "server.port", g_port, 1, 65535, 0);
    return b;
}

static cf_live* open_live(unsigned probation) {
    cf_live_options o   = CF_LIVE_OPTIONS_INIT;
    cf_error        err = CF_ERROR_INIT;

    o.mode      = CF_LIVE_MANUAL;
    o.build     = build;
    o.probation = probation;
    g_port      = 8000;
    return cf_live_open_with(&o, &err);
}

static cf_i64 port_of(const cf_config* c) {
    return c == NULL ? -1 : cf_get_int(c, "server.port", -1);
}

/* (a), (b), (d), (e): one reader on the main thread. */
static void test_one_reader(void) {
    cf_error         err = CF_ERROR_INIT;
    cf_live*         l   = open_live(0);
    cf_live_reader*  r;
    const cf_config *first, *again, *next;
    cf_config*       other;

    check(l != NULL, "opens a live");
    if (l == NULL) {
        return;
    }
    r = cf_live_reader_open(l, &err);
    check(r != NULL && err.code == CF_OK, "opens a reader");
    if (r == NULL) {
        cf_live_close(l);
        return;
    }
    check(cf_live_reader_generation(r) == 0, "generation 0 before the first get");
    first = cf_live_reader_get(r);
    check(first != NULL && port_of(first) == 8000, "the first get: port 8000");
    check(cf_live_reader_generation(r) == 1, "the first get: generation 1");
    again = cf_live_reader_get(r);
    check(again == first && cf_live_reader_generation(r) == 1,
          "no swap: the same pointer and generation");

    /* Another holder keeps the snapshot the reader is about to leave. */
    other  = cf_live_get(l);
    g_port = 8001;
    check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED, "a reload swaps");
    next = cf_live_reader_get(r);
    check(next != first && port_of(next) == 8001, "after a swap: the new snapshot");
    check(cf_live_reader_generation(r) == 2, "after a swap: generation 2");
    check(port_of(other) == 8000, "the left snapshot stays whole for its other holder");
    cf_config_free(other);

    cf_live_reader_release(r);
    check(cf_live_reader_generation(r) == 0, "a release: generation 0");
    next = cf_live_reader_get(r);
    check(next != NULL && port_of(next) == 8001 && cf_live_reader_generation(r) == 2,
          "a get after a release: the current snapshot");

    /* A reload of the same values swaps quietly: the pointer moves, the
       generation does not. */
    check(cf_live_reload(l, &err) == CF_LIVE_UNCHANGED, "the same values: unchanged");
    again = cf_live_reader_get(r);
    check(again != NULL && port_of(again) == 8001 && cf_live_reader_generation(r) == 2,
          "after an unchanged reload: the values and generation as before");

    cf_live_reader_close(r);
    cf_live_close(l);
    cf_error_clear(&err);
}

/* (c): a rollback also changes the pointer the reader gets. */
static void test_rollback(void) {
    cf_error         err = CF_ERROR_INIT;
    cf_live*         l   = open_live(3);
    cf_live_reader*  r;
    const cf_config* c;

    check(l != NULL, "rollback: opens");
    if (l == NULL) {
        return;
    }
    r = cf_live_reader_open(l, &err);
    check(r != NULL, "rollback: a reader");
    if (r == NULL) {
        cf_live_close(l);
        return;
    }
    check(port_of(cf_live_reader_get(r)) == 8000, "rollback: port 8000");
    g_port = 8002;
    check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED, "rollback: a swap on probation");
    check(port_of(cf_live_reader_get(r)) == 8002, "rollback: the reader sees 8002");
    check(cf_live_rollback(l, "test", &err) == CF_LIVE_ROLLED_BACK,
          "rollback: rolled back");
    c = cf_live_reader_get(r);
    check(port_of(c) == 8000 && cf_live_reader_generation(r) == 3,
          "rollback: the reader sees 8000 again, generation 3");
    cf_live_reader_close(r);
    cf_live_close(l);
    cf_error_clear(&err);
}

/* (f): the refusals and the NULLs. */
static void test_null(void) {
    cf_error err = CF_ERROR_INIT;

    check(cf_live_reader_open(NULL, &err) == NULL && err.code == CF_E_CAPABILITY,
          "a NULL live: CF_E_CAPABILITY");
    check(cf_live_reader_get(NULL) == NULL, "get of NULL: NULL");
    check(cf_live_reader_generation(NULL) == 0, "generation of NULL: 0");
    cf_live_reader_release(NULL);
    cf_live_reader_close(NULL);
    check(1, "release and close of NULL do nothing");
    cf_error_clear(&err);
}

#if defined(CF_TEST_PTHREADS) && !defined(CF_SINGLE_THREADED)
#include <pthread.h>

#define WORKERS 4
#define READS 100000L
#define RELOADS 50

typedef struct worker {
    cf_live* live;
    int      opened;
    long     bad;   /* a port no build returned */
    long     older; /* a port older than one read before */
    long     reads;
} worker;

static void* work(void* arg) {
    worker*         w    = (worker*)arg;
    cf_error        err  = CF_ERROR_INIT;
    cf_live_reader* r    = cf_live_reader_open(w->live, &err);
    cf_i64          last = 0;
    long            i;

    w->opened = r != NULL;
    if (r == NULL) {
        return NULL;
    }
    for (i = 0; i < READS; ++i) {
        cf_i64 p = port_of(cf_live_reader_get(r));
        if (p < 8000 || p > 8000 + RELOADS) {
            ++w->bad;
        }
        if (p < last) {
            ++w->older;
        }
        last = p;
        ++w->reads;
    }
    cf_live_reader_close(r);
    return NULL;
}

/* (g): four workers, each with its own reader, while the main thread
   reloads fifty times with a port one more each time. */
static void test_threads(void) {
    cf_error  err = CF_ERROR_INIT;
    cf_live*  l   = open_live(0);
    worker    w[WORKERS];
    pthread_t t[WORKERS];
    int       started[WORKERS];
    int       i, swaps = 0;
    long      bad = 0, older = 0, reads = 0, opened = 0;

    check(l != NULL, "threads: opens");
    if (l == NULL) {
        return;
    }
    for (i = 0; i < WORKERS; ++i) {
        w[i].live   = l;
        w[i].opened = 0;
        w[i].bad    = 0;
        w[i].older  = 0;
        w[i].reads  = 0;
        started[i]  = pthread_create(&t[i], NULL, work, &w[i]) == 0;
    }
    for (i = 1; i <= RELOADS; ++i) {
        g_port = 8000 + i;
        swaps += cf_live_reload(l, &err) == CF_LIVE_SWAPPED;
    }
    for (i = 0; i < WORKERS; ++i) {
        if (started[i]) {
            pthread_join(t[i], NULL);
            opened += w[i].opened;
            bad += w[i].bad;
            older += w[i].older;
            reads += w[i].reads;
        }
    }
    check(swaps == RELOADS, "threads: every reload swaps");
    check(opened == WORKERS, "threads: every worker has a reader");
    check(reads == WORKERS * READS, "threads: every read done");
    check(bad == 0, "threads: every port read is one a build returned");
    check(older == 0, "threads: no worker reads a port older than one it read");
    cf_live_close(l);
    cf_error_clear(&err);
}
#endif

int main(void) {
    if (!cf_has_feature("live")) {
        puts("skipped: no reloads in this build");
        return 0;
    }
    test_one_reader();
    test_rollback();
    test_null();
#if defined(CF_TEST_PTHREADS) && !defined(CF_SINGLE_THREADED)
    test_threads();
#else
    puts("skipped: no threads");
#endif
    return cf_test_done();
}
