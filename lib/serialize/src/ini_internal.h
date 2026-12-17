#ifndef CF_INI_INTERNAL_H
#define CF_INI_INTERNAL_H

#include "configforge/cf_serialize.h"

cf_bool cfi_ini_decode(const cf_blob* in, const cf_doc_sink* out, cf_error* err);

#endif /* CF_INI_INTERNAL_H */
