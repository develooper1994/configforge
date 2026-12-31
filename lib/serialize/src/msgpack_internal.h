/*
 * msgpack_internal.h - what msgpack.c and msgpack_emit.c share (D-150). Private to
 * lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_MSGPACK_INTERNAL_H
#define CONFIGFORGE_MSGPACK_INTERNAL_H

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#if CF_WITH_MSGPACK && CF_WITH_EMIT

/* For each open container, where its four count bytes are and how many
   members it has so far: 32-bit both, so the state fits whatever
   CF_MAX_DEPTH is (an offset past 4 GiB is refused where it is stored). */
typedef struct mp_open {
    cf_u32 at;
    cf_u32 n;
} mp_open;

typedef struct mp_enc {
    cf_encoder_head head; /* first: cf_emit sets CF_ENCODE_ESCAPE_REFS */
    cf_sink*        out;
    int             depth;
    int             most; /* the levels it writes, the document the first */
    mp_open*        open;
    mp_open         own[CF_MAX_DEPTH];
} mp_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char mp_enc_fits[(sizeof(mp_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

/* The encoder of cf_codec_msgpack: msgpack_emit.c. */
cf_bool cfi_msgpack_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
/* The bytes of room for `most` levels past the build's, and the state made by
   the encoder moved into it (D-331, cfi_encoder_deepen). */
size_t cfi_msgpack_enc_room(size_t most);
void   cfi_msgpack_enc_deepen(void* state, void* room, size_t most);

#endif /* CF_WITH_MSGPACK && CF_WITH_EMIT */

#endif /* CONFIGFORGE_MSGPACK_INTERNAL_H */
