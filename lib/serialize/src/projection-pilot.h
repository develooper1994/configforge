#ifndef CF_PROJECTION_PILOT_H
#define CF_PROJECTION_PILOT_H
#include "configforge/cf_serialize.h"
typedef struct cf_projection_probe {
    cf_bool (*ignore_text)(void*, const char*, size_t);
    /* Optional observation; validation-only consumers can omit it. */
    void (*note_int)(void*, const char*, size_t, size_t, size_t);
} cf_projection_probe;
cf_bool cfi_json_projection_probe(const cf_blob*, const cf_doc_sink*, cf_error*,
                                  const cf_projection_probe*);
#endif
