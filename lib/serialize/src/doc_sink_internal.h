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

#endif
