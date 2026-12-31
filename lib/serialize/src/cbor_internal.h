/*
 * cbor_internal.h - what cbor.c and cbor_emit.c share (D-150). Private to
 * lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_CBOR_INTERNAL_H
#define CONFIGFORGE_CBOR_INTERNAL_H

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#if CF_WITH_CBOR && CF_WITH_EMIT

typedef struct cbor_enc {
    cf_encoder_head head; /* first: cf_emit sets CF_ENCODE_ESCAPE_REFS */
    cf_sink*        out;
    int             depth;
    int             most; /* the levels it writes, the document the first */
} cbor_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char cbor_enc_fits[(sizeof(cbor_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

/* The encoder of cf_codec_cbor: cbor_emit.c. */
cf_bool cfi_cbor_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
/* The bytes of room for `most` levels past the build's, and the state made by
   the encoder moved into it (D-331, cfi_encoder_deepen). */
size_t cfi_cbor_enc_room(size_t most);
void   cfi_cbor_enc_deepen(void* state, void* room, size_t most);

#endif /* CF_WITH_CBOR && CF_WITH_EMIT */

#endif /* CONFIGFORGE_CBOR_INTERNAL_H */
