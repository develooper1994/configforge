/*
 * test_busy.c - what a write does when another writer holds the file or the
 * store (Y-4, D-188): the lock a file source is given is taken for the write
 * and given back after it, the wait is the source's, else the
 * configuration's, else the locker's, and past it the write is CF_E_BUSY
 * with the file as it was.
 */

#include <configforge/configforge.h>
#include <configforge/cf_lock.h>
#include <configforge/cf_platform_file.h>

#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "cf_test.h"

/* CF_PLATFORM_NONE is 0 or 1 (cf_platform_file.h): a build with no files
   refuses the write before it asks for a lock (test_writefile.c). */
#if CF_WITH_WRITEBACK && CF_WITH_JSON &&                                               \
    !(defined(CF_PLATFORM_NONE) && CF_PLATFORM_NONE)
#define FILE_TESTS 1
#else
#define FILE_TESTS 0
#endif

#if CF_WITH_SQLITE || FILE_TESTS
/* "port" as `port` into `source`. */
static cf_bool write_port(const cf_config* c, const char* source, cf_i64 port,
                          cf_error* err) {
    cf_write_item item;

    memset(&item, 0, sizeof item);
    item.key = "port";
    item.op  = CF_WRITE_SET;
    cf_value_int(&item.value, port);
    return cf_write(c, source, &item, 1, "t", err);
}

#endif

#if FILE_TESTS

#define FILE_NAME "cf_bz.json"

/* A locker that says what it was asked. */
typedef struct seen {
    int           taken;
    int           given;
    unsigned long wait_ms;
    cf_bool       refuse;
    char          path[64];
} seen;

static cf_bool seen_take(const cf_locker* self, cf_lock* held, const char* path,
                         unsigned long wait_ms, cf_error* err) {
    seen* w = (seen*)self->user;

    ++w->taken;
    w->wait_ms = wait_ms;
    (void)cf_fmt(w->path, sizeof w->path, "%s", path);
    if (w->refuse) {
        return cf_error_set(err, CF_E_BUSY, NULL, path, "'%s': held by the test", path);
    }
    held->handle = 1;
    return CF_TRUE;
}

static void seen_give(const cf_locker* self, cf_lock* held) {
    ++((seen*)self->user)->given;
    held->handle = -1;
}

static void put(const char* path, const char* text) {
    FILE* f = fopen(path, "wb");
    int   closed;

    if (f == NULL) {
        check(0, "the file is opened");
        return;
    }
    check(fputs(text, f) >= 0, "the file is written");
    closed = fclose(f);
    check(closed == 0, "and closed");
}

static cf_bool holds(const char* path, const char* text) {
    char   buf[256];
    FILE*  f = fopen(path, "rb");
    size_t n = 0;

    if (f != NULL) {
        n = fread(buf, 1, sizeof buf - 1, f);
        (void)fclose(f);
    }
    buf[n] = '\0';
    return (strcmp(buf, text) == 0) ? CF_TRUE : CF_FALSE;
}

/* One key, and the file as "user" with `o`, granted writing. */
static cf_config* build(const cf_file_source_options* o, unsigned long wait_ms,
                        cf_error* err) {
    cf_builder* b = cf_build(NULL);

    (void)cf_builder_int(b, "port", 1, 1, 65535, 0);
    (void)cf_builder_file_with(b, "user", CF_RANK_USER_FILE, FILE_NAME, o);
    (void)cf_builder_writable(b, "user");
    check(cf_builder_write_wait(b, wait_ms), "a wait for the configuration");
    return cf_builder_create(b, err);
}

static void options(cf_file_source_options* o, const cf_locker* lock) {
    cf_file_source_options_init(o);
    o->flags    = CF_OPTIONAL;
    o->writable = CF_TRUE;
    o->lock     = lock;
}

/* The kernel lock, held by somebody else and then not. */
static void test_sidecar(void) {
    const cf_locker*       side = cf_lock_sidecar();
    cf_error               err  = CF_ERROR_INIT;
    cf_lock                held = {-1, NULL};
    cf_file_source_options o;
    cf_config*             c;
    cf_config*             plain;
    time_t                 from;

    (void)remove(FILE_NAME);
    if (!side->take(side, &held, FILE_NAME, 0, &err)) {
        check(err.code == CF_E_CAPABILITY, "a platform with no lock says so");
        return;
    }
    put(FILE_NAME, "{\"port\": 5}\n");
    options(&o, side);
    c = build(&o, 0, &err);
    options(&o, NULL);
    plain = build(&o, 0, &err);
    check(c != NULL && plain != NULL, "both are built with the lock held");
    check(!write_port(c, "user", 6, &err) && err.code == CF_E_BUSY,
          "a held lock is CF_E_BUSY");
    has(err.message, "is busy", "in those words");
    check(holds(FILE_NAME, "{\"port\": 5}\n"), "the file is as it was");
    check(write_port(plain, "user", 7, &err),
          "a writer that asked for no lock is not stopped");
    side->give(side, &held);
    check(write_port(c, "user", 8, &err), "the lock given back, the write is made");
    check(side->take(side, &held, FILE_NAME, 0, &err), "and gives it back itself");
    cf_config_free(c);
    options(&o, side);
    o.wait_ms = 1100;
    c         = build(&o, 0, &err);
    from      = time(NULL);
    check(!write_port(c, "user", 9, &err) && err.code == CF_E_BUSY &&
              difftime(time(NULL), from) >= 1.0,
          "refused after the wait and not before");
    side->give(side, &held);
    cf_config_free(c);
    cf_config_free(plain);
    (void)remove("." FILE_NAME ".cf-lock");
    (void)remove(FILE_NAME);
}

/* What the locker is asked for, for each way the wait is said. */
static void asked(cf_locker* mine, unsigned long own, unsigned long of_all,
                  unsigned long suggested, unsigned long want) {
    seen*                  w   = (seen*)mine->user;
    cf_error               err = CF_ERROR_INIT;
    cf_file_source_options o;
    cf_config*             c;
    cf_config*             d;
    cf_pair                p;

    memset(w, 0, sizeof *w);
    mine->suggested_wait_ms = suggested;
    options(&o, mine);
    o.wait_ms = own;
    c         = build(&o, of_all, &err);
    check(c != NULL && write_port(c, "user", 6, &err), "written");
    check(w->taken == 1 && w->given == 1, "taken once and given back once");
    check(w->wait_ms == want, "the wait of the source, the configuration, the locker");
    check(strcmp(w->path, FILE_NAME) == 0, "for the file that is written");
    p.key   = "port";
    p.value = "7";
    d       = cf_derive(c, "admin", &p, 1, &err);
    cf_config_free(c);
    w->wait_ms = 0;
    check(d != NULL && write_port(d, "user", 8, &err) && w->taken == 2 &&
              w->given == 2 && w->wait_ms == want,
          "a derived configuration writes with the same lock and wait");
    w->refuse = CF_TRUE;
    check(!write_port(d, "user", 9, &err) && err.code == CF_E_BUSY && w->taken == 3 &&
              w->given == 2,
          "a lock that was not had is not given back");
    has(err.message, "held by the test", "the locker's own words");
    cf_config_free(d);
    (void)remove(FILE_NAME);
}

static void test_wait(void) {
    seen      w;
    cf_locker mine = {"mine", 0ul, seen_take, seen_give, NULL};

    mine.user = &w;
    asked(&mine, 0, 0, 0, 0);
    asked(&mine, 0, 0, 30, 30);
    asked(&mine, 0, 20, 30, 20);
    asked(&mine, 10, 20, 30, 10);
}

/* What a struct of an older header does not reach is not read, and a locker
   with half its functions is refused before it is used. */
static void test_options(void) {
    cf_error               err  = CF_ERROR_INIT;
    cf_locker              half = {"half", 0ul, seen_take, NULL, NULL};
    cf_file_source_options o;
    cf_config*             c;

    options(&o, &half);
    c = build(&o, 0, &err);
    check(c == NULL && err.code == CF_E_DEFINITION, "a locker that never gives back");
    has(err.message, "cf_locker", "says what it is");
    cf_error_clear(&err);
    o.size = offsetof(cf_file_source_options, lock);
    c      = build(&o, 0, &err);
    check(c != NULL && write_port(c, "user", 6, &err), "not read past the size");
    cf_config_free(c);
    options(&o, NULL);
    o.write_attempts = 7;
    c                = build(&o, 0, &err);
    check(c != NULL && cfi_file_write_how(cf_sources(c)->items[0])->attempts == 7,
          "the attempts reach the source");
    cf_config_free(c);
    (void)remove(FILE_NAME);
    check(!cf_builder_write_wait(NULL, 5), "no builder");
}

#endif

#if CF_WITH_SQLITE
#include <sqlite3.h>

static void test_store(void) {
    static const char path[] = "cf_bz.db";
    cf_error          err    = CF_ERROR_INIT;
    sqlite3*          other  = NULL;
    int               i;

    (void)remove(path);
    check(cf_store_set(path, NULL, 0, NULL, &err), "an empty store");
    check(sqlite3_open(path, &other) == SQLITE_OK, "opened by another writer");
    for (i = 0; i < 2; ++i) {
        const unsigned long wait = (i == 0) ? 0ul : 1100ul;
        cf_builder*         b    = cf_build(NULL);
        cf_config*          c;
        cf_config*          d;
        cf_pair             p;
        time_t              from;

        (void)cf_builder_int(b, "port", 1, 1, 65535, 0);
        (void)cf_builder_store(b, "store", CF_RANK_USER_FILE, path, 0);
        (void)cf_builder_writable(b, "store");
        (void)cf_builder_write_wait(b, wait);
        c       = cf_builder_create(b, &err);
        p.key   = "port";
        p.value = "7";
        d       = cf_derive(c, "admin", &p, 1, &err);
        check(c != NULL && d != NULL, "a configuration over it");
        cf_config_free(c);
        check(sqlite3_exec(other, "BEGIN EXCLUSIVE", NULL, NULL, NULL) == SQLITE_OK,
              "held by it");
        from = time(NULL);
        check(!write_port(d, "store", 7, &err) && err.code == CF_E_BUSY,
              "a store that is held is CF_E_BUSY");
        has(err.message, "another writer holds it; try again", "in those words");
        check(i == 0 || difftime(time(NULL), from) >= 1.0, "after the wait");
        check(sqlite3_exec(other, "COMMIT", NULL, NULL, NULL) == SQLITE_OK &&
                  write_port(d, "store", 7, &err),
              "and is written when it is let go");
        cf_config_free(d);
    }
    (void)sqlite3_close(other);
    (void)remove(path);
}
#endif

int main(void) {
#if FILE_TESTS
    test_sidecar();
    test_wait();
    test_options();
#endif
#if CF_WITH_SQLITE
    test_store();
#endif
    check(!cf_builder_write_wait(NULL, 0), "a NULL builder is refused");
    return cf_test_done();
}
