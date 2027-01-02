/*
 * test_writefile.c - the file layer (D-224, D-127): a file replaced whole
 * or not at all, by a temporary in its directory, and a writer that
 * buffers and syncs as its options say.
 *
 * Every step that can fail is failed in turn (cf_platform_write_file_with)
 * and the old file must be found intact, with no temporary left.
 */

#ifndef _WIN32
#define _POSIX_C_SOURCE 200112L /* chmod, stat */
#endif

#include <configforge/cf_platform.h>
#include <configforge/cf_file.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if CF_PLATFORM_POSIX
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include "cf_test.h"

/* A right of root out of the effective set, and back: CAP_CHOWN, to give files
   away, and CAP_FOWNER, to change those of others. */
#if defined(__linux__) && CF_PLATFORM_POSIX
#include <sys/syscall.h>
#if defined(SYS_capget) && defined(SYS_capset)
extern long syscall(long number, ...);
#define DROPS_RIGHTS 1
#define RIGHT_CHOWN 1u
#define RIGHT_FOWNER 8u

static unsigned g_caps[2][3]; /* effective, permitted, inheritable; twice */

static cf_bool set_right(unsigned right, cf_bool on) {
    unsigned head[2] = {0x20080522u, 0u}; /* version 3, this process */

    if (syscall(SYS_capget, head, g_caps) != 0) {
        return CF_FALSE;
    }
    g_caps[0][0] = on ? (g_caps[0][0] | right) : (g_caps[0][0] & ~right);
    return (syscall(SYS_capset, head, g_caps) == 0) ? CF_TRUE : CF_FALSE;
}
#endif
#endif

#define BIG (3u * 1024u * 1024u)

static char g_big[BIG + 8];
static char g_back[BIG + 8];

/* What the file holds, up to cap bytes: its length, or (size_t)-1 when it
   cannot be opened. */
static size_t slurp(const char* path, char* buf, size_t cap) {
    FILE*  f = fopen(path, "rb");
    size_t n;

    if (f == NULL) {
        return (size_t)-1;
    }
    n = fread(buf, 1, cap, f);
    fclose(f);
    return n;
}

/* The file holds exactly this text. */
static int holds(const char* path, const char* text) {
    static char buf[256];
    size_t      n = slurp(path, buf, sizeof buf - 1);

    if (n == (size_t)-1) {
        return 0;
    }
    buf[n] = '\0';
    return strcmp(buf, text) == 0;
}

static int exists(const char* path) {
    FILE* f = fopen(path, "rb");

    if (f == NULL) {
        return 0;
    }
    fclose(f);
    return 1;
}

/* The retry hook: the reader that holds the target lets go. */
static unsigned g_closed = 0;
static void     closer(void* user) {
    FILE** fp = (FILE**)user;

    ++g_closed;
    if (*fp != NULL) {
        fclose(*fp);
        *fp = NULL;
    }
}

/* ---------------------------------------------------------------- */

static void test_replace(void) {
    cf_error err = CF_ERROR_INIT;
    size_t   i, n;

    (void)remove("cf_wf.txt");

    /* (a) a new file, byte for byte */
    check(cf_file_replace("cf_wf.txt", "hello\n", 6, NULL, &err),
          "a new file is written");
    check(holds("cf_wf.txt", "hello\n"), "the new file reads back");
    check(!exists(".cf_wf.txt.cf-tmp-0"), "no temporary after a success");

    /* (b) an existing file replaced, by sizes that make partial writes */
    check(cf_file_replace("cf_wf.txt", "", 0, NULL, &err),
          "an empty replacement is fine");
    check(slurp("cf_wf.txt", g_back, sizeof g_back) == 0, "the file is empty");
    check(cf_file_replace("cf_wf.txt", "x", 1, NULL, &err), "one byte");
    check(holds("cf_wf.txt", "x"), "one byte reads back");
    for (i = 0; i < BIG; ++i) {
        g_big[i] = (char)('a' + (int)(i % 23u));
    }
    check(cf_file_replace("cf_wf.txt", g_big, BIG, NULL, &err), "3 MiB");
    n = slurp("cf_wf.txt", g_back, sizeof g_back);
    check(n == BIG, "3 MiB: the length");
    check(n == BIG && memcmp(g_big, g_back, BIG) == 0, "3 MiB: the bytes");
    check(cf_file_replace("cf_wf.txt", "old", 3, NULL, &err), "back to a short file");
    check(holds("cf_wf.txt", "old"), "a shorter file replaces a longer");

#if CF_PLATFORM_POSIX
    /* (c) the mode of the original is kept */
    {
        struct stat st;

        check(chmod("cf_wf.txt", 0640) == 0, "chmod 0640");
        check(cf_file_replace("cf_wf.txt", "new", 3, NULL, &err),
              "replace a 0640 file");
        check(stat("cf_wf.txt", &st) == 0 && (st.st_mode & 07777) == 0640,
              "the mode is still 0640");
        if (geteuid() == 0) {
            check(chown("cf_wf.txt", (uid_t)1234, (gid_t)2345) == 0 &&
                      cf_file_replace("cf_wf.txt", "again\n", 6, NULL, &err) &&
                      stat("cf_wf.txt", &st) == 0 && st.st_uid == 1234 &&
                      st.st_gid == 2345 && (st.st_mode & 07777) == 0640,
                  "and so are its owner and group, for who may give a file away");
#if defined(DROPS_RIGHTS)
            if (set_right(RIGHT_FOWNER, CF_FALSE)) {
                cf_bool wrote = cf_file_replace("cf_wf.txt", "more\n", 5, NULL, &err);
                check(set_right(RIGHT_FOWNER, CF_TRUE), "the capability back");
                check(wrote && stat("cf_wf.txt", &st) == 0 && st.st_uid == 1234 &&
                          st.st_gid == 2345 && (st.st_mode & 07777) == 0640,
                      "also without the right to change others' files");
            }
            /* Who may not give it away keeps it, and what was the group's or
               the owner's is not passed on to its own. */
            check(chmod("cf_wf.txt", 06770) == 0, "set-user-ID, set-group-ID, 0770");
            if (set_right(RIGHT_CHOWN, CF_FALSE)) {
                cf_bool wrote = cf_file_replace("cf_wf.txt", "mine\n", 5, NULL, &err);
                check(set_right(RIGHT_CHOWN, CF_TRUE), "the capability back");
                check(wrote && stat("cf_wf.txt", &st) == 0 && st.st_uid == geteuid() &&
                          st.st_gid != 2345 && (st.st_mode & 07777) == 0700,
                      "without the right to give it away, its owner's alone");
            }
#endif
        }
    }
#endif

    /* (f) what is refused before anything is made */
    check(!cf_file_replace(".", "x", 1, NULL, &err), "a directory is refused");
    has(err.message, "is not a regular file", "a directory: why");
    check(!cf_file_replace(NULL, "x", 1, NULL, &err), "no path");
    has(err.message, "no file to write", "no path: why");
    check(!cf_file_replace("cf_wf.txt", NULL, 3, NULL, &err), "no data");
    has(err.message, "no file to write", "no data: why");

#if CF_PLATFORM_POSIX
    /* (g) a symbolic link is refused, and its target is unchanged */
    (void)remove("cf_wf.lnk");
    (void)spill("cf_wf.txt", "old");
    if (system("ln -s cf_wf.txt cf_wf.lnk") == 0) {
        check(!cf_file_replace("cf_wf.lnk", "new", 3, NULL, &err), "a symbolic link");
        has(err.message, "is a symbolic link", "a symbolic link: why");
        check(holds("cf_wf.txt", "old"), "the target of the link is unchanged");
        (void)remove("cf_wf.lnk");
    }
#endif
    (void)remove("cf_wf.txt");
}

/* (d), (e): every step failed in turn */
static void test_steps(void) {
    cf_error err = CF_ERROR_INIT;
    unsigned step, steps = cf_platform_write_steps();
    char     want[64];

    for (step = 1; step <= steps; ++step) {
        sprintf(want, "injected failure at step %u", step);

        (void)spill("cf_wf.txt", "old");
        check(cf_platform_write_file_with("cf_wf.txt", "new", 3, NULL, step, NULL, NULL,
                                          &err) == 0,
              "a failed step returns 0");
        has(err.message, want, "the step that failed is named");
        check(err.code == CF_E_SOURCE, "a failed step is CF_E_SOURCE");
        check(holds("cf_wf.txt", "old"), "the old file is intact");
        check(!exists(".cf_wf.txt.cf-tmp-0"), "no temporary is left");

        (void)remove("cf_wf_new.txt");
        check(cf_platform_write_file_with("cf_wf_new.txt", "new", 3, NULL, step, NULL,
                                          NULL, &err) == 0,
              "a failed step with no original returns 0");
        has(err.message, want, "no original: the step is named");
        check(!exists("cf_wf_new.txt"), "no original: still no file");
        check(!exists(".cf_wf_new.txt.cf-tmp-0"), "no original: no temporary");
    }
    check(cf_platform_write_file_with("cf_wf.txt", "new", 3, NULL, 0, NULL, NULL,
                                      &err) == 1,
          "no injected failure: the write is done");
    check(holds("cf_wf.txt", "new"), "and it is the new content");

    /* a temporary a crash left is not read, removed or reused */
    (void)spill(".cf_wf.txt.cf-tmp-0", "crash");
    check(cf_file_replace("cf_wf.txt", "again", 5, NULL, &err),
          "a taken temporary name");
    check(holds("cf_wf.txt", "again"), "the next name was used");
    check(holds(".cf_wf.txt.cf-tmp-0", "crash"),
          "the other process's temporary is kept");
    (void)remove(".cf_wf.txt.cf-tmp-0");
    (void)remove("cf_wf.txt");
}

#if CF_PLATFORM_WIN32 && CF_PATH_MAX > 170
static void test_long_windows_name(void) {
    char     path[151], other[170], temporary[170];
    cf_error err = CF_ERROR_INIT;

    memset(path, 'w', sizeof path - 1u);
    path[sizeof path - 1u] = '\0';
    sprintf(other, ".%s.cf-tmp-0", path);
    sprintf(temporary, ".%s.cf-tmp-1", path);
    (void)remove(path);
    (void)remove(other);
    (void)remove(temporary);
    check(spill(path, "old"), "long destination fixture");
    check(spill(other, "other"), "long destination's first temporary is busy");

    check(cf_platform_write_file_with(path, "new", 3, NULL, 5, NULL, NULL, &err) == 0,
          "long destination: injected rename failure");
    check(err.code == CF_E_SOURCE, "long destination: failure code is preserved");
    has(err.message, "injected failure at step 5", "long destination: failure reason");
    check(holds(path, "old") && holds(other, "other") && !exists(temporary),
          "long destination: failure keeps both files and cleans only its temp");

    check(cf_file_replace(path, "new", 3, NULL, &err), "long destination: replace");
    check(holds(path, "new") && holds(other, "other") && !exists(temporary),
          "long destination: success keeps the unrelated temp");
    (void)remove(path);
    (void)remove(other);
    (void)remove(temporary);
}
#endif

/* (h) the rename waits for a reader on Windows, and at once elsewhere */
static void test_retry(void) {
    cf_error        err = CF_ERROR_INIT;
    cf_file_options o;
    FILE*           fp;

    (void)spill("cf_wf.txt", "old");
    cf_file_options_init(&o);
    o.retry_ms = 1500;
    fp         = (FILE*)cf_platform_fopen("cf_wf.txt", "rb");
    check(fp != NULL, "the reader opened the target");
    g_closed = 0;
    check(cf_platform_write_file_with("cf_wf.txt", "new", 3, &o, 0, closer, &fp,
                                      &err) == 1,
          "the write waits for the reader");
    check(holds("cf_wf.txt", "new"), "after the wait the file is new");
#if CF_PLATFORM_WIN32
    check(g_closed >= 1, "the retry hook was called");
#endif
    if (fp != NULL) {
        fclose(fp);
    }

#if CF_PLATFORM_WIN32
    /* a reader that never lets go: the retry gives up, and the file is as it was.
       (Elsewhere a rename over an open file is fine, so there is nothing to give up.)
     */
    o.retry_ms = 100;
    fp         = (FILE*)cf_platform_fopen("cf_wf.txt", "rb");
    check(fp != NULL, "the second reader opened the target");
    check(cf_platform_write_file_with("cf_wf.txt", "again", 5, &o, 0, NULL, NULL,
                                      &err) == 0,
          "the retry gives up");
    has(err.message, "cannot write", "the retry gave up: why");
    check(holds("cf_wf.txt", "new"), "the file is as it was");
    check(!exists(".cf_wf.txt.cf-tmp-0"), "no temporary after the retry gave up");
    if (fp != NULL) {
        fclose(fp);
    }
#endif
    (void)remove("cf_wf.txt");
}

/* (i) the options */
static void test_options(void) {
    cf_error        err = CF_ERROR_INIT;
    cf_file_options o;
    cf_file_writer* w;

    memset(&o, 0x5a, sizeof o);
    cf_file_options_init(&o);
    check(o.size == sizeof o, "options: size");
    check(o.buffering == CF_BUF_PLATFORM, "options: buffering");
    check(o.buffer_size == 0, "options: buffer_size");
    check(o.sync == CF_SYNC_DEFAULT, "options: sync");
    check(o.sync_bytes == 1048576UL, "options: sync_bytes");
    check(o.sync_ms == 1000UL, "options: sync_ms");
    check(o.retry_ms == 2000UL, "options: retry_ms");
    check(o.append == CF_FALSE, "options: append");
    cf_file_options_init(NULL);

    o.size = 1;
    w      = cf_file_writer_open("cf_wf_w.txt", &o, &err);
    check(w == NULL, "a size of 1 is refused");
    has(err.message, "of an unknown size", "an unknown size: why");
    check(!cf_file_replace("cf_wf_w.txt", "x", 1, &o, &err), "replace refuses it too");
    has(err.message, "of an unknown size", "replace, an unknown size: why");
    check(!exists("cf_wf_w.txt"), "nothing was made");
}

/* (j) the writer */
static void test_writer(void) {
    cf_error                 err = CF_ERROR_INIT;
    cf_file_options          o;
    cf_file_writer*          w;
    unsigned long            syncs;
    unsigned long            t0;
    int                      i;
    static const cf_buf_mode modes[3] = {CF_BUF_NONE, CF_BUF_LINE, CF_BUF_FULL};

    /* the default policy does not sync */
    w = cf_file_writer_open("cf_wf_w.txt", NULL, &err);
    check(w != NULL, "writer: open with NULL options");
    if (w == NULL) {
        return;
    }
    check(cf_file_writer_write(w, "one\n", 4, &err), "writer: write 1");
    check(cf_file_writer_write(w, "two\n", 4, &err), "writer: write 2");
    check(cf_file_writer_write(w, "three\n", 6, &err), "writer: write 3");
    check(cf_file_writer_flush(w, &err), "writer: flush");
    check(cf_platform_writer_syncs(w) == 0, "writer: the default syncs nothing");
    check(cf_platform_writer_close_counted(w, &syncs, &err), "writer: close");
    check(syncs == 0, "writer: the default does not sync at close either");
    check(holds("cf_wf_w.txt", "one\ntwo\nthree\n"), "writer: the bytes");

    /* append keeps what is there */
    cf_file_options_init(&o);
    o.append = CF_TRUE;
    w        = cf_file_writer_open("cf_wf_w.txt", &o, &err);
    check(w != NULL, "writer: open to append");
    if (w != NULL) {
        check(cf_file_writer_write(w, "four\n", 5, &err), "writer: append");
        check(cf_file_writer_close(w, &err), "writer: close after append");
    }
    check(holds("cf_wf_w.txt", "one\ntwo\nthree\nfour\n"),
          "writer: append keeps the old bytes");

    /* without append the file starts again */
    w = cf_file_writer_open("cf_wf_w.txt", NULL, &err);
    check(w != NULL, "writer: reopen");
    if (w != NULL) {
        check(cf_file_writer_close(w, &err), "writer: close an empty file");
    }
    check(holds("cf_wf_w.txt", ""), "writer: truncated by default");

    /* COMMIT: once, at close */
    cf_file_options_init(&o);
    o.sync = CF_SYNC_COMMIT;
    w      = cf_file_writer_open("cf_wf_w.txt", &o, &err);
    check(w != NULL, "writer: open COMMIT");
    if (w != NULL) {
        check(cf_file_writer_write(w, "a", 1, &err), "writer: COMMIT write 1");
        check(cf_file_writer_write(w, "b", 1, &err), "writer: COMMIT write 2");
        check(cf_platform_writer_syncs(w) == 0,
              "writer: COMMIT syncs nothing before the close");
        check(cf_platform_writer_close_counted(w, &syncs, &err),
              "writer: COMMIT close");
        check(syncs == 1, "writer: COMMIT syncs once, at close");
    }

    /* EACH: after every write */
    cf_file_options_init(&o);
    o.sync = CF_SYNC_EACH;
    w      = cf_file_writer_open("cf_wf_w.txt", &o, &err);
    check(w != NULL, "writer: open EACH");
    if (w != NULL) {
        check(cf_file_writer_write(w, "a", 1, &err), "writer: EACH write 1");
        check(cf_file_writer_write(w, "b", 1, &err), "writer: EACH write 2");
        check(cf_file_writer_write(w, "c", 1, &err), "writer: EACH write 3");
        check(cf_platform_writer_syncs(w) == 3, "writer: EACH syncs after every write");
        check(cf_file_writer_close(w, &err), "writer: EACH close");
    }

    /* EVERY, by bytes */
    cf_file_options_init(&o);
    o.sync       = CF_SYNC_EVERY;
    o.sync_bytes = 4;
    o.sync_ms    = 0;
    w            = cf_file_writer_open("cf_wf_w.txt", &o, &err);
    check(w != NULL, "writer: open EVERY bytes");
    if (w != NULL) {
        check(cf_file_writer_write(w, "aaa", 3, &err), "writer: EVERY write 1");
        check(cf_platform_writer_syncs(w) == 0, "writer: EVERY: 3 bytes is not enough");
        check(cf_file_writer_write(w, "bbb", 3, &err), "writer: EVERY write 2");
        check(cf_platform_writer_syncs(w) == 1, "writer: EVERY: 6 bytes passed 4");
        check(cf_file_writer_write(w, "c", 1, &err), "writer: EVERY write 3");
        check(cf_platform_writer_syncs(w) == 1,
              "writer: EVERY: the count started again");
        check(cf_file_writer_close(w, &err), "writer: EVERY close");
    }

    /* EVERY, by time (a clock this platform may lack) */
    cf_file_options_init(&o);
    o.sync       = CF_SYNC_EVERY;
    o.sync_bytes = 0;
    o.sync_ms    = 100;
    w            = cf_file_writer_open("cf_wf_w.txt", &o, &err);
    if (cf_platform_now_ms() == (unsigned long)-1) {
        check(w == NULL, "writer: no clock, no sync_ms");
        has(err.message, "no clock for sync_ms", "writer: no clock: why");
    } else {
        check(w != NULL, "writer: open EVERY time");
        if (w != NULL) {
            check(cf_file_writer_write(w, "a", 1, &err), "writer: EVERY time write 1");
            check(cf_platform_writer_syncs(w) == 0, "writer: EVERY time: too soon");
            t0 = cf_platform_now_ms();
            while (cf_platform_now_ms() - t0 < 250UL) {
                /* wait: a loop on the clock */
            }
            check(cf_file_writer_write(w, "b", 1, &err), "writer: EVERY time write 2");
            check(cf_platform_writer_syncs(w) == 1,
                  "writer: EVERY time: the wait passed 100 ms");
            check(cf_file_writer_close(w, &err), "writer: EVERY time close");
        }
    }

    /* every buffering writes the same bytes */
    for (i = 0; i < 3; ++i) {
        cf_file_options_init(&o);
        o.buffering   = modes[i];
        o.buffer_size = (modes[i] == CF_BUF_FULL) ? 4096 : 0;
        w             = cf_file_writer_open("cf_wf_w.txt", &o, &err);
        check(w != NULL, "writer: open with a buffering");
        if (w != NULL) {
            check(cf_file_writer_write(w, "line one\n", 9, &err),
                  "writer: buffered write 1");
            check(cf_file_writer_write(w, "line two\n", 9, &err),
                  "writer: buffered write 2");
            check(cf_file_writer_flush(w, &err), "writer: buffered flush");
            check(cf_file_writer_sync(w, &err), "writer: buffered sync");
            check(cf_file_writer_close(w, &err), "writer: buffered close");
        }
        check(holds("cf_wf_w.txt", "line one\nline two\n"),
              "writer: the bytes, whatever the buffering");
    }
    (void)remove("cf_wf_w.txt");

    /* (k) */
    check(cf_file_writer_close(NULL, &err), "writer: close(NULL) is fine");
}

/* (l) to (q): the replace refused when the file changed (D-186) */
static char g_wi[] = "cf_wi.txt";
/* F-7: a batch of replaces in one directory, each leaving out the
   directory's sync, then the directory synced once. */
static void test_batch(void) {
    cf_error        err = CF_ERROR_INIT;
    cf_file_options o;
    char            buf[16];

    cf_file_options_init(&o);
    check(cf_file_replace_deferred("cf_wb1.txt", "one\n", 4, &o, &err),
          "a replace that defers");
    check(cf_file_replace_deferred("cf_wb2.txt", "two\n", 4, &o, &err), "and another");
    check(slurp("cf_wb1.txt", buf, sizeof buf) == 4 && memcmp(buf, "one\n", 4) == 0,
          "the first is in place");
    check(slurp("cf_wb2.txt", buf, sizeof buf) == 4 && memcmp(buf, "two\n", 4) == 0,
          "the second is in place");
    check(cf_file_sync_directory(".", &err), "the directory synced once");
    check(err.code == CF_OK, "no error");
    check(!cf_file_sync_directory("cf_wb1.txt", &err) && err.code == CF_E_SOURCE,
          "a regular file is not a directory");
    check(!cf_file_sync_directory("cf_no_such_dir", &err), "a directory not there");
    check(err.code == CF_E_SOURCE, "CF_E_SOURCE");
    check(strstr(err.message, "cf_no_such_dir") != NULL, "naming it");
    check(strcmp(err.source, "cf_no_such_dir") == 0, "as the source");
    check(!cf_file_sync_directory(NULL, &err) && err.code == CF_E_SOURCE,
          "NULL refused");
    check(!cf_file_sync_directory("", &err) && err.code == CF_E_SOURCE, "\"\" refused");
    (void)remove("cf_wb1.txt");
    (void)remove("cf_wb2.txt");
    cf_error_clear(&err);
}

static void mine(void* user) {
    (void)spill((const char*)user, "mine");
}

/* cf_file_replace_if as one answer: 1 made, -1 changed, 0 any other failure. */
static int replace_if(const char* path, const void* data, size_t size,
                      const void* expect, size_t expect_size, cf_error* err) {
    cf_bool       changed = (cf_bool)7;
    const cf_bool made =
        cf_file_replace_if(path, data, size, expect, expect_size, &changed, NULL, err);

    check(changed == CF_FALSE || (changed == CF_TRUE && !made),
          "only a refusal says that the file changed");
    return made ? 1 : (changed ? -1 : 0);
}

static void test_if(void) {
    cf_error err = CF_ERROR_INIT;
    unsigned step, steps = cf_platform_write_steps();

    /* (l) the file still holds what was read */
    (void)spill("cf_wi.txt", "old");
    check(replace_if("cf_wi.txt", "new", 3, "old", 3, &err) == 1,
          "if: the expected bytes, the write is done");
    check(holds("cf_wi.txt", "new"), "if: and it reads the new content");

    /* (m) it holds something else: refused, and left as it is */
    (void)spill("cf_wi.txt", "other");
    check(replace_if("cf_wi.txt", "new", 3, "old", 3, &err) == -1,
          "if: other bytes return -1");
    check(err.code == CF_E_SOURCE, "if: the refusal is CF_E_SOURCE");
    has(err.message, "changed while it was written", "if: the refusal is named");
    check(holds("cf_wi.txt", "other"), "if: the other writer's file is left");
    check(!exists(".cf_wi.txt.cf-tmp-0"), "if: no temporary is left");
    (void)spill("cf_wi.txt", "oldx");
    check(replace_if("cf_wi.txt", "new", 3, "old", 3, &err) == -1,
          "if: a longer file is a change");
    (void)spill("cf_wi.txt", "ol");
    check(replace_if("cf_wi.txt", "new", 3, "old", 3, &err) == -1,
          "if: a shorter file is a change");

    /* (n) expect NULL: the file must be absent */
    (void)spill("cf_wi.txt", "old");
    check(replace_if("cf_wi.txt", "new", 3, NULL, 0, &err) == -1,
          "if: NULL expect and a file there returns -1");
    check(holds("cf_wi.txt", "old"), "if: NULL expect: the file is left");
    (void)remove("cf_wi.txt");
    check(replace_if("cf_wi.txt", "new", 3, NULL, 0, &err) == 1,
          "if: NULL expect and no file: the write is done");
    check(holds("cf_wi.txt", "new"), "if: NULL expect: the new content");

    /* (o) an empty expect is a file that must exist and be empty */
    (void)spill("cf_wi.txt", "");
    check(replace_if("cf_wi.txt", "new", 3, "", 0, &err) == 1,
          "if: empty expect, an empty file: the write is done");
    (void)remove("cf_wi.txt");
    check(replace_if("cf_wi.txt", "new", 3, "", 0, &err) == -1,
          "if: empty expect, no file returns -1");
    check(!exists("cf_wi.txt"), "if: empty expect, no file: still none");

    /* (p) the race: another writer between the temporary and the rename */
    (void)spill("cf_wi.txt", "old");
    check(cf_platform_write_file_if_hook("cf_wi.txt", "new", 3, "old", 3, NULL,
                                         CF_FALSE, mine, g_wi, &err) == -1,
          "if: a write in the window returns -1");
    check(holds("cf_wi.txt", "mine"), "if: the other writer's bytes stand");
    check(!exists(".cf_wi.txt.cf-tmp-0"), "if: the race leaves no temporary");

    /* (q) a failed step leaves the old file and no temporary */
    for (step = 1; step <= steps; ++step) {
        (void)spill("cf_wi.txt", "old");
        check(cf_platform_write_file_if_with("cf_wi.txt", "new", 3, "old", 3, NULL,
                                             CF_FALSE, step, NULL, NULL, &err) == 0,
              "if: a failed step returns 0");
        check(err.code == CF_E_SOURCE, "if: a failed step is CF_E_SOURCE");
        check(holds("cf_wi.txt", "old"), "if: a failed step: the old file is intact");
        check(!exists(".cf_wi.txt.cf-tmp-0"), "if: a failed step: no temporary");
        (void)remove("cf_wi.txt");
        check(cf_platform_write_file_if_with("cf_wi.txt", "new", 3, NULL, 0, NULL,
                                             CF_TRUE, step, NULL, NULL, &err) == 0 &&
                  !exists("cf_wi.txt") && !exists(".cf_wi.txt.cf-tmp-0"),
              "if: a failed step of a file for its owner alone leaves none");
    }
    (void)remove("cf_wi.txt");

    /* (r) a new file only: made where there is none, refused where there is */
    check(cf_platform_write_file_new("cf_wi.txt", "new", 3, NULL, 0u, &err) == 1,
          "new: an absent file is made");
    check(cf_platform_write_file_new("cf_wi.txt", "two", 3, NULL, 0u, &err) == -1,
          "new: a file that is there is refused");
    check(holds("cf_wi.txt", "new"), "new: and left as it is");
    check(!exists(".cf_wi.txt.cf-tmp-0"), "new: no temporary");
    (void)remove("cf_wi.txt");

    /* (s) no hard links (POSIX): the first save of a file still works, the
       promise not to replace is refused */
    if (steps == 6u) {
        check(cf_platform_write_file_new("cf_wi.txt", "new", 3, NULL, 7u, &err) == 0,
              "new: refused where the name cannot be given without replacing");
        check(!exists("cf_wi.txt") && !exists(".cf_wi.txt.cf-tmp-0"),
              "new: and nothing is left");
        check(cf_platform_write_file_if_with("cf_wi.txt", "new", 3, NULL, 0, NULL,
                                             CF_FALSE, 7u, NULL, NULL, &err) == 1,
              "if: no file expected, and no hard links: written by a rename");
        check(holds("cf_wi.txt", "new"), "if: with the new bytes");
        check(!exists(".cf_wi.txt.cf-tmp-0"), "if: and no temporary");
        (void)remove("cf_wi.txt");
    }
}

int main(void) {
    /* not on the stack: a compiler that puts the tests into main adds theirs */
    static cf_error err = CF_ERROR_INIT;

    if (cf_platform_write_steps() == 0) {
        printf("skipped: no files to write\n");
        check(!cf_file_replace("cf_wf.txt", "x", 1, NULL, &err), "none: replace fails");
        check(err.code == CF_E_CAPABILITY, "none: CF_E_CAPABILITY");
        check(!cf_file_replace_deferred("cf_wf.txt", "x", 1, NULL, &err),
              "none: deferred replace fails");
        check(err.code == CF_E_CAPABILITY, "none: deferred replace CF_E_CAPABILITY");
        check(!cf_file_sync_directory(".", &err), "none: a directory's sync fails");
        check(err.code == CF_E_CAPABILITY, "none: that too CF_E_CAPABILITY");
        return cf_test_done();
    }
    /* what an earlier run that failed may have left */
    (void)remove(".cf_wf.txt.cf-tmp-0");
    (void)remove(".cf_wf_new.txt.cf-tmp-0");
    (void)remove(".cf_wi.txt.cf-tmp-0");
    test_replace();
    test_steps();
#if CF_PLATFORM_WIN32 && CF_PATH_MAX > 170
    test_long_windows_name();
#endif
    test_retry();
    test_options();
    test_writer();
    test_if();
    test_batch();
    return cf_test_done();
}
