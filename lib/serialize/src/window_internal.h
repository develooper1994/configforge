#ifndef CONFIGFORGE_WINDOW_INTERNAL_H
#define CONFIGFORGE_WINDOW_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_text.h"
#include "../../text/src/vector_internal.h"

#include <string.h>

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

/* The n bytes at p, 1, 2, 4 or 8, the first the highest. */
CF_INLINE cf_u64 cfi_big_at(const unsigned char* p, size_t n) {
    cf_u64 v = (cf_u64)p[0];

    if (n == 8u) {
        v = (v << 56) | ((cf_u64)p[1] << 48) | ((cf_u64)p[2] << 40) |
            ((cf_u64)p[3] << 32) | ((cf_u64)p[4] << 24) | ((cf_u64)p[5] << 16) |
            ((cf_u64)p[6] << 8) | (cf_u64)p[7];
    } else if (n == 4u) {
        v = (v << 24) | ((cf_u64)p[1] << 16) | ((cf_u64)p[2] << 8) | (cf_u64)p[3];
    } else if (n == 2u) {
        v = (v << 8) | (cf_u64)p[1];
    } else {
        /* one */
    }
    return v;
}

/* The eight bytes at p, the first the lowest. */
CF_INLINE cf_u64 cfi_little_at(const unsigned char* p) {
#if CF_WORD_LITTLE
    cf_u64 v;

    (void)memcpy(&v, p, sizeof v);
    return v;
#else
    cf_u64 v = 0u;
    size_t i;

    for (i = 8u; i != 0u; --i) {
        v = (v << 8) | (cf_u64)p[i - 1u];
    }
    return v;
#endif
}

/* The `n` bytes at p, the first the lowest: up to eight, and 1, 2, 4 and 8 of them by
   one load each. */
CF_INLINE cf_u64 cfi_little_of(const unsigned char* p, unsigned n) {
    cf_u64 v = 0u;

#if CF_WORD_LITTLE
    if (n == 8u) {
        v = cfi_little_at(p);
    } else if (n == 4u) {
        cf_u32 half;

        (void)memcpy(&half, p, sizeof half);
        v = (cf_u64)half;
    } else
#endif
        if (n == 2u) {
        v = (cf_u64)p[0] | ((cf_u64)p[1] << 8);
    } else {
        unsigned i;

        for (i = n; i != 0u; --i) {
            v = (v << 8) | (cf_u64)p[i - 1u];
        }
    }
    return v;
}

/* "<name>, byte <n>": the place that a binary reader explains a value by. */
typedef struct cfi_place {
    size_t n;     /* how long `where` is, 0 before the first */
    size_t off;   /* the number that is there */
    size_t until; /* the first that has a digit more than it, or a ninth from its end */
    cf_u64 low;   /* its last eight digits, a byte each, the last the lowest */
    cf_u64 fill;  /* what makes them the text's last eight bytes: '0', or before the
                     first digit the text's own byte */
    cf_loc  loc;  /* `where`, with no line */
    char    where[CF_PATH_MAX + 32];
    cf_bool none; /* the sink reads no place: `loc` is the name alone */
} cfi_place;

/* `numbers` is the sink's (cfi_sink_numbers), asked by the caller: a test that holds
   window.c itself links a library that does not export it. */
CF_INLINE void cfi_place_none(cfi_place* at, unsigned numbers, const char* name) {
    at->n        = 0;
    at->off      = 0;
    at->until    = 0;
    at->none     = ((numbers & CF_SINK_NO_PLACES) != 0u) ? CF_TRUE : CF_FALSE;
    at->loc.file = name;
    at->loc.line = 0u;
    at->loc.col  = 0u;
}

/* The first place, one before the last, and one far behind it. */
void cfi_place_anew(cfi_place* at, const char* name, size_t off);

/* The byte b in each of eight. */
#define PLACE_ALL(b) ((((cf_u64)(b) * 0x01010101u) << 32) | ((cf_u64)(b) * 0x01010101u))

/* The eight bytes of w at `to`, the highest first. */
CF_INLINE void place_store(char* to, cf_u64 w) {
#if CF_WORD_LITTLE
    w = CF_WORD_SWAP(w);
    (void)memcpy(to, &w, sizeof w);
#else
    size_t i;

    for (i = 0u; i < 8u; ++i) {
        to[i] = (char)(unsigned char)((w >> (56u - (8u * i))) & 0xFFu);
    }
#endif
}

/* The eight digits of v, under 100000000, a byte each, the last the lowest: halves,
   quarters and digits, each by a multiplication that is exact for so small a number. */
CF_INLINE cf_u64 place_digits(cf_u64 v) {
    const cf_u64 four = (v % 10000u) | ((v / 10000u) << 32);
    const cf_u64 cent = ((four * 10486u) >> 20) & (((cf_u64)0x7Fu << 32) | 0x7Fu);
    const cf_u64 two  = (four - (cent * 100u)) | (cent << 16);
    const cf_u64 tens =
        ((two * 103u) >> 10) & (((cf_u64)0x000F000Fu << 32) | 0x000F000Fu);

    return (two - (tens * 10u)) | (tens << 8);
}

/* The place of `off`, good until the next is asked for. Each value has one, and few are
   read, so the number that is there is counted on, its eight digits by one addition:
   with 0xF6 in each byte a digit past 9 carries into the next by itself, and a byte
   that did not carry has the 6 of it taken off again. */
CF_IN_PLACE const cf_loc* cfi_place_at(cfi_place* s, const char* name, size_t off) {
    const size_t more = off - s->off;

    if ((more < 100000000u) && (off < s->until)) {
        const size_t tens = (more * 103u) >> 10; /* more / 10, under 179 */
        const cf_u64 sum  = s->low + PLACE_ALL(0xF6u) +
                            ((more < 100u) ? (cf_u64)(more + (tens * 246u))
                                           : place_digits((cf_u64)more));

        s->low = (sum - ((sum >> 5) & PLACE_ALL(0x06u))) & PLACE_ALL(0x0Fu);
        s->off = off;
        place_store(&s->where[s->n - 8u], s->low | s->fill);
    } else if (s->none == CF_FALSE) {
        cfi_place_anew(s, name, off);
    } else {
        /* asked here, where the step from one place to the next costs nothing for it */
    }
    return &s->loc;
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
CF_INLINE void cfi_text_open(cfi_text* t, const cf_blob* in) {
    t->w        = NULL;
    t->off      = 0u;
    t->cut_line = 0u;
    t->cut_col  = 0u;
    t->held     = CF_FALSE;
    (void)memset(&t->item, 0, sizeof t->item);
    t->base = in->p;
    t->p    = in->p;
    if ((in->n >= 3u) && ((unsigned char)in->p[0] == 0xEFu)) {
        t->p += cf_blob_skip_bom(in);
    }
    t->end  = in->p + in->n;
    t->soft = t->end;
    cf_text_track_init(&t->tr, t->p);
}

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

/* The whole numbers from the cursor of a whole document on that stand one behind the
   other in a list, "1, 2, 3" or "1,2,3" or each on its line, given to the sink as the
   reader at hand would: the same in JSON and in TOML. How many were given is returned.
   The cursor is left, on its line, at the first number that was not: the last of the
   list, one that is long or has anything else to it, or the one that the sink refused,
   which *refused says. */
size_t cfi_text_numbers(cfi_text* t, const char* file, const cf_doc_sink* out,
                        cf_bool* refused);

#endif
