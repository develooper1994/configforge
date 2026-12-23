/*
 * window.c - the read window over a feed (D-173). C89.
 *
 * A streaming reader sees its input through a buffer it supplies: peek
 * fills the buffer from the feed, take moves past bytes, and a mark is a
 * place to come back to while its bytes are held. When the buffer has no
 * room to read into, the bytes already taken are dropped, oldest first: as
 * many as the read needs, and an eighth of the buffer at least, so reading
 * a byte at a time stays linear. Lines end at LF and columns count bytes
 * (cf_text_place), so a refusal names the place of the input read whole.
 */

#include "doc_sink_internal.h"
#include "window_internal.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_text.h"

#include <stddef.h>
#include <string.h>

CF_STATIC_ASSERT(CF_STREAM_WINDOW >= 256, stream_window_at_least_256);

/* ------------------------------------------------------------------ *
 * UTF-8 across reads
 * ------------------------------------------------------------------ */

/* How many bytes the sequence that starts with b has; 0 when no sequence
   starts with it (a continuation byte, C0, C1, F5 to FF). */
static size_t utf8_len(unsigned char b) {
    if (b < 0x80u) {
        return 1;
    }
    if (b >= 0xC2u && b <= 0xDFu) {
        return 2;
    }
    if (b >= 0xE0u && b <= 0xEFu) {
        return 3;
    }
    if (b >= 0xF0u && b <= 0xF4u) {
        return 4;
    }
    return 0;
}

/* Whether k bytes, fewer than their sequence needs, can still become one:
   each a continuation byte, the second in the range its lead allows (no
   overlong form, no surrogate, nothing past U+10FFFF). */
static cf_bool utf8_could_finish(const unsigned char* p, size_t k) {
    size_t i;

    if (k == 0 || utf8_len(p[0]) <= k) {
        return CF_FALSE;
    }
    for (i = 1; i < k; ++i) {
        if ((p[i] & 0xC0u) != 0x80u) {
            return CF_FALSE;
        }
    }
    if (k >= 2) {
        if ((p[0] == 0xE0u && p[1] < 0xA0u) || (p[0] == 0xEDu && p[1] > 0x9Fu) ||
            (p[0] == 0xF0u && p[1] < 0x90u) || (p[0] == 0xF4u && p[1] > 0x8Fu)) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}

/* The line and column of buf[at], counted from the place of buf[from]. */
static void window_place_of(const cfi_window* w, size_t from, cf_u32 line,
                            size_t line_start, size_t at, cf_u32* out_line,
                            cf_u32* out_col) {
    size_t i;

    for (i = from; i < at; ++i) {
        if (w->buf[i] == '\n') {
            ++line;
            line_start = w->base + i + 1u;
        }
    }
    *out_line = line;
    *out_col  = (cf_u32)(w->base + at - line_start) + 1u;
}

/* The bytes from w->checked to w->end, checked: the window fails at the
   first that is not UTF-8, or holds a sequence the feed has not finished
   back from the reader until it has. */
static void window_check(cfi_window* w) {
    static const char    digits[] = "0123456789ABCDEF";
    const unsigned char* u        = (const unsigned char*)w->buf;
    size_t               v, at;
    char                 hex[3];
    cf_u32               line, col;

    if (!w->utf8) {
        w->checked = w->end;
        return;
    }
    v  = cf_text_utf8_valid(w->buf + w->checked, w->end - w->checked);
    at = w->checked + v;
    if (at == w->end) {
        w->checked = w->end;
        return;
    }
    if (!w->eof && utf8_could_finish(u + at, w->end - at)) {
        w->checked = at; /* cut by the read: the next one finishes it */
        return;
    }
    hex[0] = digits[(u[at] >> 4) & 15u];
    hex[1] = digits[u[at] & 15u];
    hex[2] = '\0';
    window_place_of(w, w->pos, w->line, w->line_start, at, &line, &col);
    w->failed  = CF_TRUE;
    w->checked = at;
    (void)cf_text_fail_at(w->err, CF_E_SOURCE, w->feed->name, (unsigned int)line,
                          (unsigned int)col, w->base + at, CF_REASON_UTF8,
                          "byte 0x%s is not valid UTF-8", hex);
}

/* ------------------------------------------------------------------ *
 * The window
 * ------------------------------------------------------------------ */

void cfi_window_open(cfi_window* w, cf_feed* feed, char* buf, size_t cap,
                     cf_error* err) {
    memset(w, 0, sizeof *w);
    w->feed            = feed;
    w->err             = err;
    w->buf             = buf;
    w->cap             = cap;
    w->line            = 1;
    w->base_line       = 1;
    w->line_start      = 0;
    w->base_line_start = 0;
    if (feed == NULL || feed->read == NULL || buf == NULL || cap == 0) {
        w->failed = CF_TRUE;
        (void)cf_error_set(err, CF_E_CAPABILITY, NULL, NULL,
                           "a read window needs a feed and a buffer");
    }
}

void cfi_window_utf8(cfi_window* w) {
    w->utf8 = CF_TRUE;
}

/* Room at the end of the buffer for a read. While its tail is free nothing
   is dropped: the read may end the input there, and a mark stays good. In
   a full buffer the bytes taken are dropped, oldest first, as many as
   `want` bytes ahead need, and an eighth of the buffer at least: the move
   then costs at most seven bytes copied for each one read. */
static void window_make_room(cfi_window* w, size_t want) {
    size_t drop = (w->cap / 8u) + 1u;
    size_t i;

    if (w->end < w->cap) {
        return;
    }
    if (w->pos + want > w->cap + drop) {
        drop = w->pos + want - w->cap;
    }
    if (drop > w->pos) {
        drop = w->pos;
    }
    if (drop == 0) {
        return;
    }
    for (i = 0; i < drop; ++i) {
        if (w->buf[i] == '\n') {
            ++w->base_line;
            w->base_line_start = w->base + i + 1u;
        }
    }
    memmove(w->buf, w->buf + drop, w->end - drop);
    w->base += drop;
    w->pos -= drop;
    w->end -= drop;
    w->checked -= drop;
}

size_t cfi_window_peek(cfi_window* w, const char** p, size_t want) {
    if (want > w->cap) {
        want = w->cap;
    }
    while (!w->failed && !w->eof && w->checked - w->pos < want) {
        size_t room, got;

        window_make_room(w, want);
        room = w->cap - w->end;
        if (room == 0) {
            break; /* all of it ahead and not yet whole: no more fits */
        }
        got = w->feed->read(w->feed->ctx, w->buf + w->end, room, w->err);
        if (got == (size_t)-1) {
            w->failed = CF_TRUE;
            break;
        }
        if (got > room) {
            w->failed = CF_TRUE;
            (void)cf_error_set(w->err, CF_E_SOURCE, NULL, w->feed->name,
                               "the feed '%s' returned more bytes than it was given "
                               "room for",
                               (w->feed->name != NULL) ? w->feed->name : "");
            break;
        }
        if (got == 0) {
            w->eof = CF_TRUE;
        }
        w->end += got;
        window_check(w);
    }
    *p = w->buf + w->pos;
    return w->checked - w->pos;
}

void cfi_window_take(cfi_window* w, size_t n) {
    size_t i;

    if (n > w->checked - w->pos) {
        n = w->checked - w->pos;
    }
    for (i = w->pos; i < w->pos + n; ++i) {
        if (w->buf[i] == '\n') {
            ++w->line;
            w->line_start = w->base + i + 1u;
        }
    }
    w->pos += n;
}

size_t cfi_window_mark(const cfi_window* w) {
    return w->base + w->pos;
}

cf_bool cfi_window_rewind(cfi_window* w, size_t mark) {
    size_t at;

    if (mark < w->base || mark > w->base + w->pos) {
        return CF_FALSE;
    }
    /* The place of the mark, counted again from buf[0]: a rewind is rare,
       and the window keeps the place of buf[0] for it. */
    at            = mark - w->base;
    w->line       = w->base_line;
    w->line_start = w->base_line_start;
    w->pos        = 0;
    cfi_window_take(w, at);
    return CF_TRUE;
}

cf_bool cfi_window_failed(const cfi_window* w) {
    return w->failed;
}

void cfi_window_place(const cfi_window* w, cf_u32* line, cf_u32* col) {
    *line = w->line;
    *col  = (cf_u32)(w->base + w->pos - w->line_start) + 1u;
}

cf_bool cfi_window_too_long(cfi_window* w) {
    cf_u32 line, col;

    cfi_window_place(w, &line, &col);
    w->failed = CF_TRUE;
    return cf_text_fail_at(w->err, CF_E_SOURCE, w->feed->name, (unsigned int)line,
                           (unsigned int)col, w->base + w->pos, CF_REASON_BUDGET,
                           "a value is longer than the read window (%zu bytes, "
                           "CF_STREAM_WINDOW)",
                           w->cap);
}

/* ------------------------------------------------------------------ *
 * What a native reader keeps
 * ------------------------------------------------------------------ */

cf_bool cfi_window_sink(cfi_window* w, cf_feed* feed, const cf_doc_sink* out,
                        cf_error* err) {
    char* buf;

    if (out == NULL || !cfi_doc_sink_has_work(out)) {
        return cf_error_set(err, CF_E_CAPABILITY, NULL, feed->name,
                            "this sink has no room for a read window; give it "
                            "reserve_work");
    }
    buf = (char*)out->reserve_work(out->ctx, (size_t)CF_STREAM_WINDOW);
    if (buf == NULL) {
        return cf_error_set(err, CF_E_MEMORY, NULL, feed->name,
                            "no room for a read window of %zu bytes",
                            (size_t)CF_STREAM_WINDOW);
    }
    cfi_window_open(w, feed, buf, (size_t)CF_STREAM_WINDOW, err);
    return CF_TRUE;
}

size_t cfi_window_gather(cfi_window* w, const cf_doc_sink* out, cfi_gather* g,
                         size_t have, cf_u64 n, cf_bool* full) {
    size_t got = 0;

    for (;;) {
        const char* p    = NULL;
        size_t      here = ((cf_u64)got < n) ? cfi_window_peek(w, &p, 1u) : 0u;

        if ((cf_u64)here > n - (cf_u64)got) {
            here = (size_t)(n - (cf_u64)got);
        }
        if (!cf_sink_grow(out, &g->p, &g->cap, have + got, have + got + here + 1u)) {
            *full = CF_TRUE;
            return got;
        }
        if (here == 0u) {
            return got;
        }
        memcpy(g->p + have + got, p, here);
        cfi_window_take(w, here);
        got += here;
    }
}

size_t cfi_window_skip(cfi_window* w, cf_u64 n) {
    size_t got = 0;

    while ((cf_u64)got < n) {
        const char* p    = NULL;
        size_t      here = cfi_window_peek(w, &p, 1u);

        if (here == 0u) {
            break;
        }
        if ((cf_u64)here > n - (cf_u64)got) {
            here = (size_t)(n - (cf_u64)got);
        }
        cfi_window_take(w, here);
        got += here;
    }
    return got;
}

void cfi_view_fill(cfi_view* v, cf_u64 n) {
    const char* p = NULL;
    size_t want = (n > (cf_u64)CF_STREAM_WINDOW) ? (size_t)CF_STREAM_WINDOW : (size_t)n;
    size_t got;

    if (v->w == NULL) {
        return;
    }
    cfi_window_take(v->w, (size_t)(v->p - v->base));
    v->off  = cfi_window_mark(v->w);
    got     = cfi_window_peek(v->w, &p, want);
    v->base = (const unsigned char*)p;
    v->p    = v->base;
    v->end  = v->base + got;
}

cf_bool cfi_view_ended(cfi_view* v) {
    if (v->w != NULL) {
        if (cfi_window_failed(v->w)) {
            return CF_FALSE;
        }
        v->cut   = CF_TRUE;
        v->total = cfi_view_at(v) + cfi_view_left(v);
    }
    return CF_TRUE;
}

size_t cfi_view_gather(cfi_view* v, const cf_doc_sink* out, cfi_gather* g, size_t have,
                       cf_u64 n, cf_bool* full) {
    size_t got;

    cfi_window_take(v->w, (size_t)(v->p - v->base));
    got = cfi_window_gather(v->w, out, g, have, n, full);
    /* What the window holds now is asked for again. */
    v->base = (const unsigned char*)v->w->buf;
    v->p    = v->base;
    v->end  = v->base;
    v->off  = cfi_window_mark(v->w);
    return got;
}
