#ifndef CONFIGFORGE_WINDOW_INTERNAL_H
#define CONFIGFORGE_WINDOW_INTERNAL_H

#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

/* A window of CF_STREAM_WINDOW bytes over `feed`, its buffer from the sink's
   workspace. CF_FALSE with `err` when the sink lends none, or has no room. */
CF_NODISCARD cf_bool cfi_window_sink(cfi_window* w, cf_feed* feed,
                                     const cf_doc_sink* out, cf_error* err);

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

/* The input ended where more was wanted. CF_FALSE when it did not end but
   failed, and the window's error has why. */
CF_NODISCARD cf_bool cfi_view_ended(cfi_view* v);

/* cfi_window_gather for the bytes at v->p. */
size_t cfi_view_gather(cfi_view* v, const cf_doc_sink* out, cfi_gather* g, size_t have,
                       cf_u64 n, cf_bool* full);

/* Past the next `n` bytes, none kept: how many there were. */
size_t cfi_window_skip(cfi_window* w, cf_u64 n);

#endif
