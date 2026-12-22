/*
 * test_weaknesses.c - the weaknesses other parsers had, tried on this one.
 *
 * One function for each row of docs/compliance/known-weaknesses.md that is
 * held, kw_<row>_<slug>, named in the row; gate.weaknesses checks both
 * directions (D-135). A document is read from a block of exactly its own
 * size, with no NUL after it, so that a sanitizer sees one byte too many.
 */

#include <configforge/cf_alloc.h>
#include <configforge/cf_serialize.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cf_test.h"

/* What one read left behind. */
typedef struct kw_result {
    cf_bool  ok;
    int      reason;
    int      scalars;
    int      depth;     /* now */
    int      max_depth; /* the deepest */
    cf_value last;      /* the last scalar; its text is in `text` */
    char     text[64];
    size_t   text_n;
    size_t   used; /* bytes of the arena */
    cf_error err;
} kw_result;

typedef struct kw_state {
    kw_result* r;
    cf_arena*  ar;
} kw_state;

static cf_bool kw_begin(void* ctx, const char* name, size_t n) {
    kw_result* r = ((kw_state*)ctx)->r;

    (void)name;
    (void)n;
    if (++r->depth > r->max_depth) {
        r->max_depth = r->depth;
    }
    return CF_TRUE;
}

static cf_bool kw_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                         cf_bool textual, const cf_loc* at) {
    kw_result* r = ((kw_state*)ctx)->r;

    (void)name;
    (void)n;
    (void)textual;
    (void)at;
    r->scalars++;
    r->last   = *v;
    r->text_n = 0;
    if (v->type == CF_TYPE_TEXT) {
        r->text_n = v->u.t.n;
        memcpy(r->text, v->u.t.p,
               v->u.t.n < sizeof r->text ? v->u.t.n : sizeof r->text);
    }
    return CF_TRUE;
}

static cf_bool kw_end(void* ctx) {
    ((kw_state*)ctx)->r->depth--;
    return CF_TRUE;
}

static char* kw_text(void* ctx, size_t n) {
    return (char*)cf_arena_alloc(((kw_state*)ctx)->ar, n);
}

static void* kw_work(void* ctx, size_t n) {
    return cf_arena_alloc(((kw_state*)ctx)->ar, n);
}

/* Reads the n bytes at `doc` as `format`. CF_FALSE when the build has no
   such reader, and then there is nothing to check. */
static cf_bool kw_read(kw_result* r, const char* format, const char* doc, size_t n) {
    const cf_codec* codec = cf_codec_by_name(format);
    char*           exact;
    cf_blob         b;
    cf_doc_sink     sink;
    kw_state        st;

    memset(r, 0, sizeof *r);
    r->err.size = sizeof r->err;
    cf_error_clear(&r->err);
    if (codec == NULL) {
        return CF_FALSE;
    }
    exact = (char*)malloc(n != 0 ? n : 1u);
    st.r  = r;
    st.ar = cf_arena_new(NULL, 0);
    if (exact == NULL || st.ar == NULL) {
        check(0, "memory for the document");
        free(exact);
        cf_arena_free(st.ar);
        return CF_FALSE;
    }
    if (n != 0) {
        memcpy(exact, doc, n);
    }
    cf_blob_mem(&b, exact, n, "kw");
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof(cf_doc_sink);
    sink.begin_table  = kw_begin;
    sink.begin_array  = kw_begin;
    sink.scalar       = kw_scalar;
    sink.end          = kw_end;
    sink.ctx          = &st;
    sink.reserve_text = kw_text;
    sink.reserve_work = kw_work;
    r->ok             = cf_codec_decode(codec, &b, &sink, &r->err);
    r->reason         = r->err.reason;
    r->used           = cf_arena_used(st.ar);
    cf_arena_free(st.ar);
    free(exact);
    return CF_TRUE;
}

static void kw_say(const kw_result* r, const char* what) {
    printf("  %s: ok=%d reason=%d \"%s\"\n", what, (int)r->ok, r->reason,
           r->err.message);
}

/* The document is refused, for this reason. */
static void kw_refused(const char* format, const char* doc, size_t n, int reason,
                       const char* what) {
    static kw_result r;

    if (kw_read(&r, format, doc, n)) {
        check(!r.ok && r.reason == reason, what);
        if (r.ok || r.reason != reason) {
            kw_say(&r, what);
        }
        cf_error_clear(&r.err);
    }
}

#define KW_REFUSED(format, literal, reason, what)                                      \
    kw_refused(format, literal, sizeof(literal) - 1u, reason, what)

/* cJSON: a NUL in a string literal. */
static void kw_31_cjson_nul(void) {
    KW_REFUSED("json", "{\"a\":\"b\0c\"}", CF_REASON_CONTROL,
               "KW-31: a NUL in a JSON string");
    KW_REFUSED("json", "{\"a\0\":1}", CF_REASON_CONTROL, "KW-31: a NUL in a JSON name");
    KW_REFUSED("json", "{\"a\":\"\\\0\"}", CF_REASON_ESCAPE,
               "KW-31: a NUL after a backslash");
}

/* inih: a NUL after an overlong line. */
static void kw_73_inih_nul(void) {
    static char doc[2048];

    memset(doc, 'x', sizeof doc);
    memcpy(doc, "a = ", 4);
    doc[1000] = '\n';
    doc[1001] = '\0';
    doc[1002] = '\n';
    kw_refused("ini", doc, sizeof doc, CF_REASON_SYNTAX,
               "KW-73: a NUL after an overlong line");
}

int main(void) {
    kw_31_cjson_nul();
    kw_73_inih_nul();
    return cf_test_done();
}
