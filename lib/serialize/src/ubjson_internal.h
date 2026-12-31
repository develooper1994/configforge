/*
 * ubjson_internal.h - what ubjson.c and ubjson_emit.c share (D-150). Private to
 * lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_UBJSON_INTERNAL_H
#define CONFIGFORGE_UBJSON_INTERNAL_H

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#if CF_WITH_UBJSON && CF_WITH_EMIT

typedef struct ub_enc {
    cf_encoder_head head; /* first: cf_emit sets CF_ENCODE_ESCAPE_REFS */
    cf_sink*        out;
    int             depth;
    int             most;   /* the levels it writes, the document the first */
    char*           closes; /* the end of each open container */
    char            own[CF_MAX_DEPTH];
} ub_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char ub_enc_fits[(sizeof(ub_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

/* The encoder of cf_codec_ubjson: ubjson_emit.c. */
cf_bool cfi_ubjson_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
/* The bytes of room for `most` levels past the build's, and the state made by
   the encoder moved into it (D-331, cfi_encoder_deepen). */
size_t cfi_ubjson_enc_room(size_t most);
void   cfi_ubjson_enc_deepen(void* state, void* room, size_t most);

#endif /* CF_WITH_UBJSON && CF_WITH_EMIT */

#endif /* CONFIGFORGE_UBJSON_INTERNAL_H */
