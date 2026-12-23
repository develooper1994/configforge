/*
 * proof_ini.c - CBMC: for every document of up to N bytes, whatever the
 * bytes, and a sink that takes or refuses each call, the INI reader reads
 * nothing outside the document; every name and value the sink is given lies
 * in the document or in the reader's own buffers; the sink is not called
 * once the root is closed or a call was refused; and a refusal has a code, a
 * reason and a message.
 *
 * The sink is the harness's own and lends no workspace, as a program's may
 * be; the default allocator is malloc and free. cf_vfmt is its contract: it
 * reads what the format names, writes a terminated text within `cap` and
 * returns its length. proof_fmt.c shows that the library's does (D-136), and
 * formatting each message here made CBMC spend its time there.
 *
 * cbmc-sources: lib/serialize/src/ini.c lib/serialize/src/blob.c
 * cbmc-sources: lib/serialize/src/codec.c lib/text/src/space.c
 * cbmc-sources: lib/text/src/track.c lib/text/src/fail.c lib/text/src/hash.c
 * cbmc-sources: lib/base/src/error.c lib/base/src/value.c
 * cbmc-options: --unwind 9 --unwindset cf_vfmt.0:120 --object-bits 14
 */

#include <configforge/cf_alloc.h>
#include <configforge/cf_error.h>
#include <configforge/cf_port.h>
#include <configforge/cf_serialize.h>

#include <assert.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

extern const cf_codec cf_codec_ini;

#ifndef N
#define N 6
#endif
typedef char cf_proof_n_is_small[(N <= 8) ? 1 : -1];

size_t  nondet_size(void);
char    nondet_char(void);
cf_bool nondet_bool(void);

static int     depth;   /* tables and arrays the reader has open */
static cf_bool over;    /* the root is closed, or a call was refused */
static char    witness; /* what the sink read last */

/* The first and the last byte: CBMC's pointer check refuses the read when
   either lies outside the object `p` points into. */
static void seen(const char* p, size_t n) {
    if (p != NULL && n != 0) {
        witness = p[0];
        witness = p[n - 1];
    }
}

static cf_bool answer(void) {
    if (nondet_bool()) {
        return CF_TRUE;
    }
    over = CF_TRUE;
    return CF_FALSE;
}

static cf_bool sink_begin(void* ctx, const char* name, size_t n) {
    (void)ctx;
    assert(!over);
    assert((depth == 0) == (name == NULL));
    seen(name, n);
    ++depth;
    return answer();
}

static cf_bool sink_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                           cf_bool textual, const cf_loc* at) {
    (void)ctx;
    assert(!over);
    assert(depth > 0);
    assert(textual);
    assert(at->line >= 1);
    seen(name, n);
    assert(v->type == CF_TYPE_TEXT);
    assert(v->u.t.n <= N);
    seen(v->u.t.p, v->u.t.n);
    return answer();
}

static cf_bool sink_end(void* ctx) {
    (void)ctx;
    assert(!over);
    assert(depth > 0);
    --depth;
    if (depth == 0) {
        over = CF_TRUE;
        return nondet_bool();
    }
    return answer();
}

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

/* Byte by byte: CBMC's own copies an array of an unknown length, and ran out
   of memory on that at four bytes. */
void* memcpy(void* to, const void* from, size_t n) {
    size_t i;

    for (i = 0; i < n; ++i) {
        ((char*)to)[i] = ((const char*)from)[i];
    }
    return to;
}

/* The library moves only between two objects here. */
void* memmove(void* to, const void* from, size_t n) {
    return memcpy(to, from, n);
}

size_t cf_vfmt(char* buf, size_t cap, const char* fmt, va_list ap) {
    size_t i;

    for (i = 0; fmt[i] != '\0'; ++i) {
        if (fmt[i] == '%') {
            ++i;
            if (fmt[i] == 'S') {
                const char* p = va_arg(ap, const char*);
                seen(p, va_arg(ap, size_t));
            } else if (fmt[i] == 's') {
                witness = *va_arg(ap, const char*);
            } else {
                assert(fmt[i] == 'u');
                (void)va_arg(ap, unsigned int);
            }
        }
    }
    assert(i != 0 && cap > 1);
    buf[0] = 'm';
    buf[1] = '\0';
    return 1;
}

int main(void) {
    char        data[N];
    size_t      i;
    size_t      n = nondet_size();
    cf_blob     b;
    cf_doc_sink sink = {0};
    cf_error    err  = CF_ERROR_INIT;

    __CPROVER_assume(n <= N);
    for (i = 0; i < N; ++i) {
        data[i] = nondet_char();
    }
    /* The document ends where the object does, so that one read past it is
       outside. */
    cf_blob_mem(&b, data + (N - n), n, "f");

    sink.size        = offsetof(cf_doc_sink, reserve_text);
    sink.begin_table = sink_begin;
    sink.begin_array = sink_begin;
    sink.scalar      = sink_scalar;
    sink.end         = sink_end;

    if (cf_codec_ini.decode(&b, &sink, &err)) {
        assert(depth == 0);
    } else {
        assert(err.code != CF_OK);
        assert(err.reason != CF_REASON_NONE);
        assert(err.message[0] != '\0');
    }
    return 0;
}
