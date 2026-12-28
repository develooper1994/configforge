/*
 * bson_internal.h - what bson.c and bson_emit.c share (D-150). Private to
 * lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_BSON_INTERNAL_H
#define CONFIGFORGE_BSON_INTERNAL_H

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#if CF_WITH_BSON && CF_WITH_EMIT

/* For each open document, where its length is and how many elements it has: an
   array's are named by their number. A document is no longer than an int32 says, so
   both are 32-bit. */
typedef struct bs_open {
    cf_u32 at;
    cf_u32 n;
} bs_open;

typedef struct bs_enc {
    cf_encoder_head head; /* first: cf_emit sets CF_ENCODE_ESCAPE_REFS */
    cf_sink*        out;
    int             depth;
    int             most; /* the levels it writes, the document the first */
    bs_open*        open;
    bs_open         own[CF_MAX_DEPTH];
} bs_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char bs_enc_fits[(sizeof(bs_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

/* The encoder of cf_codec_bson: bson_emit.c. */
cf_bool cfi_bson_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
/* The bytes of room for `most` levels past the build's, and the state made by
   the encoder moved into it (D-331, cfi_encoder_deepen). */
size_t cfi_bson_enc_room(size_t most);
void   cfi_bson_enc_deepen(void* state, void* room, size_t most);

#endif /* CF_WITH_BSON && CF_WITH_EMIT */

#endif /* CONFIGFORGE_BSON_INTERNAL_H */
