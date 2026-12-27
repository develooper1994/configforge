/*
 * marks.c - where the bytes are that a line of a table turns at, for a run of lines at
 * once: a reader then goes from one to the next, and looks at no byte between them.
 * C89.
 */

#include "configforge/cf_text.h"

#include "configforge/cf_port.h"

#include "vector_internal.h"

#include <stddef.h>

#define MARKS_STEP ((size_t)64u)
#define MARKS_LAST ((size_t)65535u) /* what a place is counted in */

#ifdef VECTOR_BYTES
/* A bit for each of the 32 bytes at p that is a mark. */
CF_INLINE unsigned marks_of(const char* p, char sep) {
    const vector   a = vector_load(p);
    const vector   b = vector_load(&p[VECTOR_BYTES]);
    const unsigned s = (unsigned char)sep;
    const vector   x = vector_or(vector_or(vector_is(a, s), vector_is(a, 0x22u)),
                                 vector_upto(a, 0x0Du));
    const vector   y = vector_or(vector_or(vector_is(b, s), vector_is(b, 0x22u)),
                                 vector_upto(b, 0x0Du));

    return vector_mask(x) | (vector_mask(y) << 16);
}
#endif

size_t cfi_text_marks(const char* p, size_t n, char sep, cf_u16* at, size_t cap,
                      size_t* seen) {
    const size_t to = (n < MARKS_LAST) ? n : MARKS_LAST;
    size_t       i  = 0u;
    size_t       k  = 0u;

#ifdef VECTOR_BYTES
    while (((to - i) >= MARKS_STEP) && ((cap - k) >= MARKS_STEP)) {
        unsigned half;

        for (half = 0u; half < 2u; ++half) {
            unsigned m = marks_of(&p[i], sep);

            while (m != 0u) {
                at[k] = (cf_u16)(i + vector_first(m));
                ++k;
                m &= m - 1u;
            }
            i += MARKS_STEP / 2u;
        }
    }
#endif
    while ((i < to) && (k < cap)) {
        const char c = p[i];

        if (((unsigned char)c <= 0x0Du) || (c == sep) || (c == '"')) {
            at[k] = (cf_u16)i;
            ++k;
        }
        ++i;
    }
    *seen = i;
    return k;
}
