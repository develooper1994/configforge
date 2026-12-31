#ifndef CF_DOC_SINK_INTERNAL_H
#define CF_DOC_SINK_INTERNAL_H

#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

/* Callers pass a non-null sink. The reported size must cover the whole
   optional member before its pointer value is read. */
CF_INLINE cf_bool cfi_doc_sink_has_text(const cf_doc_sink* out) {
    return ((out->size >=
             (offsetof(cf_doc_sink, reserve_text) + sizeof(out->reserve_text))) &&
            (out->reserve_text != NULL))
               ? CF_TRUE
               : CF_FALSE;
}

CF_INLINE cf_bool cfi_doc_sink_has_work(const cf_doc_sink* out) {
    return ((out->size >=
             (offsetof(cf_doc_sink, reserve_work) + sizeof(out->reserve_work))) &&
            (out->reserve_work != NULL))
               ? CF_TRUE
               : CF_FALSE;
}

/* The levels a reader of `out` allows, the document the first: the build's, or
   more, up to CF_DEPTH_CEILING, when the sink asks for more and lends
   reserve_work (D-331). Fewer than the build's is the guard's to hold. */
CF_INLINE size_t cfi_doc_sink_depth(const cf_doc_sink* out) {
    size_t most = (size_t)CF_MAX_DEPTH;

    if ((out != NULL) &&
        (out->size >= (offsetof(cf_doc_sink, max_depth) + sizeof(out->max_depth))) &&
        (out->max_depth > most) && cfi_doc_sink_has_work(out)) {
        most = (out->max_depth < (size_t)CF_DEPTH_CEILING) ? out->max_depth
                                                           : (size_t)CF_DEPTH_CEILING;
    }
    return most;
}

/* Room for `n` entries of `each` bytes: `fixed`, which holds `have` of them, when
   that is enough; else from reserve_work, not zeroed; NULL when there is none. */
CF_INLINE void* cfi_doc_sink_room(const cf_doc_sink* out, void* fixed, size_t have,
                                  size_t n, size_t each) {
    if (n <= have) {
        return fixed;
    }
    return cfi_doc_sink_has_work(out) ? out->reserve_work(out->ctx, n * each) : NULL;
}

#endif
