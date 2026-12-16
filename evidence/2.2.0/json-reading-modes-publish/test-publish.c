#define _POSIX_C_SOURCE 200809L
#include "configforge/configforge.h"
#include "configforge/cf_alloc.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

cf_bool cfi_hybrid_live_get(const cf_config*, unsigned, cf_i64*);

enum { READERS = 4, SWAPS = 180 };
typedef struct driver {
    const char*  path;
    const char*  rewrite_after_build;
    cf_allocator allocator;
    int          fail_alloc;
    int          veto;
    unsigned     port_flags;
} driver;
typedef struct run {
    cf_live*        live;
    pthread_mutex_t mutex;
    pthread_cond_t  ready;
    unsigned        entered;
    int             done;
} run;
typedef struct reader {
    run*          r;
    unsigned long cycles;
    int           failed;
} reader;

#define CHECK(x)                                                                       \
    do {                                                                               \
        if (!(x)) {                                                                    \
            fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                     \
            abort();                                                                   \
        }                                                                              \
    } while (0)

static void write_text(const char* path, const char* s) {
    FILE*  f = fopen(path, "wb");
    size_t n = strlen(s);
    CHECK(f != NULL && fwrite(s, 1, n, f) == n && fclose(f) == 0);
}
static void write_pair(const char* path, int id) {
    char text[128];
    cf_fmt(text, sizeof text,
           "{\"server\":{\"port\":%d,\"workers\":%d,\"timeout_ms\":%d}}", id,
           id % 80 + 1, id * 7);
    write_text(path, text);
}
static void* allocate(void* user, size_t n) {
    return ((driver*)user)->fail_alloc ? NULL : malloc(n);
}
static void release(void* user, void* p) {
    (void)user;
    free(p);
}

static cf_builder* build(void* user) {
    driver*     d = (driver*)user;
    cf_builder* b = cf_build(&d->allocator);
    if (b != NULL) {
        (void)cf_builder_int(b, "server.port", 8080, 1, 65535, d->port_flags);
        (void)cf_builder_int(b, "server.workers", 1, 1, 128, 0);
        (void)cf_builder_int(b, "server.timeout_ms", 1, 1, 655350, 0);
        (void)cf_builder_file(b, "fixture", CF_RANK_USER_FILE, d->path, NULL, 0);
    }
    return b;
}
static cf_bool validate(void* user, const cf_config* old, const cf_config* next,
                        cf_error* e) {
    driver* d = (driver*)user;
    (void)old;
    (void)next;
    (void)e;
    if (d->rewrite_after_build != NULL) {
        write_text(d->path, d->rewrite_after_build);
        d->rewrite_after_build = NULL;
    }
    return d->veto ? CF_FALSE : CF_TRUE;
}
static cf_live* start(driver* d, cf_live_mode mode, unsigned probation, cf_error* e) {
    cf_live_options o = CF_LIVE_OPTIONS_INIT;
    o.mode            = mode;
    o.build           = build;
    o.build_user      = d;
    o.check           = validate;
    o.check_user      = d;
    o.probation       = probation;
    return cf_live_open_with(&o, e);
}
static int matches(const cf_config* c, cf_i64 p, cf_i64 w, cf_i64 t) {
    cf_i64 a, b, d;
    return c != NULL && cfi_hybrid_live_get(c, 0, &a) && a == p &&
           cf_get_int(c, "server.port", 0) == p && cfi_hybrid_live_get(c, 1, &b) &&
           b == w && cf_get_int(c, "server.workers", 0) == w &&
           cfi_hybrid_live_get(c, 2, &d) && d == t &&
           cf_get_int(c, "server.timeout_ms", 0) == t && !cfi_hybrid_live_get(c, 3, &d);
}
static int consistent(const cf_config* c) {
    cf_i64 port = cf_get_int(c, "server.port", 0);
    return port >= 2000 && port <= 2000 + SWAPS &&
           matches(c, port, port % 80 + 1, port * 7);
}
static void* read_loop(void* p) {
    reader*    rd  = (reader*)p;
    run*       r   = rd->r;
    cf_config* pin = cf_live_get(r->live);
    int        done;
    if (!matches(pin, 2000, 1, 14000))
        rd->failed = 1;
    CHECK(pthread_mutex_lock(&r->mutex) == 0);
    ++r->entered;
    CHECK(pthread_cond_signal(&r->ready) == 0);
    CHECK(pthread_mutex_unlock(&r->mutex) == 0);
    do {
        cf_config* c = cf_live_get(r->live);
        if (!consistent(c))
            rd->failed = 1;
        ++rd->cycles;
        cf_config_free(c);
        CHECK(pthread_mutex_lock(&r->mutex) == 0);
        done = r->done;
        CHECK(pthread_mutex_unlock(&r->mutex) == 0);
    } while (!done);
    {
        cf_config* last = cf_live_get(r->live);
        if (!matches(last, 2000 + SWAPS, (2000 + SWAPS) % 80 + 1, (2000 + SWAPS) * 7))
            rd->failed = 1;
        cf_config_free(last);
    }
    if (!matches(pin, 2000, 1, 14000))
        rd->failed = 1;
    cf_config_free(pin);
    return NULL;
}

static void stress(driver* d, cf_error* e) {
    run           r;
    pthread_t     threads[READERS];
    reader        readers[READERS];
    unsigned      i;
    unsigned long checks = 0;

    memset(&r, 0, sizeof r);
    CHECK(pthread_mutex_init(&r.mutex, NULL) == 0);
    CHECK(pthread_cond_init(&r.ready, NULL) == 0);
    write_pair(d->path, 2000);
    r.live = start(d, CF_LIVE_MANUAL, 0, e);
    CHECK(r.live != NULL);
    for (i = 0; i < READERS; ++i) {
        readers[i].r      = &r;
        readers[i].cycles = 0;
        readers[i].failed = 0;
        CHECK(pthread_create(&threads[i], NULL, read_loop, &readers[i]) == 0);
    }
    CHECK(pthread_mutex_lock(&r.mutex) == 0);
    while (r.entered < READERS)
        CHECK(pthread_cond_wait(&r.ready, &r.mutex) == 0);
    CHECK(pthread_mutex_unlock(&r.mutex) == 0);
    for (i = 1; i <= SWAPS; ++i) {
        write_pair(d->path, 2000 + (int)i);
        CHECK(cf_live_reload(r.live, e) == CF_LIVE_SWAPPED);
    }
    CHECK(pthread_mutex_lock(&r.mutex) == 0);
    r.done = 1;
    CHECK(pthread_mutex_unlock(&r.mutex) == 0);
    for (i = 0; i < READERS; ++i) {
        CHECK(pthread_join(threads[i], NULL) == 0);
        CHECK(!readers[i].failed && readers[i].cycles > 0);
        checks += readers[i].cycles;
    }
    cf_live_close(r.live);
    CHECK(pthread_mutex_destroy(&r.mutex) == 0);
    CHECK(pthread_cond_destroy(&r.ready) == 0);
    printf("four readers, %u publications, %lu consistent read cycles\n",
           (unsigned)SWAPS, checks);
}
int main(int argc, char** argv) {
    driver           d;
    cf_error         e = CF_ERROR_INIT;
    cf_live*         live;
    const cf_config* pending;
    cf_config *      old, *cur, *newer;
    cf_u64           gen;
    CHECK(argc == 2);
    memset(&d, 0, sizeof d);
    d.path              = argv[1];
    d.allocator.alloc   = allocate;
    d.allocator.release = release;
    d.allocator.ctx     = &d;

    write_pair(d.path, 7200);
    live = start(&d, CF_LIVE_MANUAL, 0, &e);
    CHECK(live != NULL);
    old = cf_live_get(live);
    CHECK(matches(old, 7200, 1, 50400));
    gen = cf_live_generation(live);
    write_text(d.path,
               "{\"server\":{ \"port\": 7200,\"workers\":1,\"timeout_ms\":50400}}");
    CHECK(cf_live_reload(live, &e) == CF_LIVE_UNCHANGED &&
          cf_live_generation(live) == gen);
    cur = cf_live_get(live);
    CHECK(cur != old && matches(cur, 7200, 1, 50400));
    write_text(d.path, "{\"server\":{\"port\":7300,}}");
    CHECK(cf_live_reload(live, &e) == CF_LIVE_FAILED);
    write_pair(d.path, 7300);
    d.fail_alloc = 1;
    CHECK(cf_live_reload(live, &e) == CF_LIVE_FAILED);
    d.fail_alloc = 0;
    d.veto       = 1;
    CHECK(cf_live_reload(live, &e) == CF_LIVE_FAILED);
    d.veto = 0;
    newer  = cf_live_get(live);
    CHECK(newer == cur && matches(newer, 7200, 1, 50400));
    cf_config_free(newer);
    d.rewrite_after_build =
        "{\"server\":{\"port\":7400,\"workers\":41,\"timeout_ms\":51800}}";
    CHECK(cf_live_reload(live, &e) == CF_LIVE_SWAPPED);
    newer = cf_live_get(live);
    CHECK(matches(newer, 7300, 21, 51100));
    CHECK(cf_live_reload(live, &e) == CF_LIVE_SWAPPED);
    cf_config_free(cur);
    cur = cf_live_get(live);
    CHECK(matches(cur, 7400, 41, 51800));
    cf_live_close(live);
    CHECK(matches(old, 7200, 1, 50400) && matches(newer, 7300, 21, 51100));
    cf_config_free(old);
    cf_config_free(cur);
    cf_config_free(newer);

    d.port_flags = CF_RESTART;
    write_pair(d.path, 7200);
    live = start(&d, CF_LIVE_APPROVE, 5, &e);
    CHECK(live != NULL);
    old = cf_live_get(live);
    write_pair(d.path, 7300);
    CHECK(cf_live_reload(live, &e) == CF_LIVE_PENDING);
    pending = cf_live_pending(live);
    CHECK(pending != old && matches(pending, 7200, 21, 51100));
    cur = cf_live_get(live);
    CHECK(cur == old && matches(cur, 7200, 1, 50400));
    cf_config_free(cur);
    CHECK(cf_live_approve(live, &e) == CF_LIVE_SWAPPED);
    newer = cf_live_get(live);
    CHECK(pending == newer && matches(newer, 7200, 21, 51100));
    CHECK(cf_live_rollback(live, "pilot test", &e) == CF_LIVE_ROLLED_BACK);
    cur = cf_live_get(live);
    CHECK(cur == old && matches(cur, 7200, 1, 50400) &&
          matches(newer, 7200, 21, 51100));
    cf_live_close(live);
    cf_config_free(old);
    cf_config_free(cur);
    cf_config_free(newer);
    d.port_flags = 0;
    stress(&d, &e);
    cf_error_clear(&e);
    CHECK(remove(d.path) == 0);
    puts("quiet swap, invalid input, allocator failure, veto, no reopen, approval, "
         "restart policy and rollback passed");
    return 0;
}
