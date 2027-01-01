/*
 * properties_internal.h - what properties.c, the reader and the codec's table, has of
 * properties_emit.c, the writer. C89.
 */

#ifndef CONFIGFORGE_PROPERTIES_INTERNAL_H
#define CONFIGFORGE_PROPERTIES_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

#if CF_WITH_PROPERTIES && CF_WITH_EMIT

typedef struct prop_enc {
    cf_encoder_head head;
    cf_sink*        out;
    char    path[CF_KEY_MAX]; /* the names of the open tables, a '.' after each */
    size_t  plen;
    cf_u16  stack[CF_MAX_DEPTH]; /* lengths within path */
    int     depth;
    cf_bool some; /* the table that is open has something */
} prop_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char prop_enc_fits[(sizeof(prop_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

cf_bool cfi_properties_encoder(cf_sink* out, void* state, cf_doc_sink* sink);

#endif

#endif /* CONFIGFORGE_PROPERTIES_INTERNAL_H */
