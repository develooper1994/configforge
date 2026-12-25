/*
 * test_stream.c - a feed read in pieces (M-5, D-173).
 *
 * One: cf_codec_decode_stream against cf_codec_decode. Every text codec
 * compiled in reads its documents whole and through a feed that gives 1,
 * 2, 7 and 4096 bytes a call; the events, the refusal's text and its
 * line:col must be the same. tests/codec holds no format fixtures, so the
 * documents are here: one each codec reads, one it refuses on its third
 * line, and bytes that are not UTF-8. Then what the call itself refuses.
 *
 * Two: the read window (cfi_window): peek and take over a feed of one
 * byte a call, a mark and a rewind inside and beyond the buffer, a feed
 * that fails, a value longer than the window, and UTF-8 with a four-byte
 * character cut at every offset between two reads.
 */

#include <configforge/cf_encoding.h>
#include <configforge/cf_error.h>
#include <configforge/cf_serialize.h>
#include <configforge/cf_text.h>

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "cf_test.h"

/* ------------------------------------------------------------------ *
 * A feed of `step` bytes a call, failing at call `fail_at` (0: never)
 * ------------------------------------------------------------------ */

typedef struct step_feed {
    cf_feed     feed;
    const char* p;
    size_t      n;
    size_t      step;
    unsigned    calls;
    unsigned    fail_at;
    size_t      lie; /* bytes more than the room it was given, once */
} step_feed;

static size_t step_read(void* ctx, char* buf, size_t cap, cf_error* err) {
    step_feed* f = (step_feed*)ctx;
    size_t     k = f->step;

    ++f->calls;
    if (f->fail_at != 0 && f->calls == f->fail_at) {
        (void)cf_error_set(err, CF_E_SOURCE, NULL, f->feed.name, "the disk went away");
        return (size_t)-1;
    }
    if (f->lie != 0) {
        size_t l = f->lie;

        f->lie = 0;
        return cap + l;
    }
    if (k > cap) {
        k = cap;
    }
    if (k > f->n) {
        k = f->n;
    }
    memcpy(buf, f->p, k);
    f->p += k;
    f->n -= k;
    return k;
}

static cf_feed* step_open(step_feed* f, const char* p, size_t n, size_t step,
                          const char* name) {
    memset(f, 0, sizeof *f);
    f->feed.size = sizeof f->feed;
    f->feed.read = step_read;
    f->feed.ctx  = f;
    f->feed.name = name;
    f->p         = p;
    f->n         = n;
    f->step      = step;
    return &f->feed;
}

/* ------------------------------------------------------------------ *
 * A sink that writes the events down
 * ------------------------------------------------------------------ */

typedef struct log_sink {
    char   text[1 << 17];
    size_t n;
    int    over;
} log_sink;

static void log_add(log_sink* l, const char* p, size_t n) {
    if (n == 0) {
        return; /* an element has no name: p is NULL, which memcpy may not take */
    }
    if (n > sizeof l->text - 1u - l->n) {
        l->over = 1;
        return;
    }
    memcpy(l->text + l->n, p, n);
    l->n += n;
    l->text[l->n] = '\0';
}

static void log_str(log_sink* l, const char* s) {
    log_add(l, s, strlen(s));
}

static cf_bool log_table(void* ctx, const char* name, size_t n) {
    log_str((log_sink*)ctx, "{");
    log_add((log_sink*)ctx, name, n);
    log_str((log_sink*)ctx, "\n");
    return CF_TRUE;
}

static cf_bool log_array(void* ctx, const char* name, size_t n) {
    log_str((log_sink*)ctx, "[");
    log_add((log_sink*)ctx, name, n);
    log_str((log_sink*)ctx, "\n");
    return CF_TRUE;
}

static cf_bool log_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                          cf_bool textual, const cf_loc* at) {
    log_sink* l = (log_sink*)ctx;
    char      tmp[96];

    log_add(l, name, n);
    sprintf(tmp, " %s%s ", cf_type_name(v->type), textual ? " textual" : "");
    log_str(l, tmp);
    switch (v->type) {
    case CF_TYPE_BOOL:
        log_str(l, v->u.b ? "true" : "false");
        break;
    case CF_TYPE_INT:
        sprintf(tmp, "%ld", (long)v->u.i);
        log_str(l, tmp);
        break;
#if CF_WITH_REAL
    case CF_TYPE_REAL:
        sprintf(tmp, "%.17g", v->u.r);
        log_str(l, tmp);
        break;
#endif
    case CF_TYPE_TEXT:
        log_add(l, v->u.t.p, v->u.t.n);
        break;
#if !CF_WITH_REAL
    case CF_TYPE_REAL:
#endif
    case CF_TYPE_NULL:
    default:
        break;
    }
    if (at != NULL) {
        sprintf(tmp, " @%u:%u", at->line, at->col);
        log_str(l, tmp);
    }
    log_str(l, "\n");
    return CF_TRUE;
}

static cf_bool log_end(void* ctx) {
    log_str((log_sink*)ctx, "}\n");
    return CF_TRUE;
}

static char* text_room(void* ctx, size_t n) {
    static char buf[1 << 16];

    (void)ctx;
    return (n <= sizeof buf) ? buf : NULL;
}

/* The workspace: a bump allocator, emptied before each read. */
static char   g_work[1 << 20];
static size_t g_work_used;

static void* work_room(void* ctx, size_t n) {
    void* p;

    (void)ctx;
    n = (n + 15u) & ~(size_t)15u;
    if (n > sizeof g_work - g_work_used) {
        return NULL;
    }
    p = g_work + g_work_used;
    g_work_used += n;
    return p;
}

/* A fixed-budget caller may only have room for the first gather block. */
static void* one_work_block(void* ctx, size_t n) {
    return (g_work_used == 0u) ? work_room(ctx, n) : NULL;
}

static void sink_open(cf_doc_sink* s, log_sink* l, cf_bool work) {
    memset(s, 0, sizeof *s);
    memset(l, 0, sizeof *l);
    s->size         = sizeof *s;
    s->begin_table  = log_table;
    s->begin_array  = log_array;
    s->scalar       = log_scalar;
    s->end          = log_end;
    s->ctx          = l;
    s->reserve_text = text_room;
    if (work) {
        s->reserve_work = work_room;
    }
    g_work_used = 0;
}

/* ------------------------------------------------------------------ *
 * Part one: whole against pieces
 * ------------------------------------------------------------------ */

typedef struct doc_case {
    const char* format;
    const char* what;
    const char* text;
} doc_case;

static const doc_case g_docs[] = {
    {"json", "read",
     "{\n  \"a\": 1,\n  \"b\": {\"c\": \"x y\", \"d\": [true, false, null]},\n  \"e\": "
     "-25\n}\n"},
    {"json", "refused", "{\n  \"a\": 1,\n  \"b\": ]\n}\n"},
    {"json5", "read", "// c\n{a: 1, b: 'x',\n c: [1, 2,],}\n"},
    {"json5", "refused", "{\n a: 1,\n b: @\n}\n"},
    {"toml", "read", "a = 1\nb = \"x\"\n[t]\nc = [1, 2]\nd = 2024-01-02\n"},
    {"toml", "refused", "a = 1\nb = 2\nc = = 3\n"},
#if CF_WITH_REAL
    {"toml", "read",
     "a = 1.50000000000000000000000000000000000000000000000000\n"
     "b = 1_0000000000000000000000000000000000000000000000.5e-3\nc = 2\n"},
#endif
    {"toml", "refused",
     "a = 1\nb = 123456789012345678901234567890123456789012345678901234567890\n"},
    {"ini", "read", "; c\n[s]\na = 1\nb = two words\n[t]\nc = x\n"},
    {"ini", "refused", "[s]\na = 1\n[unclosed\n"},
    {"properties", "read", "# c\na = 1\nb : two\\\n  lines\nc=x\n"},
    {"properties", "refused", "a = 1\nb = 2\nc = \\u12G4\n"},
    {"yaml", "read", "a: 1\nb:\n  c: x\n  d: [1, 2]\ne:\n  - p\n  - q\n"},
    {"yaml", "refused", "a: 1\nb: 2\nc: [1, 2\n"},
    {"xml", "read",
     "<?xml version=\"1.0\"?>\n<c>\n  <a>1</a>\n  <b><c>x</c></b>\n</c>\n"},
    {"xml", "refused", "<c>\n  <a>1</a>\n  <b></a>\n</c>\n"},
    {"json", "not UTF-8", "{\n  \"a\": \"x\",\n  \"b\": \"\xC3\x28\"\n}\n"},
    {"toml", "not UTF-8 at the end", "a = 1\nb = \"\xF0\x9D\x84"}};

static const size_t g_steps[] = {1, 2, 7, 4096};

typedef struct outcome {
    cf_bool      ok;
    char         message[512];
    unsigned int line, col;
} outcome;

static void outcome_of(outcome* o, cf_bool ok, const cf_error* err) {
    o->ok         = ok;
    o->message[0] = '\0';
    o->line = o->col = 0;
    if (!ok) {
        size_t n = strlen(err->message);

        if (n >= sizeof o->message) {
            n = sizeof o->message - 1u;
        }
        memcpy(o->message, err->message, n);
        o->message[n] = '\0';
        o->line       = err->where.line;
        o->col        = err->where.col;
    }
}

static log_sink g_whole_log;
static log_sink g_piece_log;

static void one_doc(const doc_case* d) {
    const cf_codec* c = cf_codec_by_name(d->format);
    size_t          n = strlen(d->text);
    size_t          i;
    cf_blob         b;
    cf_doc_sink     sink;
    cf_error        err = CF_ERROR_INIT;
    static outcome  whole, piece; /* off the frame, which has a budget */
    char            what[160];

    if (c == NULL || !cf_codec_can_read(c)) {
        return; /* not in this build */
    }
    sink_open(&sink, &g_whole_log, CF_TRUE);
    cf_blob_mem(&b, d->text, n, "doc");
    outcome_of(&whole, cf_codec_decode(c, &b, &sink, &err), &err);
    cf_error_clear(&err);
    sprintf(what, "%s, %s: read whole as the case says", d->format, d->what);
    check(whole.ok == (strcmp(d->what, "read") == 0 ? CF_TRUE : CF_FALSE), what);

    for (i = 0; i < sizeof g_steps / sizeof g_steps[0]; ++i) {
        step_feed f;

        sink_open(&sink, &g_piece_log, CF_TRUE);
        outcome_of(&piece,
                   cf_codec_decode_stream(
                       c, step_open(&f, d->text, n, g_steps[i], "doc"), &sink, &err),
                   &err);
        cf_error_clear(&err);
        sprintf(what, "%s, %s, %lu bytes a call: ", d->format, d->what,
                (unsigned long)g_steps[i]);
        {
            char w[200];

            sprintf(w, "%sthe same verdict", what);
            check(piece.ok == whole.ok, w);
            if (strstr(whole.message, "is not valid UTF-8") != NULL &&
                c->decode_stream != NULL) {
                /* A stream has given the events before the byte, and has not all of
                   the text to guess its encoding from. */
                char* guess = strstr(whole.message, "; it may be ");

                if (guess != NULL) {
                    *guess = '\0';
                }
            } else {
                sprintf(w, "%sthe same events", what);
                check(g_piece_log.n == g_whole_log.n &&
                          memcmp(g_piece_log.text, g_whole_log.text, g_whole_log.n) ==
                              0,
                      w);
            }
            sprintf(w, "%sthe same refusal", what);
            check_text(piece.message, whole.message, w);
            sprintf(w, "%sthe same line:col", what);
            check(piece.line == whole.line && piece.col == whole.col, w);
        }
    }
}

/* A document of many windows: 2,000 keys. */
static void test_long_doc(void) {
    static char doc[64 * 1024];
    size_t      n = 0, k;

    doc[n++] = '{';
    for (k = 0; k < 2000; ++k) {
        n += (size_t)sprintf(doc + n, "%s\n \"key%lu\": %lu", k ? "," : "",
                             (unsigned long)k, (unsigned long)(k * 7u));
    }
    doc[n++] = '}';
    doc[n]   = '\0';
    {
        doc_case d;

        d.format = "json";
        d.what   = "read";
        d.text   = doc;
        one_doc(&d);
    }
}

static void test_whole_and_pieces(void) {
    size_t i;

    for (i = 0; i < sizeof g_docs / sizeof g_docs[0]; ++i) {
        one_doc(&g_docs[i]);
    }
    test_long_doc();
}

/* What the call refuses before a codec reads. */
static cf_bool g_native_called;

static cf_bool native_stream(const cf_codec* self, cf_feed* in, const cf_doc_sink* out,
                             cf_error* err) {
    (void)self;
    (void)in;
    (void)out;
    (void)err;
    g_native_called = CF_TRUE;
    return CF_TRUE;
}

static void test_refusals(void) {
    const cf_codec* json = cf_codec_by_name("json");
    cf_doc_sink     sink;
    cf_error        err = CF_ERROR_INIT;
    step_feed       f;
    cf_feed_memory  m;
    cf_feed*        feed;

    if (json == NULL) {
        return;
    }
    /* a sink with no workspace cannot hold the whole input */
    sink_open(&sink, &g_piece_log, CF_FALSE);
    check(!cf_codec_decode_stream(json, cf_feed_mem(&m, "{}", 2, "m"), &sink, &err),
          "a sink without reserve_work is refused");
    check(err.code == CF_E_CAPABILITY, "as a capability it lacks");
    has(err.message, "give it reserve_work", "and says what to give it");
    cf_error_clear(&err);

    /* Short reads and EOF use the first block's free tail. */
    sink_open(&sink, &g_piece_log, CF_TRUE);
    sink.reserve_work = one_work_block;
    feed              = step_open(&f, "{}", 2u, 1u, "fixed");
    check(cf_codec_decode_stream(json, feed, &sink, &err),
          "short reads fit in one gather block");
    check(f.calls == 3u && g_piece_log.n != 0u,
          "two bytes and EOF reached the decoder");
    cf_error_clear(&err);

    /* a feed without its size */
    sink_open(&sink, &g_piece_log, CF_TRUE);
    feed       = cf_feed_mem(&m, "{}", 2, "m");
    feed->size = 0;
    check(!cf_codec_decode_stream(json, feed, &sink, &err), "a feed without its size");
    check(err.code == CF_E_CAPABILITY, "is refused as a capability");
    cf_error_clear(&err);
    check(!cf_codec_decode_stream(json, NULL, &sink, &err), "no feed is refused");
    cf_error_clear(&err);

    /* a read that fails: its own error, as it set it */
    sink_open(&sink, &g_piece_log, CF_TRUE);
    feed      = step_open(&f, "{\"a\": 1}", 8, 2, "f");
    f.fail_at = 3;
    check(!cf_codec_decode_stream(json, feed, &sink, &err), "a failing read fails");
    check_text(err.message, "the disk went away", "with the feed's own message");
    check(g_piece_log.n == 0, "and the codec read nothing");
    cf_error_clear(&err);

    /* a read that returns more than it was given room for */
    sink_open(&sink, &g_piece_log, CF_TRUE);
    feed  = step_open(&f, "{}", 2, 2, "f");
    f.lie = 5;
    check(!cf_codec_decode_stream(json, feed, &sink, &err),
          "a read past its room is refused");
    has(err.message, "more bytes than it was given room for", "and says so");
    cf_error_clear(&err);

    /* a codec that writes only */
    {
        cf_codec wo = *json;

        wo.caps &= ~(unsigned)CF_CODEC_READ;
        sink_open(&sink, &g_piece_log, CF_TRUE);
        check(!cf_codec_decode_stream(&wo, cf_feed_mem(&m, "{}", 2, "m"), &sink, &err),
              "a codec that does not read is refused");
        has(err.message, "can be written but not read", "as cf_codec_decode says it");
        cf_error_clear(&err);
    }

    /* a codec with a stream of its own is given the feed */
    {
        cf_codec native = *json;

        native.decode_stream = native_stream;
        g_native_called      = CF_FALSE;
        sink_open(&sink, &g_piece_log, CF_TRUE);
        check(
            cf_codec_decode_stream(&native, cf_feed_mem(&m, "{}", 2, "m"), &sink, &err),
            "a codec's own decode_stream is called");
        check(g_native_called, "and it is the one that read");
        /* not when its size stops before the member (a codec from before 2.4) */
        native.size     = offsetof(cf_codec, decode_stream);
        g_native_called = CF_FALSE;
        sink_open(&sink, &g_piece_log, CF_TRUE);
        check(
            cf_codec_decode_stream(&native, cf_feed_mem(&m, "{}", 2, "m"), &sink, &err),
            "a codec from before 2.4 reads by the fallback");
        check(!g_native_called, "and its bytes past its size are not read");
        cf_error_clear(&err);
    }
}

/* ------------------------------------------------------------------ *
 * Part two: the window
 * ------------------------------------------------------------------ */

static const char g_lines[] =
    "first line\nsecond line, longer than the first\n\nfourth\nfifth and last";

/* Everything, through a window of `cap` bytes, `step` bytes a read, `want`
   bytes a peek: the bytes come out as they went in. */
static void window_copy(size_t cap, size_t step, size_t want) {
    char       buf[64];
    char       out[sizeof g_lines];
    size_t     n = 0;
    step_feed  f;
    cfi_window w;
    cf_error   err = CF_ERROR_INIT;
    char       what[96];

    cfi_window_open(&w, step_open(&f, g_lines, sizeof g_lines - 1u, step, "w"), buf,
                    cap, &err);
    for (;;) {
        const char* p;
        size_t      got  = cfi_window_peek(&w, &p, want);
        size_t      take = (got < want) ? got : want;

        if (got == 0) {
            break;
        }
        memcpy(out + n, p, take);
        n += take;
        cfi_window_take(&w, take);
    }
    sprintf(what, "window %lu, %lu a read, %lu a peek: every byte, in order",
            (unsigned long)cap, (unsigned long)step, (unsigned long)want);
    check(n == sizeof g_lines - 1u && memcmp(out, g_lines, n) == 0, what);
    check(!cfi_window_failed(&w), "and nothing failed");
}

static void test_window_copy(void) {
    window_copy(16, 1, 1);
    window_copy(16, 1, 5);
    window_copy(16, 7, 16);
    window_copy(64, 3, 9);
    window_copy(17, 64, 4);
}

/* The place, as the same bytes read whole have it. */
static void test_window_place(void) {
    char       buf[16];
    step_feed  f;
    cfi_window w;
    cf_error   err = CF_ERROR_INIT;
    size_t     at;
    int        all = 1;

    cfi_window_open(&w, step_open(&f, g_lines, sizeof g_lines - 1u, 1, "w"), buf,
                    sizeof buf, &err);
    for (at = 0; at < sizeof g_lines - 1u; ++at) {
        const char* p;
        cf_u32      line, col, wl, wc;

        cf_text_place(g_lines, at, 1, &line, &col);
        cfi_window_place(&w, &wl, &wc);
        if (wl != line || wc != col) {
            all = 0;
        }
        (void)cfi_window_peek(&w, &p, 1);
        cfi_window_take(&w, 1);
    }
    check(all, "the place of every byte is cf_text_place's");
}

/* At every byte: a look four ahead and back again, then the place, which
   is counted again from the oldest byte the window still holds. */
static void test_window_place_after_rewind(void) {
    char       buf[16];
    step_feed  f;
    cfi_window w;
    cf_error   err = CF_ERROR_INIT;
    size_t     at;
    int        back = 1, all = 1;

    cfi_window_open(&w, step_open(&f, g_lines, sizeof g_lines - 1u, 3, "w"), buf,
                    sizeof buf, &err);
    for (at = 0; at < sizeof g_lines - 1u; ++at) {
        const char* p;
        cf_u32      line, col, wl, wc;
        size_t      mark = cfi_window_mark(&w);
        size_t      got  = cfi_window_peek(&w, &p, 4);

        cfi_window_take(&w, got);
        if (!cfi_window_rewind(&w, mark)) {
            back = 0;
        }
        cf_text_place(g_lines, at, 1, &line, &col);
        cfi_window_place(&w, &wl, &wc);
        if (wl != line || wc != col) {
            all = 0;
        }
        cfi_window_take(&w, 1);
    }
    check(back, "a look of four bytes ahead always comes back");
    check(all, "and the place after it is cf_text_place's");
}

/* A peek that needs room drops the oldest bytes, no more than it needs,
   so a recent mark is still held. */
static void test_window_keeps_look_back(void) {
    char        buf[16];
    step_feed   f;
    cfi_window  w;
    cf_error    err = CF_ERROR_INIT;
    const char* p;
    size_t      mark;

    cfi_window_open(&w, step_open(&f, g_lines, sizeof g_lines - 1u, 16, "w"), buf,
                    sizeof buf, &err);
    (void)cfi_window_peek(&w, &p, 10);
    cfi_window_take(&w, 10);
    mark = cfi_window_mark(&w);
    (void)cfi_window_peek(&w, &p, 2);
    cfi_window_take(&w, 2);
    check(cfi_window_peek(&w, &p, 8) == 8, "a peek past the end of the buffer");
    check(cfi_window_rewind(&w, mark), "keeps the bytes it does not need the room of");
    check(cfi_window_peek(&w, &p, 2) >= 2 && memcmp(p, g_lines + 10, 2) == 0,
          "and they are the marked ones");
}

/* A byte at a time through a buffer that stays full: the buffer moves once
   for many bytes, so the feed is asked far fewer times than bytes read. */
static size_t g_asked;

static size_t counted_read(void* ctx, char* buf, size_t cap, cf_error* err) {
    (void)ctx;
    (void)err;
    ++g_asked;
    memset(buf, 'x', cap);
    return cap;
}

static void test_window_byte_steps(void) {
    static char buf[4096];
    cf_feed     feed;
    cfi_window  w;
    cf_error    err = CF_ERROR_INIT;
    const char* p;
    size_t      i;

    memset(&feed, 0, sizeof feed);
    feed.size = sizeof feed;
    feed.read = counted_read;
    feed.name = "w";
    g_asked   = 0;
    cfi_window_open(&w, &feed, buf, sizeof buf, &err);
    for (i = 0; i < 4u * sizeof buf && cfi_window_peek(&w, &p, 1) >= 1u; ++i) {
        cfi_window_take(&w, 1);
    }
    check(i == 4u * sizeof buf, "every byte is read");
    check(g_asked <= 32u, "in few reads, not one for each byte");
    check(cfi_window_rewind(&w, cfi_window_mark(&w) - 3500u),
          "and most of the buffer is still behind");
}

/* #230: a look ahead that the input's end cuts short, in a buffer with a
   free tail, drops nothing: all 12 bytes fit in the 16. */
static void test_window_short_look_ahead(void) {
    char        buf[16];
    step_feed   f;
    cfi_window  w;
    cf_error    err = CF_ERROR_INIT;
    const char* p;
    size_t      mark;

    cfi_window_open(&w, step_open(&f, "0123456789ab", 12, 16, "w"), buf, sizeof buf,
                    &err);
    mark = cfi_window_mark(&w);
    check(cfi_window_peek(&w, &p, 8) >= 8u, "eight ahead");
    cfi_window_take(&w, 8);
    check(cfi_window_peek(&w, &p, 12) == 4u, "the input ends four bytes on");
    check(cfi_window_rewind(&w, mark), "the mark is still in the buffer");
    check(cfi_window_peek(&w, &p, 12) == 12u && memcmp(p, "0123456789ab", 12) == 0,
          "and the whole input after it");
    cf_error_clear(&err);
}

static void test_window_rewind(void) {
    char        buf[16];
    step_feed   f;
    cfi_window  w;
    cf_error    err = CF_ERROR_INIT;
    const char* p;
    size_t      mark, far;
    cf_u32      line, col, l2, c2;

    cfi_window_open(&w, step_open(&f, g_lines, sizeof g_lines - 1u, 1, "w"), buf,
                    sizeof buf, &err);
    (void)cfi_window_peek(&w, &p, 8);
    cfi_window_take(&w, 8);
    mark = cfi_window_mark(&w);
    cfi_window_place(&w, &line, &col);
    (void)cfi_window_peek(&w, &p, 6);
    cfi_window_take(&w, 6); /* past the first LF */
    check(cfi_window_rewind(&w, mark), "a rewind inside the window");
    cfi_window_place(&w, &l2, &c2);
    check(l2 == line && c2 == col, "comes back to the place of the mark");
    check(cfi_window_peek(&w, &p, 3) >= 3 && memcmp(p, g_lines + 8, 3) == 0,
          "and to its bytes");

    far = cfi_window_mark(&w);
    while (cfi_window_mark(&w) < far + 40u) {
        if (cfi_window_peek(&w, &p, 4) == 0) {
            break;
        }
        cfi_window_take(&w, 4);
    }
    (void)cfi_window_peek(&w, &p, 16); /* the buffer is full ahead */
    check(!cfi_window_rewind(&w, far), "a mark whose bytes are gone is refused");
    check(!cfi_window_rewind(&w, cfi_window_mark(&w) + 1u),
          "and a mark ahead of the cursor");
    check(cfi_window_peek(&w, &p, 16) == 16, "a peek holds the whole buffer at most");
    check(cfi_window_peek(&w, &p, 100) == 16, "and not more, whatever it asks");
}

static void test_window_failures(void) {
    char        buf[16];
    step_feed   f;
    cfi_window  w;
    cf_error    err = CF_ERROR_INIT;
    const char* p;
    size_t      got;

    cfi_window_open(&w, step_open(&f, g_lines, sizeof g_lines - 1u, 1, "w"), buf,
                    sizeof buf, &err);
    f.fail_at = 3;
    got       = cfi_window_peek(&w, &p, 8);
    check(got == 2, "a feed failing on its third call gives the two bytes before it");
    check(cfi_window_failed(&w), "and the window has failed");
    check_text(err.message, "the disk went away", "with the feed's own error");
    cf_error_clear(&err);

    cfi_window_open(&w, step_open(&f, g_lines, sizeof g_lines - 1u, 4, "w"), buf,
                    sizeof buf, &err);
    (void)cfi_window_peek(&w, &p, 3);
    cfi_window_take(&w, 3);
    check(!cfi_window_too_long(&w), "a value too long is refused");
    check(err.reason == CF_REASON_BUDGET, "for the budget");
    has(err.message, "longer than the read window (16 bytes", "naming the window");
    check(err.where.line == 1 && err.where.col == 4, "at its first byte");
    cf_error_clear(&err);

    cfi_window_open(&w, NULL, buf, sizeof buf, &err);
    check(cfi_window_failed(&w), "a window with no feed has failed");
    cf_error_clear(&err);
}

/* A four-byte character at every offset across two reads. */
static void test_window_utf8(void) {
    static const char clef[] = "\xF0\x9D\x84\x9E"; /* U+1D11E */
    size_t            pad, step;
    int               all = 1;

    for (step = 1; step <= 6; ++step) {
        for (pad = 0; pad < 6; ++pad) {
            char        doc[32];
            char        buf[16];
            size_t      n = 0, k;
            step_feed   f;
            cfi_window  w;
            cf_error    err = CF_ERROR_INIT;
            const char* p;
            size_t      got;

            for (k = 0; k < pad; ++k) {
                doc[n++] = 'a';
            }
            memcpy(doc + n, clef, 4);
            n += 4;
            doc[n++] = 'z';
            cfi_window_open(&w, step_open(&f, doc, n, step, "u"), buf, sizeof buf,
                            &err);
            cfi_window_utf8(&w);
            got = cfi_window_peek(&w, &p, n);
            if (got != n || memcmp(p, doc, n) != 0 || cfi_window_failed(&w)) {
                all = 0;
            }
            cf_error_clear(&err);
        }
    }
    check(all, "a four-byte character cut at every offset is read whole");
}

/* A byte that is not UTF-8: the place and the words of the check over
   the whole input. */
static void utf8_refused(const char* doc, size_t step, const char* what) {
    char        buf[16];
    step_feed   f;
    cfi_window  w;
    cf_error    err   = CF_ERROR_INIT;
    cf_error    whole = CF_ERROR_INIT;
    const char* p;
    size_t      n = strlen(doc);
    char        line[160];

    check(!cf_encoding_check("u", doc, n, &whole), "the check over the whole refuses");
    cfi_window_open(&w, step_open(&f, doc, n, step, "u"), buf, sizeof buf, &err);
    cfi_window_utf8(&w);
    for (;;) {
        size_t got = cfi_window_peek(&w, &p, 4);

        if (got == 0) {
            break;
        }
        cfi_window_take(&w, got);
    }
    sprintf(line, "%s, %lu a read: refused", what, (unsigned long)step);
    check(cfi_window_failed(&w), line);
    sprintf(line, "%s, %lu a read: the place of the whole check", what,
            (unsigned long)step);
    check(err.where.line == whole.where.line && err.where.col == whole.where.col &&
              err.offset == whole.offset,
          line);
    sprintf(line, "%s, %lu a read: its reason", what, (unsigned long)step);
    check(err.reason == CF_REASON_UTF8, line);
    has(whole.message, err.message, "the window's words begin the check's");
    cf_error_clear(&err);
    cf_error_clear(&whole);
}

static void test_window_utf8_refused(void) {
    size_t step;

    for (step = 1; step <= 5; ++step) {
        utf8_refused("ab\ncd\xC3(", step, "a lead with no continuation");
        utf8_refused("ab\ncd\xF0\x9D\x84", step, "a sequence cut by the end");
        utf8_refused("x\n\n\xED\xA0\x80", step, "a surrogate");
        utf8_refused("\xC0\xAF", step, "an overlong form");
    }
}

/* A place is the same text at every room, cut where the room ends. */
static void test_place_text(void) {
    static const char full[] = "a.toml:4294967295:4294967295";
    const size_t      len    = sizeof full - 1u;
    char              buf[96];
    cf_loc            at;
    size_t            cap;
    int               ok = 1;

    memset(&at, 0, sizeof at);
    at.file = "a.toml";
    at.line = 4294967295u;
    at.col  = 4294967295u;
    for (cap = 1; cap <= sizeof buf; ++cap) {
        const size_t kept = (cap - 1u < len) ? cap - 1u : len;

        memset(buf, 'x', sizeof buf);
        ok = ok && cf_loc_text(&at, buf, cap) == len && strlen(buf) == kept &&
             memcmp(buf, full, kept) == 0;
    }
    check(ok, "a place is whole or cut at its room");
    check(cf_loc_text(&at, NULL, 0) == len, "and measured with none");
    at.line = 7u;
    at.col  = 0u;
    check(cf_loc_text(&at, buf, sizeof buf) == 8u && strcmp(buf, "a.toml:7") == 0,
          "a column of zero is one nobody counted, and is left out");
}

int main(void) {
    test_place_text();
    test_whole_and_pieces();
    test_refusals();
    test_window_copy();
    test_window_place();
    test_window_rewind();
    test_window_byte_steps();
    test_window_short_look_ahead();
    test_window_place_after_rewind();
    test_window_keeps_look_back();
    test_window_failures();
    test_window_utf8();
    test_window_utf8_refused();
    return cf_test_done();
}
