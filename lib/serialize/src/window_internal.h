#ifndef CONFIGFORGE_WINDOW_INTERNAL_H
#define CONFIGFORGE_WINDOW_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "../../text/src/vector_internal.h"

/* A window of CF_STREAM_WINDOW bytes over `feed`, its buffer from the sink's
   workspace. CF_FALSE with `err` when the sink lends none, or has no room. */
CF_NODISCARD cf_bool cfi_window_sink(cfi_window* w, cf_feed* feed,
                                     const cf_doc_sink* out, cf_error* err);

/* Whether a reader has a stream's window. Never, in a build without the native
   stream readers: the compiler then drops what they alone use. */
CF_INLINE cf_bool cfi_streamed(const cfi_window* w) {
#if CF_WITH_STREAM
    return (w != NULL) ? CF_TRUE : CF_FALSE;
#else
    (void)w;
    return CF_FALSE;
#endif
}

/* A buffer from the sink's workspace that one item after another uses. */
typedef struct cfi_gather {
    char*  p;
    size_t cap;
} cfi_gather;

/* The next `n` bytes of `w` after the `have` that `g` holds, and room for one
   more. The buffer grows as bytes arrive, never by what `n` claims. How many
   there were: fewer at the end of the input, after a failed read, and when there
   is no room, which sets `*full`. */
size_t cfi_window_gather(cfi_window* w, const cf_doc_sink* out, cfi_gather* g,
                         size_t have, cf_u64 n, cf_bool* full);

/* The bytes a reader has in hand: the whole document, or a stream's window
   (`w` not NULL), which a reader that wants more than is there asks for. */
typedef struct cfi_view {
    const unsigned char* base;
    const unsigned char* p;
    const unsigned char* end;
    cfi_window*          w;
    size_t               off;   /* where `base` is in the document */
    size_t               total; /* the document's size, once `cut` */
    cf_bool              cut;   /* the input ended inside an item */
} cfi_view;

CF_INLINE size_t cfi_view_left(const cfi_view* v) {
    return (size_t)(v->end - v->p);
}

/* The offset of the next byte in the document. */
CF_INLINE size_t cfi_view_at(const cfi_view* v) {
    return v->off + (size_t)(v->p - v->base);
}

/* More bytes at v->p, when it is a stream's: `n` of them, or a window's worth,
   or to the end. */
void cfi_view_fill(cfi_view* v, cf_u64 n);

/* Whether `n` bytes, no more than a window, are at v->p. */
CF_INLINE cf_bool cfi_view_has(cfi_view* v, size_t n) {
    if (cfi_view_left(v) < n) {
        cfi_view_fill(v, (cf_u64)n);
    }
    return (cfi_view_left(v) >= n) ? CF_TRUE : CF_FALSE;
}

/* Whether the next `n` bytes, which are there, are UTF-8. The most are a short name in
   ASCII: one look at sixteen bytes, where as many are in hand. */
CF_INLINE cf_bool cfi_view_utf8(const cfi_view* v, size_t n) {
#ifdef VECTOR_BYTES
    if ((n <= VECTOR_BYTES) && (cfi_view_left(v) >= VECTOR_BYTES)) {
        const unsigned plain =
            vector_mask(vector_upto(vector_load((const char*)v->p), 0x7Fu));

        if ((plain | (~0u << n)) == ~0u) {
            return CF_TRUE;
        }
    }
#endif
    return cf_text_is_utf8((const char*)v->p, n);
}

/* The input ended where more was wanted. CF_FALSE when it did not end but
   failed, and the window's error has why. */
CF_NODISCARD cf_bool cfi_view_ended(cfi_view* v);

/* cfi_window_gather for the bytes at v->p. */
size_t cfi_view_gather(cfi_view* v, const cf_doc_sink* out, cfi_gather* g, size_t have,
                       cf_u64 n, cf_bool* full);

/* "<name>, byte <n>": the place that a binary reader explains a value by. */
typedef struct cfi_place {
    size_t placed; /* how much of `where` every place has, 0 before the first */
    size_t n;      /* and with its number */
    size_t off;    /* the number that is there */
    char   where[CF_PATH_MAX + 32];
} cfi_place;

CF_INLINE void cfi_place_none(cfi_place* at) {
    at->placed = 0;
    at->n      = 0;
    at->off    = 0;
}

/* The first place, and one before the last. */
void cfi_place_anew(cfi_place* at, const char* name, size_t off);

CF_INLINE size_t place_digit(char c) {
    const unsigned char at = (unsigned char)c;

    return (size_t)at - 0x30u;
}

/* The place of `off`, good until the next is asked for. Each value has one, and few are
   read: the number that is there is counted on, digit by digit from its end. */
CF_INLINE void cfi_place_at(cfi_place* s, const char* name, size_t off, cf_loc* at) {
    size_t more = off - s->off;
    size_t i    = s->n;

    if (more >= 100u) { /* a long value, or one before the last: written whole */
        i = s->placed;
    }
    if ((i - s->placed) >= 2u) {
        /* Two always: whether the last one carries is what no processor guesses. */
        more += place_digit(s->where[i - 1u]) + (place_digit(s->where[i - 2u]) * 10u);
        s->where[i - 1u] = (char)('0' + (int)(more % 10u));
        more /= 10u;
        s->where[i - 2u] = (char)('0' + (int)(more % 10u));
        more /= 10u;
        i -= 2u;
    }
    while ((more != 0u) && (i > s->placed)) {
        --i;
        more += place_digit(s->where[i]);
        s->where[i] = (char)('0' + (int)(more % 10u));
        more /= 10u;
    }
    s->off = off;
    if ((more != 0u) || (s->placed == 0u)) {
        cfi_place_anew(s, name, off); /* a digit more, or none that fits */
    }
    at->file = s->where;
    at->line = 0;
    at->col  = 0;
}

/* The same for a text reader, with its lines: the whole document, or a stream's
   window of UTF-8. The reader's pointers are good until it asks for more. */
typedef struct cfi_text {
    const char* p;
    const char* end;
    const char* soft; /* before it, CFI_TEXT_AHEAD bytes are in hand; `end` when
                         there are no more to come */
    const char*   base;
    cf_text_track tr;
    cfi_window*   w;
    size_t        off;      /* where `base` is in the document */
    unsigned int  cut_line; /* a line that began before `base`, */
    unsigned int  cut_col;  /* and how many of its bytes tr.line_start is after */
    cf_bool       held;     /* the bytes are `item`'s, not the window's */
    cfi_gather    item;
} cfi_text;

/* The longest a reader looks ahead in one step. */
#define CFI_TEXT_AHEAD 16u

/* The whole document, past its byte order mark. */
void cfi_text_open(cfi_text* t, const cf_blob* in);

/* A feed's, whose window `w` was opened, past its byte order mark. CF_FALSE when
   the feed failed. */
CF_NODISCARD cf_bool cfi_text_stream(cfi_text* t, cfi_window* w);

CF_INLINE size_t cfi_text_offset(const cfi_text* t, const char* at) {
    return t->off + (size_t)(at - t->base);
}

CF_INLINE unsigned int cfi_text_col(const cfi_text* t, const char* at) {
    const unsigned int col = (unsigned int)(at - t->tr.line_start) + 1u;

    return (t->tr.line == t->cut_line) ? (col + t->cut_col) : col;
}

/* Whether the feed failed; its error is then the read's. */
CF_INLINE cf_bool cfi_text_failed(const cfi_text* t) {
    return (cfi_streamed(t->w) && cfi_window_failed(t->w)) ? CF_TRUE : CF_FALSE;
}

/* Whether t->p is near the end of what is in hand and there may be more. */
CF_INLINE cf_bool cfi_text_short(const cfi_text* t) {
    return ((t->p >= t->soft) && ((t->soft != t->end) || (t->held != CF_FALSE)))
               ? CF_TRUE
               : CF_FALSE;
}

/* `n` bytes at t->p, or a window's worth, or all there are. */
void cfi_text_more(cfi_text* t, size_t n);

/* Whether an item that starts at p ends before p[n], read on from p[*i]: *i is
   then where it ends, or where to read on when more bytes are in hand. `state`
   is the rule's own, the caller's at first. */
typedef cf_bool (*cfi_text_ends)(const char* p, size_t n, size_t* i, unsigned* state);

/* The whole item at t->p in hand: in the window, or gathered when it is longer. An
   item the input ends in is in hand as far as it goes. CF_FALSE when the feed
   failed, or there is no room (`err`). */
CF_NODISCARD cf_bool cfi_text_hold(cfi_text* t, const cf_doc_sink* out,
                                   cfi_text_ends ends, unsigned state, cf_error* err);

/* The '#' comment at t->p, to its line's end, as cf_text_comment has it; and white
   space and comments, as cf_text_skip has them. Refused, t->p is at the byte, or at
   the end of the input for a comment that is not closed. */
int cfi_text_comment(cfi_text* t, const cf_text_syntax* sy);
int cfi_text_skip_more(cfi_text* t, const cf_text_syntax* sy);

CF_INLINE int cfi_text_skip(cfi_text* t, const cf_text_syntax* sy) {
    const char* bad = NULL;

    return cfi_streamed(t->w) ? cfi_text_skip_more(t, sy)
                              : cf_text_skip(sy, &t->tr, &t->p, t->end, &bad);
}

/* Past the next `n` bytes, none kept: how many there were. */
size_t cfi_window_skip(cfi_window* w, cf_u64 n);

#endif
