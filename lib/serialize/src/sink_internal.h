/*
 * sink_internal.h - what every writer writes with: cf_sink_write and cf_sink_putc
 * without the call, which cost more than the few bytes most of their calls bring.
 */
#ifndef CF_SINK_INTERNAL_H
#define CF_SINK_INTERNAL_H

#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

#include <string.h>

/* Most of what a writer writes is a mark, a name or a number: up to sixteen bytes are
   two halves that may overlap, without a call. All is read before any is written, for a
   caller's bytes may lie in the sink's own buffer. */
CF_INLINE void cfi_sink_copy(char* to, const char* p, size_t n) {
    if (n > 16u) {
        (void)memmove(to, p, n);
    } else if (n >= 8u) {
        char first[8];
        char last[8];

        (void)memcpy(first, p, 8u);
        (void)memcpy(last, &p[n - 8u], 8u);
        (void)memcpy(to, first, 8u);
        (void)memcpy(&to[n - 8u], last, 8u);
    } else if (n >= 4u) {
        char first[4];
        char last[4];

        (void)memcpy(first, p, 4u);
        (void)memcpy(last, &p[n - 4u], 4u);
        (void)memcpy(to, first, 4u);
        (void)memcpy(&to[n - 4u], last, 4u);
    } else if (n != 0u) {
        const char first  = p[0];
        const char middle = p[n >> 1];
        const char last   = p[n - 1u];

        to[0]      = first;
        to[n >> 1] = middle;
        to[n - 1u] = last;
    } else {
        /* nothing */
    }
}

/* As cf_sink_write. */
CF_INLINE void cfi_sink_put(cf_sink* s, const char* p, size_t n) {
    if ((s->buf != NULL) && ((s->len + 1u) < s->cap)) {
        const size_t room = s->cap - s->len - 1u;

        cfi_sink_copy(&s->buf[s->len], p, (n < room) ? n : room);
    }
    s->len += n;
}

/* As cf_sink_putc. */
CF_INLINE void cfi_sink_putc(cf_sink* s, char c) {
    if ((s->buf != NULL) && ((s->len + 1u) < s->cap)) {
        s->buf[s->len] = c;
    }
    s->len += 1u;
}

/* cf_sink_json_string's text at `to`, where six bytes for each of the n and the two
   quotes have room; how long it is. */
size_t cfi_json_string_at(char* to, const char* p, size_t n);

#endif
