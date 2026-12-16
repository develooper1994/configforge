#ifndef CF_CBOR_PROJECTION_PILOT_H
#define CF_CBOR_PROJECTION_PILOT_H
#include "configforge/cf_serialize.h"
/* Private standalone-benchmark entry. The sink must ignore the omitted events.
   text_cap is the same per-buffer budget used by the sink's reserve_text. */
typedef cf_bool (*cf_cbor_ignore_chunked_text)(void*, const char*, size_t);
cf_bool cfi_cbor_projection_pilot(const cf_blob*, const cf_doc_sink*, cf_error*,
                                  cf_cbor_ignore_chunked_text, size_t);
#endif
