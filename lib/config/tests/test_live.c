/*
 * test_live.c - cf_live: the three reload modes, a check that refuses,
 * a build that fails and leaves the running snapshot in place, a
 * CF_RESTART key kept at its running value and explained, and a reader
 * that keeps the snapshot it holds across a swap; and, where there are
 * symbolic links, a mounted Kubernetes ConfigMap updated the way the
 * kubelet updates one.
 */

/* symlink(2) and rename(2) for the ConfigMap test; CMake defines
   CF_TEST_SYMLINKS only where they exist. */
#if defined(CF_TEST_SYMLINKS)
#define _POSIX_C_SOURCE 200112L
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <configforge/configforge.h>

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

/* What the next build reads. Memory sources keep a pointer to their
   pairs, so each set is static and the build is pointed at one. */
static const cf_pair  g_info[]  = {{"server.port", "8080"}, {"log.level", "info"}};
static const cf_pair  g_debug[] = {{"server.port", "9443"}, {"log.level", "debug"}};
static const cf_pair  g_trace[] = {{"server.port", "8080"}, {"log.level", "trace"}};
static const cf_pair  g_bad[]   = {{"server.port", "99999"}, {"log.level", "warn"}};
static const cf_pair* g_pairs   = g_info;
static size_t         g_npairs  = 2;
static const char*    g_file    = NULL;

static cf_builder* build(void* user) {
    cf_builder* b = cf_build(NULL);
    (void)user;
    if (g_file != NULL) {
        cf_builder_file(b, "app.ini", CF_RANK_USER_FILE, g_file, NULL, 0);
    } else {
        cf_builder_memory(b, "mem", CF_RANK_USER_FILE, g_pairs, 2);
    }
    cf_builder_int(b, "server.port", 8080, 1, 65535, CF_RESTART);
    cf_builder_text(b, "log.level", "info", 0);
    return b;
}

static cf_builder* no_builder(void* user) {
    (void)user;
    return NULL;
}

static int     g_checked = 0;
static cf_bool no_trace(void* user, const cf_config* running, const cf_config* next,
                        cf_error* err) {
    (void)user;
    (void)running;
    ++g_checked;
    if (strcmp(cf_get_text(next, "log.level", ""), "trace") == 0) {
        return cf_error_set(err, CF_E_POLICY, "log.level", NULL,
                            "trace logs every request body; not in production");
    }
    return CF_TRUE;
}

static cf_bool refuse_quietly(void* user, const cf_config* running,
                              const cf_config* next, cf_error* err) {
    (void)user;
    (void)next;
    (void)err;
    return running == NULL; /* the first, and nothing after it */
}

static const char* level(cf_live* l, char* out, size_t cap) {
    cf_config* c = cf_live_get(l);
    strncpy(out, cf_get_text(c, "log.level", "?"), cap - 1);
    out[cap - 1] = '\0';
    cf_config_free(c);
    return out;
}

static cf_i64 port(cf_live* l) {
    cf_config* c = cf_live_get(l);
    cf_i64     p = cf_get_int(c, "server.port", 0);
    cf_config_free(c);
    return p;
}

static void test_auto_and_manual(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_live*   l;
    cf_config* held;
    char       buf[256];

    g_pairs = g_info;
    l       = cf_live_open(CF_LIVE_MANUAL, build, no_trace, NULL, NULL, &err);
    check(l != NULL && g_checked == 1, "opens, checking the first snapshot");
    if (l == NULL) {
        printf("  %s\n", err.message);
        return;
    }
    check(cf_live_generation(l) == 1, "generation 1");
    held    = cf_live_get(l);
    g_pairs = g_debug;
    check(cf_live_poll(l, &err) == CF_LIVE_UNCHANGED, "manual: a poll does nothing");
    check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED, "manual: a reload swaps");
    check(strcmp(level(l, buf, sizeof buf), "debug") == 0, "a new reader sees the new");
    check(strcmp(cf_get_text(held, "log.level", ""), "info") == 0,
          "a reader holding the old keeps it");
    cf_config_free(held);
    check(cf_live_generation(l) == 2, "generation 2");

    check(port(l) == 8080, "a CF_RESTART key keeps its running value");
    check(cf_live_restarts(l, buf, sizeof buf) == 12 &&
              strcmp(buf, "server.port\n") == 0,
          "and is listed as waiting for a restart");
    held = cf_live_get(l);
    (void)cf_explain(held, "server.port", buf, sizeof buf);
    check(strstr(buf, "running") != NULL && strstr(buf, "9443") != NULL,
          "explain() shows the running value and the new one");
    cf_config_free(held);

    g_pairs = g_bad;
    check(cf_live_reload(l, &err) == CF_LIVE_FAILED &&
              strstr(err.message, "65535") != NULL,
          "an invalid change fails, saying why");
    check(strcmp(level(l, buf, sizeof buf), "debug") == 0 && cf_live_generation(l) == 2,
          "and the running snapshot stays");

    g_pairs = g_trace;
    cf_error_clear(&err);
    check(cf_live_reload(l, &err) == CF_LIVE_FAILED &&
              strstr(err.message, "trace") != NULL,
          "a check refuses, saying why");
    check(strcmp(level(l, buf, sizeof buf), "debug") == 0, "and the running one stays");

    g_pairs = g_info;
    check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED, "back to the first");
    check(cf_live_restarts(l, buf, sizeof buf) == 0 && buf[0] == '\0',
          "nothing waits for a restart when the value is back");
    check(cf_live_reload(l, &err) == CF_LIVE_UNCHANGED && cf_live_generation(l) == 3,
          "a reload that changes nothing is not a new generation");
    {
        cf_live_status st;
        memset(&st, 0, sizeof st);
        check(!cf_live_status_get(l, &st), "a status of an unknown size is refused");
        st.size = sizeof st;
        check(cf_live_status_get(l, &st), "the status");
        check(st.generation == 3 && st.reloads == 5 && st.failures == 2,
              "counts the generations, the rebuilds and the failures");
        check(st.last == CF_LIVE_UNCHANGED && !st.pending,
              "says what the last one did");
        {
            cf_error last = CF_ERROR_INIT;
            check(cf_live_last_error(l, &last) && strstr(last.message, "trace") != NULL,
                  "and why the last failure failed");
        }
        check(!cf_live_status_get(NULL, &st) && !cf_live_status_get(l, NULL),
              "and nothing of nothing");
        {
            /* A caller built against a later, larger struct: this library
               fills what it has and leaves the rest alone. */
            static unsigned char bigger[sizeof(cf_live_status) + 16];
            cf_live_status*      big = (cf_live_status*)(void*)bigger;
            memset(bigger, 0xA5, sizeof bigger);
            big->size = sizeof bigger;
            check(cf_live_status_get(l, big) && big->generation == 3 &&
                      bigger[sizeof(cf_live_status)] == 0xA5 &&
                      bigger[sizeof bigger - 1] == 0xA5,
                  "a larger struct is filled as far as this library's reaches");
        }
    }
    {
        cf_live* fresh;
        cf_error none = CF_ERROR_INIT;
        g_pairs       = g_info;
        fresh         = cf_live_open(CF_LIVE_MANUAL, build, NULL, NULL, NULL, &err);
        check(fresh != NULL && !cf_live_last_error(fresh, &none) && none.code == CF_OK,
              "no failure, no error");
        cf_live_close(fresh);
    }
    cf_live_close(l);
}

static void test_approve(void) {
    cf_error err = CF_ERROR_INIT;
    cf_live* l;
    char     buf[64];

    g_pairs = g_info;
    l       = cf_live_open(CF_LIVE_APPROVE, build, NULL, NULL, NULL, &err);
    check(l != NULL, "approve: opens");
    if (l == NULL) {
        return;
    }
    check(cf_live_approve(l, &err) == CF_LIVE_UNCHANGED, "nothing to approve yet");
    g_pairs = g_debug;
    check(cf_live_reload(l, &err) == CF_LIVE_PENDING, "a change waits");
    check(strcmp(level(l, buf, sizeof buf), "info") == 0, "readers do not see it yet");
    check(cf_live_pending(l) != NULL &&
              strcmp(cf_get_text(cf_live_pending(l), "log.level", ""), "debug") == 0,
          "it can be looked at");
    cf_live_reject(l);
    check(cf_live_pending(l) == NULL && strcmp(level(l, buf, sizeof buf), "info") == 0,
          "rejected, it is gone");
    check(cf_live_reload(l, &err) == CF_LIVE_PENDING &&
              cf_live_approve(l, &err) == CF_LIVE_SWAPPED,
          "approved, it is swapped in");
    check(strcmp(level(l, buf, sizeof buf), "debug") == 0 && cf_live_generation(l) == 2,
          "and readers see it");
    {
        cf_live_status st;
        st.size = sizeof st;
        g_pairs = g_trace;
        check(cf_live_reload(l, &err) == CF_LIVE_PENDING, "another waits");
        check(cf_live_status_get(l, &st) && st.pending && st.last == CF_LIVE_PENDING,
              "and the status says so");
        cf_live_reject(l);
        check(cf_live_status_get(l, &st) && !st.pending, "until it is rejected");
    }
    cf_live_close(l);

    g_pairs = g_info;
    l       = cf_live_open(CF_LIVE_AUTO, build, refuse_quietly, NULL, NULL, &err);
    g_pairs = g_debug;
    cf_error_clear(&err);
    check(l != NULL && cf_live_reload(l, &err) == CF_LIVE_FAILED &&
              err.message[0] != '\0',
          "a check that refuses without a reason still gives one");
    cf_live_close(l);
}

/* cf_changed compares what the platform says of a file; a platform that
   cannot stamp (none) never sees a change, so the tests that expect one
   skip, by asking it. */
static int can_stamp(void) {
    cf_stamp st;

    return cf_platform_stamp(".", &st) ? 1 : 0;
}

/* A poll notices a file that changed; each write has a new length, so
   a change within one clock tick is still seen. */
static void test_poll(void) {
    cf_error err = CF_ERROR_INIT;
    cf_live* l;
    char     buf[64];

    if (!cf_has_feature("ini")) {
        return;
    }
    check(spill("cf_live.ini", "[log]\nlevel = info\n"), "wrote the file");
    g_file = "cf_live.ini";
    l      = cf_live_open(CF_LIVE_AUTO, build, NULL, NULL, NULL, &err);
    check(l != NULL, "auto: opens on a file");
    if (l == NULL) {
        g_file = NULL;
        return;
    }
    check(cf_live_poll(l, &err) == CF_LIVE_UNCHANGED, "nothing changed yet");
    check(spill("cf_live.ini", "[log]\nlevel = debug\n"), "changed the file");
    check(cf_live_poll(l, &err) == CF_LIVE_SWAPPED, "a poll swaps");
    check(strcmp(level(l, buf, sizeof buf), "debug") == 0, "to the file's new value");
    check(spill("cf_live.ini", "; touched\n[log]\nlevel = debug\n"),
          "touched the file");
    check(cf_live_wait(l, 0, &err) == CF_LIVE_UNCHANGED && cf_live_generation(l) == 2,
          "the same values again are not a new generation");
    check(cf_live_poll(l, &err) == CF_LIVE_UNCHANGED, "and are not rebuilt twice");
    check(spill("cf_live.ini", "[log]\nlevel = nonsense = x\n[\n"), "broke the file");
    check(cf_live_poll(l, &err) == CF_LIVE_FAILED, "a broken file fails");
    check(strcmp(level(l, buf, sizeof buf), "debug") == 0, "and changes nothing");
    cf_live_close(l);
    g_file = NULL;
    remove("cf_live.ini");
}

#if defined(CF_TEST_SYMLINKS)
/* The kubelet writes a new ConfigMap into a fresh directory, points a
   temporary link at it and renames that over `..data`; the file a
   program opens, `app.ini`, is a link to `..data/app.ini` and is never
   written at all. A reload that watched the file's own inode, or
   trusted the link's stamp, would never see an update. */
static void test_configmap(void) {
    cf_error err = CF_ERROR_INIT;
    cf_live* l;
    char     buf[64];

    if (!cf_has_feature("ini")) {
        return;
    }
    (void)mkdir("cf_cm", 0755);
    (void)mkdir("cf_cm/..2026_10_29_1", 0755);
    check(spill("cf_cm/..2026_10_29_1/app.ini", "[log]\nlevel = info\n"),
          "the first version");
    (void)remove("cf_cm/..data");
    (void)remove("cf_cm/app.ini");
    check(symlink("..2026_10_29_1", "cf_cm/..data") == 0 &&
              symlink("..data/app.ini", "cf_cm/app.ini") == 0,
          "mounted as the kubelet mounts it");
    g_file = "cf_cm/app.ini";
    l      = cf_live_open(CF_LIVE_AUTO, build, NULL, NULL, NULL, &err);
    check(l != NULL && strcmp(level(l, buf, sizeof buf), "info") == 0,
          "read through the links");
    if (l == NULL) {
        g_file = NULL;
        return;
    }
    (void)mkdir("cf_cm/..2026_10_29_2", 0755);
    check(spill("cf_cm/..2026_10_29_2/app.ini", "[log]\nlevel = debug\n"),
          "the second version");
    check(symlink("..2026_10_29_2", "cf_cm/..data_tmp") == 0 &&
              rename("cf_cm/..data_tmp", "cf_cm/..data") == 0,
          "swapped in one rename");
    check(cf_live_wait(l, 2000, &err) == CF_LIVE_SWAPPED, "the update is noticed");
    check(strcmp(level(l, buf, sizeof buf), "debug") == 0, "and read");
    cf_live_close(l);
    g_file = NULL;
    (void)remove("cf_cm/app.ini");
    (void)remove("cf_cm/..data");
    (void)remove("cf_cm/..2026_10_29_1/app.ini");
    (void)remove("cf_cm/..2026_10_29_2/app.ini");
    (void)rmdir("cf_cm/..2026_10_29_1");
    (void)rmdir("cf_cm/..2026_10_29_2");
    (void)rmdir("cf_cm");
}
#endif

static void test_nothing(void) {
    cf_error err = CF_ERROR_INIT;
    char     buf[8];

    check(cf_live_open(CF_LIVE_AUTO, NULL, NULL, NULL, NULL, &err) == NULL &&
              err.message[0] != '\0',
          "no build function");
    check(cf_live_open((cf_live_mode)7, build, NULL, NULL, NULL, &err) == NULL,
          "no such mode");
    check(cf_live_open(CF_LIVE_AUTO, no_builder, NULL, NULL, NULL, &err) == NULL &&
              strstr(err.message, "builder") != NULL,
          "a build function that makes no builder");
    check(cf_live_get(NULL) == NULL && cf_live_pending(NULL) == NULL &&
              cf_live_generation(NULL) == 0,
          "reads of nothing");
    check(cf_live_poll(NULL, &err) == CF_LIVE_FAILED && err.code == CF_E_CAPABILITY &&
              strcmp(err.message, "no reloads to poll") == 0,
          "null poll reports its original capability error");
    check(cf_live_reload(NULL, &err) == CF_LIVE_FAILED && err.code == CF_E_CAPABILITY &&
              strcmp(err.message, "no reloads to reload") == 0,
          "null reload reports its original capability error");
    check(cf_live_approve(NULL, &err) == CF_LIVE_FAILED &&
              err.code == CF_E_CAPABILITY &&
              strcmp(err.message, "no reloads to approve") == 0,
          "null approve reports its original capability error");
    check(cf_live_wait(NULL, 0, &err) == CF_LIVE_FAILED &&
              err.code == CF_E_CAPABILITY &&
              strcmp(err.message, "no reloads to poll") == 0,
          "null wait reports its original poll capability error");
    check(cf_live_rollback(NULL, NULL, &err) == CF_LIVE_FAILED &&
              err.code == CF_E_CAPABILITY &&
              strcmp(err.message, "no reloads to roll back") == 0,
          "null rollback reports its original capability error");
    check(!cf_live_confirm(NULL), "null confirm changes nothing");
    check(cf_live_restarts(NULL, buf, sizeof buf) == 0 && buf[0] == '\0',
          "no restarts of nothing");
    cf_live_reject(NULL);
    cf_live_close(NULL);
}

struct second_driver {
    cf_live* live;
    cf_edit* edit;
    unsigned calls;
};

static void check_driver_refusal(cf_live_result result, const cf_error* err,
                                 const char* call) {
    check(result == CF_LIVE_FAILED && err->code == CF_E_POLICY, call);
    has(err->message, "another thread is driving", call);
    has(err->message, call, call);
}

static cf_builder* build_with_second_driver(void* user) {
    struct second_driver* driver = (struct second_driver*)user;
    cf_live*              l      = driver->live;

    if (l != NULL && driver->calls == 0) {
        cf_error       err    = CF_ERROR_INIT;
        cf_live_status before = {0}, after = {0};
        cf_config*     current;

        driver->calls = 1;
        before.size   = sizeof before;
        after.size    = sizeof after;
        current       = cf_live_get(l);
        check(current != NULL && cf_live_generation(l) > 0 &&
                  cf_live_status_get(l, &before),
              "reads work while a reload drives");
        cf_config_free(current);

        cf_live_reject(l);
        check(cf_live_confirm(l) == CF_FALSE,
              "cf_live_confirm refuses a second driver");
        check(cf_live_status_get(l, &after) && after.pending == before.pending &&
                  after.probation == before.probation && after.last == before.last,
              "refused reject and confirm preserve status");
        if (before.pending) {
            check_text(cf_get_text(cf_live_pending(l), "log.level", ""), "trace",
                       "refused reject and confirm preserve the pending snapshot");
        }

        check_driver_refusal(cf_live_poll(l, &err), &err, "cf_live_poll");
        cf_error_clear(&err);
        check_driver_refusal(cf_live_reload(l, &err), &err, "cf_live_reload");
        cf_error_clear(&err);
        check_driver_refusal(cf_live_wait(l, 0, &err), &err, "cf_live_wait");
        cf_error_clear(&err);
        check_driver_refusal(cf_live_approve(l, &err), &err, "cf_live_approve");
        cf_error_clear(&err);
        check_driver_refusal(cf_live_rollback(l, "x", &err), &err, "cf_live_rollback");
        cf_error_clear(&err);
        check_driver_refusal(cf_live_commit(l, driver->edit, "note", &err), &err,
                             "cf_live_commit");
        driver->edit = NULL;
        cf_error_clear(&err);
    }
    return build(NULL);
}

static void test_second_driver_mode(cf_live_mode mode, cf_live_result expected) {
    struct second_driver driver = {NULL, NULL, 0};
    cf_live_options      o      = CF_LIVE_OPTIONS_INIT;
    cf_error             err    = CF_ERROR_INIT;
    cf_live*             l;
    cf_config*           current;

    o.mode       = mode;
    o.build      = build_with_second_driver;
    o.build_user = &driver;
    o.probation  = 3;
    g_pairs      = g_info;
    l            = cf_live_open_with(&o, &err);
    check(l != NULL, "second driver: opens");
    if (l == NULL) {
        return;
    }
    g_pairs = g_debug;
    if (mode == CF_LIVE_APPROVE) {
        check(cf_live_reload(l, &err) == CF_LIVE_PENDING &&
                  cf_live_approve(l, &err) == CF_LIVE_SWAPPED,
              "second driver: a swap on probation");
        g_pairs = g_trace;
        check(cf_live_reload(l, &err) == CF_LIVE_PENDING,
              "second driver: a snapshot pending");
        g_pairs = g_info;
    }
    current     = cf_live_get(l);
    driver.edit = cf_edit_begin(current, "mem", &err);
    cf_config_free(current);
    check(driver.edit != NULL, "second driver: an edit to consume");
    driver.live = l;
    check(cf_live_reload(l, &err) == expected && driver.calls == 1,
          "the outer reload completes normally");
    cf_edit_abort(driver.edit);
    cf_error_clear(&err);
    check(cf_live_poll(l, &err) == CF_LIVE_UNCHANGED && err.code != CF_E_POLICY,
          "poll can drive after the reload");
    cf_error_clear(&err);
    cf_live_close(l);
}

static void test_second_driver(void) {
    test_second_driver_mode(CF_LIVE_MANUAL, CF_LIVE_SWAPPED);
    test_second_driver_mode(CF_LIVE_APPROVE, CF_LIVE_PENDING);
}

/* Not in a single-threaded build, which compiles the lock's atomic out
   and promises no thread anything. */
#if defined(CF_TEST_PTHREADS) && !defined(CF_SINGLE_THREADED)
#include <pthread.h>

struct driver_wait {
    pthread_mutex_t mutex;
    pthread_cond_t  cond;
    int             entered;
    int             released;
    cf_live*        live;
    cf_live_result  result;
};

static cf_bool wait_in_check(void* user, const cf_config* running,
                             const cf_config* next, cf_error* err) {
    struct driver_wait* wait = (struct driver_wait*)user;
    (void)next;
    (void)err;

    if (running != NULL) {
        pthread_mutex_lock(&wait->mutex);
        if (!wait->entered) {
            wait->entered = 1;
            pthread_cond_signal(&wait->cond);
            while (!wait->released) {
                pthread_cond_wait(&wait->cond, &wait->mutex);
            }
        }
        pthread_mutex_unlock(&wait->mutex);
    }
    return CF_TRUE;
}

static void* drive_reload(void* user) {
    struct driver_wait* wait = (struct driver_wait*)user;
    wait->result             = cf_live_reload(wait->live, NULL);
    return NULL;
}

static void test_second_driver_thread(void) {
    struct driver_wait wait = {PTHREAD_MUTEX_INITIALIZER,
                               PTHREAD_COND_INITIALIZER,
                               0,
                               0,
                               NULL,
                               CF_LIVE_FAILED};
    cf_error           err  = CF_ERROR_INIT;
    pthread_t          thread;
    int                started;

    g_pairs   = g_info;
    wait.live = cf_live_open(CF_LIVE_MANUAL, build, wait_in_check, &wait, NULL, &err);
    check(wait.live != NULL, "second thread: opens");
    if (wait.live != NULL) {
        g_pairs = g_debug;
        started = pthread_create(&thread, NULL, drive_reload, &wait);
        check(started == 0, "second thread: starts");
        if (started == 0) {
            pthread_mutex_lock(&wait.mutex);
            while (!wait.entered) {
                pthread_cond_wait(&wait.cond, &wait.mutex);
            }
            pthread_mutex_unlock(&wait.mutex);

            check_driver_refusal(cf_live_reload(wait.live, &err), &err,
                                 "cf_live_reload");

            pthread_mutex_lock(&wait.mutex);
            wait.released = 1;
            pthread_cond_signal(&wait.cond);
            pthread_mutex_unlock(&wait.mutex);
            pthread_join(thread, NULL);
            check(wait.result == CF_LIVE_SWAPPED && cf_live_generation(wait.live) == 2,
                  "the first thread's reload swaps once");
        }
        cf_live_close(wait.live);
    }
    cf_error_clear(&err);
    pthread_cond_destroy(&wait.cond);
    pthread_mutex_destroy(&wait.mutex);
}

/* Readers take and release snapshots while the main thread swaps them:
   under ThreadSanitizer this is the test of the lock, and anywhere it is
   the test that no reader is handed a snapshot already freed. */
static cf_live* g_shared;
static int      g_bad_reads;
static int      g_reads = 20000, g_swaps = 400;

static void* reader(void* arg) {
    int i;
    (void)arg;
    for (i = 0; i < g_reads; ++i) {
        cf_config*  c = cf_live_get(g_shared);
        const char* v = cf_get_text(c, "log.level", "?");
        if (strcmp(v, "info") != 0 && strcmp(v, "debug") != 0) {
            ++g_bad_reads; /* racy on purpose only if the test fails */
        }
        cf_config_free(c);
    }
    return NULL;
}

static void test_threads(void) {
    cf_error  err = CF_ERROR_INIT;
    pthread_t t[4];
    int       i, started = 0;

    /* Valgrind runs one thread at a time, and the lock is a spin: a
       thread that is switched out holding it keeps the others spinning
       for their whole slice. The counts come down there (the verify
       wrapper sets the variable); what is tested is the same. */
    if (getenv("CF_UNDER_VALGRIND") != NULL) {
        g_reads = 200;
        g_swaps = 20;
    }
    g_pairs  = g_info;
    g_shared = cf_live_open(CF_LIVE_MANUAL, build, NULL, NULL, NULL, &err);
    check(g_shared != NULL, "threads: opens");
    if (g_shared == NULL) {
        return;
    }
    for (i = 0; i < 4; ++i) {
        started += pthread_create(&t[i], NULL, reader, NULL) == 0 ? 1 : 0;
    }
    for (i = 0; i < g_swaps; ++i) {
        g_pairs = (i % 2 == 0) ? g_debug : g_info;
        (void)cf_live_reload(g_shared, &err);
    }
    for (i = 0; i < started; ++i) {
        pthread_join(t[i], NULL);
    }
    check(started == 4 && g_bad_reads == 0, "every reader saw a whole snapshot");
    check(cf_live_generation(g_shared) == (cf_u64)g_swaps + 1,
          "and every swap counted");
    cf_live_close(g_shared);
}

#endif

/* cf_live_open_with: each function gets its own `user`. */
static int g_build_seen, g_check_seen;

static cf_builder* build_with(void* user) {
    g_build_seen = (user == (void*)&g_build_seen) ? 1 : -1;
    return build(NULL);
}

static cf_bool check_with(void* user, const cf_config* running, const cf_config* next,
                          cf_error* err) {
    (void)running;
    (void)next;
    (void)err;
    g_check_seen = (user == (void*)&g_check_seen) ? 1 : -1;
    return CF_TRUE;
}

static void test_options(void) {
    cf_error        err = CF_ERROR_INIT;
    cf_live_options o   = CF_LIVE_OPTIONS_INIT;
    cf_live*        l;

    g_pairs      = g_info;
    o.build      = build_with;
    o.build_user = &g_build_seen;
    o.check      = check_with;
    o.check_user = &g_check_seen;
    l            = cf_live_open_with(&o, &err);
    check(l != NULL && g_build_seen == 1 && g_check_seen == 1,
          "options: build and check each get their own user");
    cf_live_close(l);
    o.size = 0;
    check(cf_live_open_with(&o, &err) == NULL &&
              strstr(err.message, "OPTIONS_INIT") != NULL,
          "options without a size are refused, by name");
    check(cf_live_open_with(NULL, &err) == NULL, "and no options");
}

/* K-11a: the init function sets what the macro sets, member by member. */
static void test_options_init(void) {
    cf_live_options m = CF_LIVE_OPTIONS_INIT;
    cf_live_options o;

    memset(&o, 0xAB, sizeof o);
    cf_live_options_init(&o);
    check(o.size == m.size && o.size == sizeof(cf_live_options), "options_init: size");
    check(o.mode == m.mode && o.mode == CF_LIVE_MANUAL, "options_init: mode");
    check(o.build == m.build && o.build_user == m.build_user && o.build == NULL &&
              o.build_user == NULL,
          "options_init: build");
    check(o.check == m.check && o.check_user == m.check_user && o.check == NULL &&
              o.check_user == NULL,
          "options_init: check");
    check(o.allocator == m.allocator && o.allocator == NULL, "options_init: allocator");
    check(o.log == m.log && o.log_user == m.log_user && o.log == NULL &&
              o.log_user == NULL,
          "options_init: log");
    check(o.log_min == m.log_min && o.log_min == CF_LOG_INFO, "options_init: log_min");
    check(o.health == m.health && o.health_user == m.health_user && o.health == NULL &&
              o.health_user == NULL,
          "options_init: health");
    check(o.probation == m.probation && o.probation == 0 && o.settle == m.settle &&
              o.settle == 0,
          "options_init: probation and settle");
    cf_live_options_init(NULL); /* does nothing */
}

static cf_builder* live_literal_build(void* user) {
    const cf_pair* const* pairs = (const cf_pair* const*)user;
    cf_builder*           b     = cf_build(NULL);
    cf_builder_text(b, "literal", NULL, CF_RESTART);
    cf_builder_text(b, "level", "old", 0);
    cf_builder_memory(b, "mem", CF_RANK_USER_FILE, *pairs, 2);
    return b;
}

static cf_builder* live_fallback_build(void* user) {
    const cf_pair* const* pairs = (const cf_pair* const*)user;
    cf_builder*           b     = cf_build(NULL);
    cf_def                d;

    cf_builder_text(b, "literal", NULL, CF_RESTART);
    cf_def_init(&d, CF_TYPE_TEXT, "level");
    d.on_invalid  = CF_INVALID_FALLBACK;
    d.has_default = CF_TRUE;
    cf_value_text(&d.default_value, "old", 3);
    cf_builder_define(b, &d);
    cf_builder_memory(b, "mem", CF_RANK_USER_FILE, *pairs, 2);
    return b;
}

static void test_literal_pin(void) {
    static const cf_pair before[] = {{"literal", "$${kept}"}, {"level", "old"}};
    static const cf_pair after[]  = {{"literal", "changed"}, {"level", "new"}};
    const cf_pair*       pairs    = before;
    cf_error             err      = CF_ERROR_INIT;
    cf_live*             live =
        cf_live_open(CF_LIVE_MANUAL, live_literal_build, NULL, &pairs, NULL, &err);
    cf_config* c;
    check(live != NULL, "open a scalar containing a literal reference");
    if (live == NULL) {
        return;
    }
    pairs = after;
    check(cf_live_reload(live, &err) == CF_LIVE_SWAPPED,
          "keeping text does not reparse it as an authored template");
    c = cf_live_get(live);
    check(strcmp(cf_get_text(c, "literal", ""), "${kept}") == 0 &&
              strcmp(cf_get_text(c, "level", ""), "new") == 0,
          "literal scalar text is held while unrelated settings change");
    cf_config_free(c);
    cf_live_close(live);
}

/* A reload that keeps a CF_RESTART key derives from what it built: a value
   refused there for its references is still refused. */
static void test_refused_reference_kept(void) {
    static const cf_pair before[] = {{"literal", "one"}, {"level", "${ x"}};
    static const cf_pair after[]  = {{"literal", "two"}, {"level", "${ x"}};
    const cf_pair*       pairs    = before;
    cf_error             err      = CF_ERROR_INIT;
    cf_live*             live;
    cf_config*           c;

    live = cf_live_open(CF_LIVE_MANUAL, live_fallback_build, NULL, &pairs, NULL, &err);
    check(live != NULL, "open with a value that falls back");
    if (live == NULL) {
        return;
    }
    pairs = after;
    check(cf_live_reload(live, &err) != CF_LIVE_FAILED, "reload keeping a restart key");
    c = cf_live_get(live);
    check(strcmp(cf_get_text(c, "literal", ""), "one") == 0 &&
              strcmp(cf_get_text(c, "level", ""), "old") == 0,
          "the key is held, and the refused value is not served");
    cf_config_free(c);
    cf_live_close(live);
}

#if CF_WITH_MEMBERS
static cf_builder* live_names_build(void* user) {
    static const char* const keys[] = {"srv.<name>.port", "srv.<name>.up.*.port",
                                       "lab.<name>", "fixed.level", NULL};
    const cf_pair*           pairs  = *(const cf_pair* const*)user;
    cf_builder*              b      = cf_build(NULL);
    size_t                   n      = 0;
    size_t                   k;

    for (k = 0; keys[k] != NULL; ++k) {
        cf_def d;

        cf_def_init(&d, CF_TYPE_INT, keys[k]);
        d.flags = (k < 3u) ? CF_RESTART : 0u;
        cf_builder_define(b, &d);
    }
    while (pairs[n].key != NULL) {
        ++n;
    }
    cf_builder_memory(b, "mem", CF_RANK_USER_FILE, pairs, n);
    return b;
}

/* What needs a restart does under a name that the user picked, too (D-290); a name
   that comes takes its values, as a plain key does that had none. */
static void test_names_pin(void) {
    static const cf_pair first[]  = {{"srv.a.port", "1"},     {"srv.a.up.0.port", "1"},
                                     {"srv.a.up.count", "1"}, {"fixed.level", "1"},
                                     {"lab.x", "1"},          {NULL, NULL}};
    static const cf_pair second[] = {{"srv.a.port", "2"},     {"srv.a.up.0.port", "2"},
                                     {"srv.a.up.count", "1"}, {"fixed.level", "2"},
                                     {"lab.x", "2"},          {NULL, NULL}};
    static const cf_pair third[]  = {{"srv.a.port", "1"},     {"srv.a.up.0.port", "1"},
                                     {"srv.a.up.count", "1"}, {"fixed.level", "3"},
                                     {"srv.b.port", "7"},     {"lab.x", "1"},
                                     {"lab.y", "7"},          {NULL, NULL}};
    const cf_pair*       pairs    = first;
    cf_error             err      = CF_ERROR_INIT;
    char                 held[256];
    cf_config*           c;
    cf_live*             live =
        cf_live_open(CF_LIVE_MANUAL, live_names_build, NULL, &pairs, NULL, &err);

    check(live != NULL, "open names that need a restart");
    if (live == NULL) {
        return;
    }
    pairs = second;
    check(cf_live_reload(live, &err) == CF_LIVE_SWAPPED, "one change is live");
    c = cf_live_get(live);
    check(cf_get_int(c, "srv.a.port", 0) == 1 && cf_get_int(c, "lab.x", 0) == 1 &&
              cf_get_int(c, "srv.a.up.0.port", 0) == 1,
          "the others are held");
    check(cf_get_int(c, "fixed.level", 0) == 2, "and not what needs none");
    cf_config_free(c);
    held[0] = '\0';
    (void)cf_live_restarts(live, held, sizeof held);
    check(strstr(held, "srv.a.port\n") != NULL && strstr(held, "lab.x\n") != NULL &&
              strstr(held, "fixed.level") == NULL,
          "and are told");
    pairs = third;
    check(cf_live_reload(live, &err) == CF_LIVE_SWAPPED, "a name comes");
    c = cf_live_get(live);
    check(cf_get_int(c, "srv.b.port", 0) == 7 && cf_get_int(c, "lab.y", 0) == 7,
          "with its values");
    cf_config_free(c);
    held[0] = '\0';
    (void)cf_live_restarts(live, held, sizeof held);
    check(held[0] == '\0', "and nothing is held");
    cf_live_close(live);
}
#endif

static size_t g_fields = 2;

static cf_builder* live_fields_build(void* user) {
    const cf_pair* const* pairs = (const cf_pair* const*)user;
    cf_builder*           b     = cf_build(NULL);
    cf_builder_memory(b, "mem", CF_RANK_USER_FILE, *pairs, g_fields);
    return b;
}

/* A change is a change whatever bytes the values hold: here one value
   spells the end of its field and the whole of the next. */
static void test_change_across_fields(void) {
    static const cf_pair before[] = {{"a", "x"}, {"b", "y"}};
    static const cf_pair after[]  = {{"a", "x\036b\037text\037y"}};
    const cf_pair*       pairs    = before;
    cf_error             err      = CF_ERROR_INIT;
    cf_live*             live;

    g_fields = 2;
    live = cf_live_open(CF_LIVE_MANUAL, live_fields_build, NULL, &pairs, NULL, &err);
    check(live != NULL, "open two values");
    if (live == NULL) {
        return;
    }
    check(cf_live_reload(live, &err) == CF_LIVE_UNCHANGED, "the same two again");
    pairs    = after;
    g_fields = 1;
    check(cf_live_reload(live, &err) == CF_LIVE_SWAPPED &&
              cf_live_generation(live) == 2,
          "one key fewer is a change");
    cf_live_close(live);
}

/* Probation: what the program says about the snapshot it runs on. */
static int     g_healthy = 1;
static int     g_asked   = 0;
static char    g_last_event[64];
static char    g_last_message[CF_MESSAGE_MAX];
static cf_bool health(void* user, const cf_config* running, cf_error* err) {
    (void)user;
    ++g_asked;
    if (!g_healthy) {
        return cf_error_set(err, CF_E_POLICY, NULL, NULL, "upstream answered 503 at %s",
                            cf_get_text(running, "log.level", "?"));
    }
    return CF_TRUE;
}
static cf_u64 g_fp_previous, g_fp_now;
static void   remember(void* user, const cf_log_event* e) {
    (void)user;
    if (e->size >= sizeof *e) {
        g_fp_previous = e->previous;
        g_fp_now      = e->fingerprint;
    }
    if (strncmp(e->event, "reload-", 7) == 0 && strcmp(e->event, "reload") != 0) {
        const char* m = (e->message != NULL) ? e->message : "";
        strncpy(g_last_event, e->event, sizeof g_last_event - 1);
        strncpy(g_last_message, m, sizeof g_last_message - 1);
    }
}

static cf_live* open_probation(cf_live_mode mode, unsigned polls, cf_live_health_fn h) {
    cf_error        err = CF_ERROR_INIT;
    cf_live_options o   = CF_LIVE_OPTIONS_INIT;
    o.mode              = mode;
    o.build             = build;
    o.log               = remember;
    o.log_min           = CF_LOG_DEBUG;
    o.health            = h;
    o.probation         = polls;
    return cf_live_open_with(&o, &err);
}

static cf_live_status status_of(cf_live* l) {
    cf_live_status st;
    memset(&st, 0, sizeof st);
    st.size = sizeof st;
    (void)cf_live_status_get(l, &st);
    return st;
}

static void test_probation(void) {
    cf_error   err = CF_ERROR_INIT;
    cf_live*   l;
    char       buf[64];
    cf_config* held;
    cf_u64     fp_info, fp_debug;

    g_pairs   = g_info;
    g_healthy = 1;
    l         = open_probation(CF_LIVE_MANUAL, 3, health);
    check(l != NULL, "probation: opens");
    if (l == NULL) {
        return;
    }
    check(!status_of(l).probation && !cf_live_confirm(l) &&
              cf_live_rollback(l, NULL, &err) == CF_LIVE_FAILED &&
              err.code == CF_E_CAPABILITY,
          "the first snapshot is not on probation: nothing to roll back to");

    held    = cf_live_get(l);
    fp_info = cf_fingerprint(held);
    cf_config_free(held);
    g_pairs = g_debug;
    check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED && status_of(l).probation,
          "a swap starts a probation");
    held     = cf_live_get(l);
    fp_debug = cf_fingerprint(held);
    cf_config_free(held);
    check(fp_info != fp_debug && g_fp_previous == fp_info && g_fp_now == fp_debug,
          "the reload's log event names the fingerprints before and after");
    check(cf_live_rollback(l, "the pool did not connect", &err) == CF_LIVE_ROLLED_BACK,
          "a rollback");
    check(g_fp_previous == fp_debug && g_fp_now == fp_info,
          "and a rollback's, the other way round");
    check(strcmp(level(l, buf, sizeof buf), "info") == 0 && cf_live_generation(l) == 3,
          "readers have the snapshot before, as a new generation");
    check(strcmp(g_last_event, "reload-rolled-back") == 0 &&
              strstr(g_last_message, "the pool did not connect") != NULL,
          "logged, with the reason");
    {
        cf_live_status st = status_of(l);
        check(st.rollbacks == 1 && !st.probation && st.last == CF_LIVE_ROLLED_BACK &&
                  st.failures == 0,
              "the status counts it, and it is no failure");
    }
    check(cf_live_rollback(l, NULL, &err) == CF_LIVE_FAILED &&
              status_of(l).rollbacks == 1,
          "a second rollback has nothing to go back to");

    check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED &&
              strcmp(level(l, buf, sizeof buf), "debug") == 0,
          "a reload asked for is a retry, and may swap the same values in again");
    g_asked = 0;
    check(cf_live_poll(l, &err) == CF_LIVE_UNCHANGED && status_of(l).probation &&
              cf_live_poll(l, &err) == CF_LIVE_UNCHANGED && status_of(l).probation,
          "healthy polls keep it on probation until the count is done");
    check(cf_live_poll(l, &err) == CF_LIVE_UNCHANGED && !status_of(l).probation &&
              g_asked == 3 && strcmp(g_last_event, "reload-confirmed") == 0,
          "the last of them confirms it, a MANUAL program's polls too");
    check(cf_live_rollback(l, NULL, &err) == CF_LIVE_FAILED,
          "and a confirmed snapshot is not rolled back");

    g_pairs   = g_trace;
    g_healthy = 0;
    check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED && g_fp_previous == fp_debug,
          "another swap, whose event names the one it replaced");
    check(cf_live_poll(l, &err) == CF_LIVE_ROLLED_BACK &&
              strcmp(level(l, buf, sizeof buf), "debug") == 0,
          "a health function that says no rolls it back at the next poll");
    check(strstr(g_last_message, "503 at trace") != NULL,
          "with the health function's reason, about the snapshot it ran on");
    g_healthy = 1;

    g_pairs = g_info;
    check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED && g_fp_previous == fp_debug,
          "a swap on probation, from the snapshot the health check kept");
    g_pairs = g_trace;
    check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED, "and another within it");
    check(cf_live_rollback(l, NULL, &err) == CF_LIVE_ROLLED_BACK &&
              strcmp(level(l, buf, sizeof buf), "debug") == 0,
          "rolls back to the last confirmed, not the one in between");

    g_pairs = g_info;
    check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED && cf_live_confirm(l) &&
              !status_of(l).probation && strcmp(g_last_event, "reload-confirmed") == 0,
          "cf_live_confirm ends it early");
    cf_live_close(l);

    /* Off unless asked for, and an options struct from 1.0 never is. */
    g_pairs = g_info;
    l       = open_probation(CF_LIVE_MANUAL, 0, health);
    g_pairs = g_debug;
    check(l != NULL && cf_live_reload(l, &err) == CF_LIVE_SWAPPED &&
              !status_of(l).probation &&
              cf_live_rollback(l, NULL, &err) == CF_LIVE_FAILED,
          "probation 0 keeps nothing");
    cf_live_close(l);
    {
        cf_live_options o = CF_LIVE_OPTIONS_INIT;
        o.build           = build;
        o.probation       = 5;
        o.size            = offsetof(cf_live_options, health);
        g_pairs           = g_info;
        l                 = cf_live_open_with(&o, &err);
        g_pairs           = g_debug;
        check(l != NULL && cf_live_reload(l, &err) == CF_LIVE_SWAPPED &&
                  !status_of(l).probation,
              "options of 1.0's size: the members after them are not read");
        cf_live_close(l);
    }

    /* APPROVE: the approval is the swap that goes on probation. */
    g_pairs = g_info;
    l       = open_probation(CF_LIVE_APPROVE, 1, NULL);
    g_pairs = g_debug;
    check(l != NULL && cf_live_reload(l, &err) == CF_LIVE_PENDING &&
              !status_of(l).probation && cf_live_approve(l, &err) == CF_LIVE_SWAPPED &&
              status_of(l).probation,
          "approve: the approved swap is on probation");
    check(cf_live_rollback(l, NULL, &err) == CF_LIVE_ROLLED_BACK &&
              strcmp(level(l, buf, sizeof buf), "info") == 0,
          "and can be rolled back");
    {
        static unsigned char short_st[sizeof(cf_live_status) + 8];
        cf_live_status*      st = (cf_live_status*)(void*)short_st;
        memset(short_st, 0xA5, sizeof short_st);
        st->size = offsetof(cf_live_status, rollbacks);
        check(cf_live_status_get(l, st) && st->generation == 3 &&
                  short_st[offsetof(cf_live_status, rollbacks)] == 0xA5,
              "a status of 1.0's size gets 1.0's members and nothing past them");
    }
    cf_live_close(l);
}

/* After a rollback the file still holds what was rolled back from: a
   poll must not build it and swap it in again. */
static void test_probation_file(void) {
    cf_error err = CF_ERROR_INIT;
    cf_live* l;
    char     buf[64];

    if (!cf_has_feature("ini")) {
        return;
    }
    check(spill("cf_probation.ini", "[log]\nlevel = info\n"), "wrote the file");
    g_file = "cf_probation.ini";
    l      = open_probation(CF_LIVE_AUTO, 2, NULL);
    check(l != NULL, "probation: auto opens on a file");
    if (l == NULL) {
        g_file = NULL;
        return;
    }
    check(spill("cf_probation.ini", "[log]\nlevel = debug\n"), "changed the file");
    check(cf_live_poll(l, &err) == CF_LIVE_SWAPPED, "a poll swaps");
    check(cf_live_rollback(l, "errors doubled", &err) == CF_LIVE_ROLLED_BACK,
          "rolled back");
    check(cf_live_poll(l, &err) == CF_LIVE_UNCHANGED &&
              strcmp(level(l, buf, sizeof buf), "info") == 0,
          "the unchanged file does not bring it back");
    check(spill("cf_probation.ini", "; touched\n[log]\nlevel = debug\n"),
          "touched it, the same values");
    check(cf_live_poll(l, &err) == CF_LIVE_UNCHANGED &&
              strcmp(level(l, buf, sizeof buf), "info") == 0 &&
              cf_live_generation(l) == 3,
          "nor do the same values written again");
    check(spill("cf_probation.ini", "[log]\nlevel = warn\n"), "a real change");
    check(cf_live_poll(l, &err) == CF_LIVE_SWAPPED &&
              strcmp(level(l, buf, sizeof buf), "warn") == 0,
          "is swapped in, on probation again");
    cf_live_close(l);
    g_file = NULL;
    remove("cf_probation.ini");
}

/* A change settles before it is read (settle, 1.3): two polls after it
   is seen, and the second write of a burst is the one read. */
static void test_settle(void) {
    cf_error        err = CF_ERROR_INIT;
    cf_live_options o   = CF_LIVE_OPTIONS_INIT;
    cf_live*        l;
    char            buf[64];

    if (!cf_has_feature("ini")) {
        return;
    }
    check(spill("cf_settle.ini", "[log]\nlevel = info\n"), "wrote the file");
    g_file   = "cf_settle.ini";
    o.mode   = CF_LIVE_AUTO;
    o.build  = build;
    o.settle = 2;
    l        = cf_live_open_with(&o, &err);
    check(l != NULL, "settle: opens on a file");
    if (l == NULL) {
        g_file = NULL;
        return;
    }
    check(spill("cf_settle.ini", "[log]\nlevel = debug\n"),
          "the first write of a burst");
    check(cf_live_poll(l, &err) == CF_LIVE_UNCHANGED,
          "a change seen is left to settle");
    check(spill("cf_settle.ini", "[log]\nlevel = warn  \n"), "the second");
    check(cf_live_poll(l, &err) == CF_LIVE_UNCHANGED, "still settling");
    check(cf_live_poll(l, &err) == CF_LIVE_SWAPPED, "then read, once");
    check(strcmp(level(l, buf, sizeof buf), "warn") == 0,
          "as the burst left it, not half-way");
    check(cf_live_poll(l, &err) == CF_LIVE_UNCHANGED, "and not read again");
    cf_live_close(l);

    /* A caller whose struct ends at `probation` has padding there, not
       `settle`: whatever it holds is not one. */
    o.size = offsetof(cf_live_options, swapped);
    l      = cf_live_open_with(&o, &err);
    check(l != NULL, "settle: opens for an older caller");
    check(spill("cf_settle.ini", "[log]\nlevel = info\n"), "a change");
    check(cf_live_poll(l, &err) == CF_LIVE_SWAPPED, "is read when it is seen");
    cf_live_close(l);
    g_file = NULL;
    remove("cf_settle.ini");
}

/* Y-12, D-194: what the program's `swapped` function saw. */
struct swap_log {
    cf_live*       live;
    unsigned       calls;
    cf_u64         generation;
    cf_u64         inside; /* cf_live_generation(live), read inside the call */
    char           next_level[16];
    char           prev_level[16]; /* "-" when prev was NULL */
    int            reenter;
    int            take;  /* take a snapshot with cf_live_get, once */
    cf_config*     owned; /* what it took */
    cf_live_result reentry;
    cf_error       reentry_err;
};

static void on_swapped(void* user, cf_u64 generation, const cf_config* prev,
                       const cf_config* next) {
    struct swap_log* s = (struct swap_log*)user;
    ++s->calls;
    s->generation = generation;
    s->inside     = cf_live_generation(s->live);
    strncpy(s->next_level, cf_get_text(next, "log.level", "?"),
            sizeof s->next_level - 1);
    strncpy(s->prev_level, (prev != NULL) ? cf_get_text(prev, "log.level", "?") : "-",
            sizeof s->prev_level - 1);
    if (s->take && s->owned == NULL) {
        s->owned = cf_live_get(s->live);
    }
    if (s->reenter) {
        s->reentry = cf_live_reload(s->live, &s->reentry_err);
    }
}

static cf_live* open_swapped(cf_live_mode mode, struct swap_log* s, size_t size) {
    cf_error        err = CF_ERROR_INIT;
    cf_live_options o   = CF_LIVE_OPTIONS_INIT;
    cf_live*        l;

    memset(s, 0, sizeof *s);
    o.size         = size;
    o.mode         = mode;
    o.build        = build;
    o.probation    = 3;
    o.swapped      = on_swapped;
    o.swapped_user = s;
    g_pairs        = g_info;
    l              = cf_live_open_with(&o, &err);
    s->live        = l;
    return l;
}

static void test_swapped(void) {
    cf_error        err = CF_ERROR_INIT;
    struct swap_log s;
    cf_live*        l;
    cf_u64          gen;

    l = open_swapped(CF_LIVE_MANUAL, &s, sizeof(cf_live_options));
    check(l != NULL && s.calls == 0, "swapped: opens, the first snapshot is no swap");
    if (l == NULL) {
        return;
    }
    g_pairs = g_debug;
    s.take  = 1;
    check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED && s.calls == 1,
          "swapped: a changing reload calls it once");
    check(strcmp(s.next_level, "debug") == 0 && strcmp(s.prev_level, "info") == 0,
          "swapped: next is the new snapshot, prev the old");
    check(s.generation == 2 && s.inside == cf_live_generation(l),
          "swapped: the generation is the new one, and readable inside");
    check(cf_live_reload(l, &err) == CF_LIVE_UNCHANGED && s.calls == 1,
          "swapped: a reload that finds the same values does not call it");

    gen = cf_live_generation(l);
    check(cf_live_rollback(l, "swapped test", &err) == CF_LIVE_ROLLED_BACK,
          "swapped: probation, a rollback");
    check(s.calls == 2 && s.generation == gen + 1 &&
              s.inside == cf_live_generation(l) && s.generation == s.inside,
          "swapped: a rollback calls it, with the generation it made");
    check(strcmp(s.next_level, "info") == 0 && strcmp(s.prev_level, "debug") == 0,
          "swapped: next shows the old value again, prev the new");
    check(s.owned != NULL &&
              strcmp(cf_get_text(s.owned, "log.level", "?"), "debug") == 0,
          "swapped: a snapshot taken with cf_live_get inside outlives the call");
    cf_config_free(s.owned);
    s.owned = NULL;
    s.take  = 0;

    s.reenter = 1;
    g_pairs   = g_trace;
    check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED && s.calls == 3 &&
              s.reentry == CF_LIVE_FAILED && s.reentry_err.code == CF_E_POLICY,
          "swapped: a call back into reload is refused with CF_E_POLICY");
    cf_live_close(l);

    l       = open_swapped(CF_LIVE_APPROVE, &s, sizeof(cf_live_options));
    g_pairs = g_debug;
    check(cf_live_reload(l, &err) == CF_LIVE_PENDING && s.calls == 0,
          "swapped: a pending change makes no call");
    check(cf_live_approve(l, &err) == CF_LIVE_SWAPPED && s.calls == 1 &&
              strcmp(s.next_level, "debug") == 0,
          "swapped: approving makes one");
    cf_live_close(l);

    /* A 1.0 caller's size does not reach the members. */
    l       = open_swapped(CF_LIVE_MANUAL, &s, offsetof(cf_live_options, health));
    g_pairs = g_debug;
    check(l != NULL && cf_live_reload(l, &err) == CF_LIVE_SWAPPED && s.calls == 0,
          "swapped: a size below the members never calls it");
    cf_live_close(l);
}

#if defined(CF_TEST_PTHREADS) && !defined(CF_SINGLE_THREADED)
/* The generation is read without the lock (D-192). What it counts is
   tested here, from one thread, and then that four threads reading it
   during reloads never see it go back. */
static void* gen_reader(void* arg) {
    int*   backwards = (int*)arg;
    cf_u64 last      = 0;
    int    i;
    for (i = 0; i < 100000; ++i) {
        cf_u64 g = cf_live_generation(g_shared);
        if (g < last) {
            *backwards = 1;
        }
        last = g;
    }
    return NULL;
}

static void test_generation_lockfree(void) {
    cf_error  err = CF_ERROR_INIT;
    cf_live*  l;
    cf_u64    g0;
    pthread_t t[4];
    int       backwards[4] = {0, 0, 0, 0};
    int       i, started = 0, went_backwards = 0;

    g_pairs = g_info;
    l       = cf_live_open(CF_LIVE_MANUAL, build, NULL, NULL, NULL, &err);
    check(l != NULL, "generation: opens");
    if (l == NULL) {
        return;
    }
    g0 = cf_live_generation(l);
    check(g0 == 1 && cf_live_generation(l) == g0,
          "generation: 1 after open, and steady");
    g_pairs = g_debug;
    check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED && cf_live_generation(l) == g0 + 1,
          "generation: a reload that changes a value is one more");
    check(cf_live_reload(l, &err) == CF_LIVE_UNCHANGED &&
              cf_live_generation(l) == g0 + 1,
          "generation: the same values leave it");
    cf_live_close(l);

    g_pairs = g_info;
    l       = cf_live_open(CF_LIVE_APPROVE, build, NULL, NULL, NULL, &err);
    check(l != NULL, "generation: approve opens");
    if (l == NULL) {
        return;
    }
    g0      = cf_live_generation(l);
    g_pairs = g_debug;
    check(cf_live_reload(l, &err) == CF_LIVE_PENDING && cf_live_generation(l) == g0,
          "generation: pending leaves it");
    check(cf_live_approve(l, &err) == CF_LIVE_SWAPPED &&
              cf_live_generation(l) == g0 + 1,
          "generation: approving adds one");
    cf_live_close(l);

    /* A rollback is a swap readers can see: it counts, as a swap does. */
    g_pairs = g_info;
    l       = open_probation(CF_LIVE_MANUAL, 3, NULL);
    check(l != NULL, "generation: probation opens");
    if (l != NULL) {
        g0      = cf_live_generation(l);
        g_pairs = g_debug;
        check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED &&
                  cf_live_generation(l) == g0 + 1 &&
                  cf_live_rollback(l, NULL, &err) == CF_LIVE_ROLLED_BACK &&
                  cf_live_generation(l) == g0 + 2,
              "generation: a rollback is one more");
        cf_live_close(l);
    }

    g_pairs  = g_info;
    g_shared = cf_live_open(CF_LIVE_MANUAL, build, NULL, NULL, NULL, &err);
    check(g_shared != NULL, "generation: threads open");
    if (g_shared == NULL) {
        return;
    }
    g0 = cf_live_generation(g_shared);
    for (i = 0; i < 4; ++i) {
        if (pthread_create(&t[started], NULL, gen_reader, &backwards[started]) == 0) {
            ++started;
        }
    }
    for (i = 0; i < 20; ++i) {
        g_pairs = (i % 2 == 0) ? g_debug : g_info;
        (void)cf_live_reload(g_shared, &err);
    }
    for (i = 0; i < started; ++i) {
        pthread_join(t[i], NULL);
        went_backwards |= backwards[i];
    }
    check(started == 4 && went_backwards == 0, "generation: never seen to go back");
    check(cf_live_generation(g_shared) == g0 + 20,
          "generation: and 20 reloads counted");
    cf_live_close(g_shared);
}
#endif

/* A build without the driver says so, and its calls do nothing. */
static int without_live(void) {
    cf_error        err = CF_ERROR_INIT;
    cf_live_options o   = CF_LIVE_OPTIONS_INIT;
    cf_live_status  st;
    char            buf[4] = "x";

    check(cf_live_open_with(&o, &err) == NULL && err.code == CF_E_CAPABILITY,
          "no driver in this build");
    has(err.message, "CF_WITH_LIVE", "the option is named");
    check(cf_live_poll(NULL, &err) == CF_LIVE_FAILED &&
              cf_live_commit(NULL, NULL, NULL, &err) == CF_LIVE_FAILED &&
              cf_live_reader_open(NULL, &err) == NULL,
          "nothing to drive");
    memset(&st, 0, sizeof st);
    st.size = sizeof st;
    check(cf_live_get(NULL) == NULL && cf_live_generation(NULL) == 0u &&
              !cf_live_status_get(NULL, &st) &&
              cf_live_restarts(NULL, buf, sizeof buf) == 0u && buf[0] == '\0',
          "and nothing to read");
    cf_live_reject(NULL);
    cf_live_reader_close(NULL);
    cf_live_close(NULL);
    return cf_test_done();
}

/* A list of tables with a member that needs a restart is kept whole. */
static cf_builder* build_tables(void* user) {
    cf_builder* b = cf_build(NULL);

    (void)user;
    cf_builder_memory(b, "mem", CF_RANK_USER_FILE, g_pairs, g_npairs);
    cf_builder_int(b, "up.*.port", 80, 1, 65535, CF_RESTART);
    cf_builder_text(b, "up.*.host", "", 0);
    cf_builder_text(b, "up.*.note", "", CF_RESTART);
    return b;
}

typedef char one_rank_for_a_default[(CFI_DEFAULT_RANK == CF_RANK_DEFAULT) ? 1 : -1];

static void test_tables(void) {
    static const cf_pair one[]  = {{"up.0.host", "a"}, {"up.count", "1"}};
    static const cf_pair name[] = {{"up.0.host", "b"}, {"up.count", "1"}};
    static const cf_pair two[]  = {
        {"up.0.host", "c"}, {"up.1.port", "9"}, {"up.count", "2"}};
    static const cf_pair none[] = {{"up.count", "0"}};
    cf_error             err    = CF_ERROR_INIT;
    cf_live*             l;
    cf_config*           c;

    g_pairs  = one;
    g_npairs = 2;
    l        = cf_live_open(CF_LIVE_MANUAL, build_tables, NULL, NULL, NULL, &err);
    check(l != NULL, "a list of tables, live");
    if (l == NULL) {
        return;
    }
    g_pairs = name;
    check(cf_live_reload(l, &err) == CF_LIVE_SWAPPED, "a member changes");
    c = cf_live_get(l);
    check(strcmp(cf_get_text(c, "up.0.host", ""), "b") == 0, "which needs no restart");
    cf_config_free(c);

    g_pairs  = two;
    g_npairs = 3;
    check(cf_live_reload(l, &err) != CF_LIVE_FAILED, "a second table");
    c = cf_live_get(l);
    check(cf_get_int(c, "up.count", 0) == 1 && !cf_has(c, "up.1.port") &&
              strcmp(cf_get_text(c, "up.0.host", ""), "b") == 0,
          "waits, and the list is the running one whole");
    cf_config_free(c);

    g_pairs  = none;
    g_npairs = 1;
    check(cf_live_reload(l, &err) != CF_LIVE_FAILED, "no table");
    c = cf_live_get(l);
    check(cf_get_int(c, "up.count", 0) == 1 && cf_get_int(c, "up.0.port", 0) == 80,
          "waits too");
    cf_config_free(c);
    cf_live_close(l);
    g_pairs = g_info;
    cf_error_clear(&err);
}

int main(void) {
    if (!cf_has_feature("live")) {
        return without_live();
    }
    if (cf_has_feature("members")) {
        test_tables();
    }
    test_swapped();
    if (can_stamp()) {
        test_settle();
    } else {
        puts("skipped: no file stamps");
    }
    test_probation();
    if (can_stamp()) {
        test_probation_file();
    } else {
        puts("skipped: no file stamps");
    }
    test_options();
    test_options_init();
    test_auto_and_manual();
    test_literal_pin();
#if CF_WITH_MEMBERS
    test_names_pin();
#endif
    test_refused_reference_kept();
    test_change_across_fields();
    test_approve();
    if (can_stamp()) {
        test_poll();
    } else {
        puts("skipped: no file stamps");
    }
#if defined(CF_TEST_SYMLINKS)
    if (can_stamp()) {
        test_configmap();
    } else {
        puts("skipped: no file stamps");
    }
#endif
    test_nothing();
    test_second_driver();
#if defined(CF_TEST_PTHREADS) && !defined(CF_SINGLE_THREADED)
    test_second_driver_thread();
    test_threads();
    test_generation_lockfree();
#endif
    return cf_test_done();
}
