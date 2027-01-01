/*
 * bencode_internal.h - what bencode.c, the reader and the codec's table, has of
 * bencode_emit.c, the writer. C89.
 */

#ifndef CONFIGFORGE_BENCODE_INTERNAL_H
#define CONFIGFORGE_BENCODE_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

#include <stddef.h>

#if CF_WITH_BENCODE && CF_WITH_EMIT

typedef struct be_enc {
    cf_encoder_head head;  /* first: cf_emit sets CF_ENCODE_ESCAPE_REFS */
    int             depth; /* of the container that is open, -1 before the top */
    int             most;
    cf_sink*        out;
    size_t          base; /* where the document begins in the sink */
    size_t*         open; /* of each open container BE_LIST, BE_SOME, BE_MIXED and, past
                             those, where in the document its last member begins */
    size_t own[CF_MAX_DEPTH];
} be_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char be_enc_fits[(sizeof(be_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

cf_bool cfi_bencode_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
size_t  cfi_bencode_enc_room(size_t most);
void    cfi_bencode_enc_deepen(void* state, void* room, size_t most);

#endif

#endif /* CONFIGFORGE_BENCODE_INTERNAL_H */
