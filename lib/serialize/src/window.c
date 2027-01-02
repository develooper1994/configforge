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
    if ((b >= 0xC2u) && (b <= 0xDFu)) {
        return 2;
    }
    if ((b >= 0xE0u) && (b <= 0xEFu)) {
        return 3;
    }
    if ((b >= 0xF0u) && (b <= 0xF4u)) {
        return 4;
    }
    return 0;
}

/* Whether k bytes, fewer than their sequence needs, can still become one:
   each a continuation byte, the second in the range its lead allows (no
   overlong form, no surrogate, nothing past U+10FFFF). */
static cf_bool utf8_could_finish(const unsigned char* p, size_t k) {
    size_t i;

    if ((k == 0u) || (utf8_len(p[0]) <= k)) {
        return CF_FALSE;
    }
    for (i = 1; i < k; ++i) {
        if ((p[i] & 0xC0u) != 0x80u) {
            return CF_FALSE;
        }
    }
    if (k >= 2u) {
        if (((p[0] == 0xE0u) && (p[1] < 0xA0u)) ||
            ((p[0] == 0xEDu) && (p[1] > 0x9Fu)) ||
            ((p[0] == 0xF0u) && (p[1] < 0x90u)) ||
            ((p[0] == 0xF4u) && (p[1] > 0x8Fu))) {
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
    size_t               v;
    size_t               at;
    char                 hex[3];
    cf_u32               line;
    cf_u32               col;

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
    (void)memset(w, 0, sizeof *w);
    w->feed            = feed;
    w->err             = err;
    w->buf             = buf;
    w->cap             = cap;
    w->line            = 1;
    w->base_line       = 1;
    w->line_start      = 0;
    w->base_line_start = 0;
    if ((feed == NULL) || (feed->read == NULL) || (buf == NULL) || (cap == 0u)) {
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
    if ((w->pos + want) > (w->cap + drop)) {
        drop = w->pos + want - w->cap;
    }
    if (drop > w->pos) {
        drop = w->pos;
    }
    if (drop == 0u) {
        return;
    }
    for (i = 0; i < drop; ++i) {
        if (w->buf[i] == '\n') {
            ++w->base_line;
            w->base_line_start = w->base + i + 1u;
        }
    }
    (void)memmove(w->buf, w->buf + drop, w->end - drop);
    w->base += drop;
    w->pos -= drop;
    w->end -= drop;
    w->checked -= drop;
}

size_t cfi_window_peek(cfi_window* w, const char** p, size_t want) {
    if (want > w->cap) {
        want = w->cap;
    }
    while (!w->failed && !w->eof && ((w->checked - w->pos) < want)) {
        size_t room;
        size_t got;

        window_make_room(w, want);
        room = w->cap - w->end;
        if (room == 0u) {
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
        if (got == 0u) {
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

    if (n > (w->checked - w->pos)) {
        n = w->checked - w->pos;
    }
    for (i = w->pos; i < (w->pos + n); ++i) {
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

    if ((mark < w->base) || (mark > (w->base + w->pos))) {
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
    cf_u32 line;
    cf_u32 col;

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

    if ((out == NULL) || !cfi_doc_sink_has_work(out)) {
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

        if ((cf_u64)here > (n - (cf_u64)got)) {
            here = (size_t)(n - (cf_u64)got);
        }
        if (!cf_sink_grow(out, &g->p, &g->cap, have + got, have + got + here + 1u)) {
            *full = CF_TRUE;
            return got;
        }
        if (here == 0u) {
            return got;
        }
        (void)memcpy(g->p + have + got, p, here);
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
        if ((cf_u64)here > (n - (cf_u64)got)) {
            here = (size_t)(n - (cf_u64)got);
        }
        cfi_window_take(w, here);
        got += here;
    }
    return got;
}

void cfi_place_anew(cfi_place* at, const char* name, size_t off) {
    /* What every place begins with: seven bytes at least before the first digit. */
    static const char tail[] = ", byte ";
    const size_t      room   = sizeof(at->where) - 1u - (sizeof(tail) - 1u) - 20u;
    size_t            from   = strlen(name);
    size_t            digits;
    size_t            i;

    from = (from > room) ? room : from;
    if (at->n == 0u) {
        (void)memcpy(at->where, name, from);
        (void)memcpy(&at->where[from], tail, sizeof(tail) - 1u);
    }
    from += sizeof(tail) - 1u;
    digits = cf_u64_to_text((cf_u64)off, &at->where[from], sizeof at->where - from);
    at->loc.file = at->where;
    at->loc.line = 0;
    at->loc.col  = 0;
    at->off      = off;
    at->n        = from + digits;
    at->until    = 1u;
    at->low      = 0u;
    at->fill     = 0u;
    for (i = 0u; i < 8u; ++i) {
        const cf_u64 c = (cf_u64)(unsigned char)at->where[(at->n - 8u) + i];

        at->low <<= 8;
        at->fill <<= 8;
        if ((8u - i) <= digits) {
            at->low |= c & 0x0Fu;
            at->fill |= 0x30u;
            at->until *= 10u;
        } else {
            at->fill |= c;
        }
    }
    if (digits > 8u) {
        const size_t whole = off - (off % at->until);

        /* 0, and so written whole each time, for the last of what a size can be */
        at->until = (whole <= ((size_t)-1 - at->until)) ? (whole + at->until) : 0u;
    }
}

void cfi_view_fill(cfi_view* v, cf_u64 n) {
    const char* p = NULL;
    size_t want = (n > (cf_u64)CF_STREAM_WINDOW) ? (size_t)CF_STREAM_WINDOW : (size_t)n;
    size_t got;

    if (!cfi_streamed(v->w)) {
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
    if (cfi_streamed(v->w) && cfi_window_failed(v->w)) {
        return CF_FALSE;
    }
    v->cut   = CF_TRUE;
    v->total = cfi_view_at(v) + cfi_view_left(v);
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

/* ------------------------------------------------------------------ *
 * The text a reader has in hand
 * ------------------------------------------------------------------ */

cf_bool cfi_text_stream(cfi_text* t, cfi_window* w) {
    const char* p   = NULL;
    size_t      got = cfi_window_peek(w, &p, 3u);
    cf_blob     b;

    (void)memset(t, 0, sizeof *t);
    cf_blob_mem(&b, p, got, NULL);
    cfi_window_take(w, cf_blob_skip_bom(&b));
    t->w    = w;
    t->off  = cfi_window_mark(w);
    t->base = w->buf;
    t->p    = t->base;
    t->end  = t->base;
    cf_text_track_init(&t->tr, t->p);
    cfi_text_more(t, (size_t)CFI_TEXT_AHEAD);
    return (!cfi_window_failed(w)) ? CF_TRUE : CF_FALSE;
}

/* The document from offset `at`, `before` bytes into its line, is `n` bytes at p. */
static void text_move(cfi_text* t, const char* p, size_t n, size_t at,
                      unsigned int before) {
    t->p             = p;
    t->base          = p;
    t->end           = p + n;
    t->off           = at;
    t->tr.line_start = p;
    t->cut_line      = t->tr.line;
    t->cut_col       = before;
}

void cfi_text_more(cfi_text* t, size_t n) {
    const unsigned int before = cfi_text_col(t, t->p) - 1u;
    const size_t       at     = cfi_text_offset(t, t->p);
    const char*        p      = NULL;
    size_t             got;

    if (!cfi_streamed(t->w) || (t->held && (t->p != t->end))) {
        return;
    }
    if (!t->held) {
        cfi_window_take(t->w, (size_t)(t->p - t->base));
    }
    t->held = CF_FALSE;
    got     = cfi_window_peek(t->w, &p, n);
    text_move(t, p, got, at, before);
    t->soft = (t->w->eof || (got < (size_t)CFI_TEXT_AHEAD))
                  ? t->end
                  : (t->end - (CFI_TEXT_AHEAD - 1u));
}

/* The item at t->p, longer than the window. */
static cf_bool text_gather(cfi_text* t, const cf_doc_sink* out, cfi_text_ends ends,
                           unsigned state, cf_error* err) {
    const unsigned int before = cfi_text_col(t, t->p) - 1u;
    const size_t       at     = cfi_text_offset(t, t->p);
    size_t             have   = 0;
    size_t             left   = 0; /* bytes in hand that the rule wants more after */
    cf_bool            done   = CF_FALSE;

    cfi_window_take(t->w, (size_t)(t->p - t->base));
    while (!done) {
        const char* p    = NULL;
        size_t      got  = cfi_window_peek(t->w, &p, left + 1u);
        size_t      i    = 0;
        cf_bool     full = CF_FALSE;

        done = ends(p, got, &i, &state);
        if (!done && (got <= left)) {
            i    = got; /* the input ends here */
            done = CF_TRUE;
        }
        left = got - i;
        have += cfi_window_gather(t->w, out, &t->item, have, (cf_u64)i, &full);
        if (full != CF_FALSE) {
            return cf_error_set(err, CF_E_MEMORY, NULL, t->w->feed->name,
                                "no room for a value longer than the read window "
                                "(%zu bytes so far)",
                                have);
        }
    }
    text_move(t, t->item.p, have, at, before);
    t->soft = t->end;
    t->held = CF_TRUE;
    return (!cfi_window_failed(t->w)) ? CF_TRUE : CF_FALSE;
}

cf_bool cfi_text_hold(cfi_text* t, const cf_doc_sink* out, cfi_text_ends ends,
                      unsigned state, cf_error* err) {
    const unsigned first = state;
    size_t         i     = 0;

    if (!cfi_streamed(t->w) || t->held) {
        return CF_TRUE;
    }
    while (!ends(t->p, (size_t)(t->end - t->p), &i, &state)) {
        const size_t had = (size_t)(t->end - t->p);

        if (had < (size_t)CF_STREAM_WINDOW) {
            cfi_text_more(t, had + 1u);
        }
        if ((size_t)(t->end - t->p) == had) {
            /* No more: the input's end, or the window is full, but for a sequence
               of UTF-8 that its end cuts. */
            if (t->w->eof || cfi_window_failed(t->w)) {
                return (!cfi_window_failed(t->w)) ? CF_TRUE : CF_FALSE;
            }
            return text_gather(t, out, ends, first, err);
        }
    }
    return CF_TRUE;
}

/* Past the comment at t->p, its first two bytes in hand. */
static int text_skip_comment(cfi_text* t, unsigned rule) {
    const cf_bool block = (t->p[1] == '*') ? CF_TRUE : CF_FALSE;

    t->p += 2;
    for (;;) {
        size_t n;

        if (t->p >= t->soft) {
            cfi_text_more(t, (size_t)CFI_TEXT_AHEAD);
            if (t->p >= t->end) {
                return block ? CF_SKIP_UNCLOSED : CF_SKIP_OK;
            }
        }
        n = cf_text_break(rule, t->p, t->end);
        if (!block && (n != 0u)) {
            return CF_SKIP_OK;
        }
        if (block && (*t->p == '*') && ((t->end - t->p) >= 2) && (t->p[1] == '/')) {
            t->p += 2;
            return CF_SKIP_OK;
        }
        if (n != 0u) {
            t->p += n;
            cf_text_track_line(&t->tr, t->p);
        } else {
            ++t->p;
        }
    }
}

int cfi_text_comment(cfi_text* t, const cf_text_syntax* sy) {
    for (;;) {
        const char* bad = NULL;
        const char* to  = t->end;
        int         result;

        if (cfi_text_short(t) != CF_FALSE) {
            cfi_text_more(t, (size_t)CFI_TEXT_AHEAD);
            to = t->end;
        }
        /* A break of two bytes is not cut. */
        if ((t->soft != t->end) && (to[-1] == '\r')) {
            --to;
        }
        result = cf_text_comment(sy, &t->p, to, &bad);
        if ((result != CF_SKIP_OK) || (t->p < to) || !cfi_text_short(t)) {
            return result;
        }
    }
}

int cfi_text_skip_more(cfi_text* t, const cf_text_syntax* sy) {
    const char* bad = NULL;

    for (;;) {
        const char* from;
        const char* to;
        const char* mark;

        if (t->p >= t->soft) {
            cfi_text_more(t, (size_t)CFI_TEXT_AHEAD);
        }
        if (t->held || (t->p >= t->end)) {
            return CF_SKIP_OK;
        }
        if (((sy->flags & CF_SYN_SLASH) != 0u) && (*t->p == '/')) {
            if (((t->end - t->p) < 2) || ((t->p[1] != '/') && (t->p[1] != '*'))) {
                return CF_SKIP_OK;
            }
            if (text_skip_comment(t, sy->rule) != CF_SKIP_OK) {
                return CF_SKIP_UNCLOSED;
            }
            continue;
        }
        if (((sy->flags & CF_SYN_HASH) != 0u) && (*t->p == '#')) {
            const int result = cfi_text_comment(t, sy);

            if (result != CF_SKIP_OK) {
                return result;
            }
            continue;
        }
        /* As far as nothing is cut: a comment's start, a break of two bytes. */
        from = t->p;
        to   = t->end;
        mark = ((sy->flags & (CF_SYN_SLASH | CF_SYN_HASH)) != 0u)
                   ? (const char*)memchr(from,
                                         ((sy->flags & CF_SYN_HASH) != 0u) ? '#' : '/',
                                         (size_t)(to - from))
                   : NULL;
        if (mark != NULL) {
            to = mark;
        } else if ((t->soft != t->end) && (to[-1] == '\r')) {
            --to;
        } else {
            /* every other case needs nothing */
        }
        (void)cf_text_skip(sy, &t->tr, &t->p, to, &bad);
        if (t->p == from) {
            return CF_SKIP_OK;
        }
    }
}

/* The most digits of a number that the list's loop takes: an i64 holds them, whatever
   they are, and so does the room that it asks for. */
#define RUN_DIGITS 18

CF_INLINE cf_bool run_digit(char c) {
    return (((unsigned)(unsigned char)c - 0x30u) <= 9u) ? CF_TRUE : CF_FALSE;
}

/* Whether a number may begin with c. Signs come in no order that a processor could
   guess, so '-' to '9' are one question, and the two between them that no number begins
   with are another, whose answer is always the same. */
CF_INLINE cf_bool run_begins(char c) {
    return ((((unsigned)(unsigned char)c - 0x2Du) <= 12u) && (c != '.') && (c != '/'))
               ? CF_TRUE
               : CF_FALSE;
}

size_t cfi_text_numbers(cfi_text* t, const char* file, const cf_doc_sink* out,
                        cf_bool* refused) {
    const cf_bool own =
        ((out->size >= (offsetof(cf_doc_sink, number) + sizeof out->number)) &&
         (out->number != NULL))
            ? CF_TRUE
            : CF_FALSE;
    const char* const end   = t->end;
    const char*       p     = t->p;
    const char*       begin = t->tr.line_start; /* of the line that p is on */
    size_t            given = 0u;
    cf_value          v;
    cf_loc            at;

    at.file = file;
    at.line = t->tr.line;
    while ((end - p) > (RUN_DIGITS + 4)) {
        const size_t      neg  = (*p == '-') ? 1u : 0u;
        const char* const from = &p[neg];
        const char*       q    = from;
        const char*       stop;
        const char*       line = begin;
        cf_u64            w    = 0u;
        cf_bool           ok;

        while ((q < &from[RUN_DIGITS]) && run_digit(*q)) {
            w = (w * 10u) + (cf_u64)((unsigned)(unsigned char)*q & 0x0Fu);
            ++q;
        }
        /* No digits, a zero before others and minus nothing are the reader's. Of a
           digit that stands alone it is not asked whether it is a zero. */
        if ((*q != ',') || (q == from) ||
            (((q != (from + 1)) || (neg != 0u)) && (*from == '0'))) {
            break;
        }
        stop = q;
        ++q;
        if (*q == '\n') {
            ++q;
            line = q;
        }
        while ((q < end) && (*q == ' ')) {
            ++q;
        }
        if ((q >= end) || !run_begins(*q)) {
            break;
        }
        v.type = CF_TYPE_INT;
        v.u.i  = (cf_i64)w * ((cf_i64)1 - ((cf_i64)neg * 2));
        at.col = (unsigned)(p - begin) + 1u;
        ok     = (own != CF_FALSE)
                     ? out->number(out->ctx, NULL, 0, &v, p, (size_t)(stop - p), &at)
                     : out->scalar(out->ctx, NULL, 0, &v, CF_FALSE, &at);
        if (!ok) {
            *refused = CF_TRUE;
            break;
        }
        ++given;
        at.line += (line != begin) ? 1u : 0u;
        begin = line;
        p     = q;
    }
    t->p             = p;
    t->tr.line_start = begin;
    t->tr.line       = at.line;
    return given;
}
