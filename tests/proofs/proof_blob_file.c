/*
 * proof_blob_file.c - CBMC: for every file of up to N bytes, whatever size
 * the system reports for it and however it is read in pieces, cf_blob_file
 * - which every document a program reads from disk passes through - reads
 * and writes nothing outside the buffers it was given or allocated, and
 * returns a blob whose p[n] is a NUL; when it returns false the code is
 * one of CF_E_SOURCE, CF_E_MEMORY, CF_E_CAPABILITY.
 *
 * The operating system is the harness's own functions (stdio, the file
 * layer of lib/platform, the arena, the default allocator): they stand
 * only for what the system may do, never for the library's own code
 * (D-136). The arena gives a
 * fresh malloc object a call, so that CBMC bounds-checks each buffer by
 * itself.
 *
 * The reader's first buffer is CF_BLOB_FIRST_CAP, 4096 in a build; the
 * proof is built with 16 (the maintainer, 2026-12-12), because CBMC runs
 * out of memory on 4096-byte objects. 16 is more than any file here can
 * fill, so the paths are the same as a build's: the prediction kept, the
 * prediction refused and the first buffer taken instead, and growth from
 * a prediction that was too small.
 *
 * cbmc-sources: lib/serialize/src/blob.c lib/base/src/error.c lib/port/src/port.c
 * cbmc-defines: CF_BLOB_FIRST_CAP=16
 * cbmc-options: --unwind 48 --object-bits 10
 */

#include <configforge/cf_alloc.h>
#include <configforge/cf_error.h>
#include <configforge/cf_platform_file.h>
#include <configforge/cf_serialize.h>

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef N
#define N 8
#endif
typedef char cf_proof_n_is_small[(N <= 10) ? 1 : -1];

/* Run without the cbmc-defines line, the proof would ask CBMC for the
   4096-byte buffers it cannot hold: refuse to build instead. */
#if !defined(CF_BLOB_FIRST_CAP) || CF_BLOB_FIRST_CAP != 16
#error "proof_blob_file is built with -DCF_BLOB_FIRST_CAP=16 (cbmc-defines)"
#endif
typedef char cf_proof_first_cap_is_unfilled[(N + 1 < CF_BLOB_FIRST_CAP) ? 1 : -1];

size_t  nondet_size(void);
char    nondet_char(void);
int     nondet_int(void);
long    nondet_long(void);
cf_bool nondet_bool(void);

/* The file: flen bytes, the position of the next read, and whether a read
   has come back with fewer bytes than asked (the only time ferror may say
   anything). */
static char   data[N];
static size_t flen;
static size_t pos;
static int    short_read;
static size_t calls;
static size_t allocs;
static int    handle;

cf_bool cf_platform_has_files(void) {
    return CF_TRUE;
}

/* The way with one descriptor refuses, so the proof takes the other one, which is the
   one that every platform has. */
cf_bool cfi_platform_slurp(const char* path, struct cf_arena* ar,
                           void (*between)(void* user), void* user, cfi_slurp* out) {
    (void)path;
    (void)ar;
    (void)between;
    (void)user;
    out->rest = NULL;
    return CF_FALSE;
}

void* cf_platform_fopen(const char* path, const char* mode) {
    (void)path;
    (void)mode;
    return nondet_bool() ? (void*)&handle : NULL;
}

int fseek(FILE* f, long off, int whence) {
    (void)f;
    (void)off;
    (void)whence;
    return nondet_bool() ? 0 : -1;
}

/* The prediction is a lie (D-76): too small, too large, or -1. */
long ftell(FILE* f) {
    long n = nondet_long();
    (void)f;
    __CPROVER_assume(n >= -1 && n <= 3 * N);
    return n;
}

void clearerr(FILE* f) {
    (void)f;
}

size_t fread(void* p, size_t size, size_t count, FILE* f) {
    size_t want = size * count;
    size_t most = flen - pos;
    size_t got;
    (void)f;
    /* Every read that returns bytes uses up one of the at most N the file
       has, and a read that returns none ends the reader's loop: so no
       execution reads more than N + 1 times. Saying so spares CBMC the
       unrolling of paths that cannot happen. */
    ++calls;
    __CPROVER_assume(calls <= N + 1);
    if (want < most) {
        most = want;
    }
    got = nondet_size();
    __CPROVER_assume(got <= most);
    /* One copy, not a loop of byte writes: CBMC encodes each byte written
       through a pointer into an object of unknown size as an update of the
       whole object, and the loop made the formula 57 million clauses at
       N = 8 (out of memory); the copy makes it under 2 million. */
    if (got != 0) {
        memcpy(p, data + pos, got);
    }
    pos += got;
    if (got < want) {
        short_read = 1;
    }
    return got;
}

int ferror(FILE* f) {
    (void)f;
    return short_read ? nondet_int() : 0;
}

int fclose(FILE* f) {
    (void)f;
    return 0;
}

void* cf_arena_alloc(cf_arena* ar, size_t n) {
    (void)ar;
    /* The reader asks for the predicted size, then for CF_BLOB_FIRST_CAP if
       that was refused, then doubles a buffer it has filled. A file of N bytes
       (N <= 10) fills a buffer of at most N + 1 bytes, and the smallest
       prediction is 3 (2 + 1), so it doubles at most twice: no execution
       asks more than 4 times. Saying so spares CBMC the paths of buffers
       that nothing can fill. */
    ++allocs;
    __CPROVER_assume(allocs <= 4);
    if (n > 8192 || nondet_bool()) {
        return NULL;
    }
    return malloc(n);
}

/* The default allocator is malloc and free, as in a hosted build: a long
   error text may take a block from it. */
static void* sys_alloc(void* ctx, size_t n) {
    (void)ctx;
    return malloc(n);
}

static void sys_release(void* ctx, void* p) {
    (void)ctx;
    free(p);
}

static const cf_allocator sys_allocator = {sys_alloc, sys_release, NULL};

const cf_allocator* cf_default_allocator(void) {
    return &sys_allocator;
}

int main(void) {
    static const char path[] = "f";
    size_t            i;
    cf_arena*         ar = (cf_arena*)&handle; /* never dereferenced here */
    cf_blob           b;
    cf_error          err = CF_ERROR_INIT;

    flen = nondet_size();
    __CPROVER_assume(flen <= N);
    for (i = 0; i < N; ++i) {
        data[i] = nondet_char();
    }

    if (cf_blob_file(&b, ar, path, &err)) {
        assert(b.n <= N);
        assert(b.p[b.n] == '\0');
    } else {
        assert(err.code == CF_E_SOURCE || err.code == CF_E_MEMORY ||
               err.code == CF_E_CAPABILITY);
    }
    return 0;
}
