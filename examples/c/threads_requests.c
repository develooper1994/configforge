/* One request takes one live snapshot, even while its owner reloads. */
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>

#if defined(CF_EXAMPLE_PTHREADS)
#include <configforge/configforge.h>

#include <pthread.h>
#include <sched.h>
#include <string.h>

#define RELOADS 20
#define READERS 4

typedef struct settings {
    cf_pair pairs[2];
    char    port[6];
} settings;

typedef struct reader {
    cf_live* live;
    int      ok;
} reader;

static cf_builder* build(void* user) {
    settings*   s = (settings*)user;
    cf_builder* b = cf_build(NULL);

    /* Only the owner thread prepares the source pairs for a reload. */
    s->pairs[0].value = s->port;
    cf_builder_int(b, "server.port", 8000, 1, 65535, 0);
    cf_builder_text(b, "log.level", "info", 0);
    cf_builder_memory(b, "settings", CF_RANK_USER_FILE, s->pairs, 2);
    return b;
}

static void* request_loop(void* arg) {
    reader* r = (reader*)arg;
    int     i;
    r->ok = 1;
    for (i = 0; i < 1000; ++i) {
        cf_config*  cfg   = cf_live_get(r->live);
        cf_i64      port  = cf_get_int(cfg, "server.port", 0);
        const char* level = cf_get_text(cfg, "log.level", "");
        /* Both readings came from the same generation, or the pair
           would sometimes disagree while a reload changes both keys. */
        if (port < 8000 || port > 8000 + RELOADS ||
            strcmp(level, (port % 2 == 0) ? "info" : "debug") != 0) {
            r->ok = 0;
        }
        cf_config_free(cfg);
        (void)sched_yield();
    }
    return NULL;
}

int main(void) {
    cf_error  err = CF_ERROR_INIT;
    settings  s   = {{{"server.port", NULL}, {"log.level", "info"}}, "8000"};
    pthread_t threads[READERS];
    reader    readers[READERS];
    int       started = 0;
    int       i;
    int       ok = 1;
    cf_live*  live;

    live = cf_live_open(CF_LIVE_MANUAL, build, NULL, &s, NULL, &err);
    if (live == NULL) {
        return 1;
    }
    for (i = 0; i < READERS; ++i) {
        readers[i].live = live;
        if (pthread_create(&threads[i], NULL, request_loop, &readers[i]) != 0) {
            ok = 0;
            break;
        }
        ++started;
    }
    for (i = 1; ok && i <= RELOADS; ++i) {
        /* All ports in this example are four digits. */
        sprintf(s.port, "%d", 8000 + i);
        s.pairs[1].value = (i % 2 == 0) ? "info" : "debug";
        if (cf_live_reload(live, &err) != CF_LIVE_SWAPPED) {
            ok = 0;
        }
        (void)sched_yield();
    }
    for (i = 0; i < started; ++i) {
        if (pthread_join(threads[i], NULL) != 0) {
            /* Do not free a handle or reader state another thread might use. */
            return 1;
        }
        if (!readers[i].ok) {
            ok = 0;
        }
    }
    cf_live_close(live);
    if (!ok) {
        return 1;
    }
    puts("readers saw only whole snapshots");
    return 0;
}
#else
int main(void) {
    puts("skipped: no POSIX threads");
    return 0;
}
#endif
