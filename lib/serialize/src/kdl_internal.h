/*
 * kdl_internal.h - what kdl.c, the reader and the codec's table, has of kdl_emit.c, the
 * writer. C89.
 */

#ifndef CONFIGFORGE_KDL_INTERNAL_H
#define CONFIGFORGE_KDL_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

#include <stddef.h>

#if CF_WITH_KDL && CF_WITH_EMIT

typedef struct kdl_enc {
    cf_encoder_head head;
    cf_sink*        out;
    size_t          args;  /* the arguments of the array that is open */
    int             depth; /* the tables that are open, the document the first */
    int             most;  /* and how many may be, with an array */
    cf_bool         array; /* an array is open, in the innermost of them */
    cf_bool         some;  /* the table that is open has something */
} kdl_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char kdl_enc_fits[(sizeof(kdl_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

cf_bool cfi_kdl_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
void    cfi_kdl_enc_deepen(void* state, void* room, size_t most);

#endif

#endif /* CONFIGFORGE_KDL_INTERNAL_H */
