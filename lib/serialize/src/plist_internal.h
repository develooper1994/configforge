/*
 * plist_internal.h - what plist_xml.c and bplist.c, the readers and the codecs' tables,
 * have of plist_xml_emit.c and bplist_emit.c, the writers. C89.
 */

#ifndef CONFIGFORGE_PLIST_INTERNAL_H
#define CONFIGFORGE_PLIST_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

#include <stddef.h>

#if CF_WITH_PLIST && CF_WITH_EMIT

typedef struct px_enc {
    cf_encoder_head head;
    cf_sink*        out;
    int             depth; /* of the container that is open, -1 before the top */
    int             most;  /* the levels it writes, the document the first */
    cf_bool         fresh; /* the one that is open has nothing yet: its tag is open */
    char*           open;  /* '{' or '[' of each level, own_open or lent room */
    char            own_open[CF_MAX_DEPTH];
} px_enc;

typedef struct bp_enc {
    cf_encoder_head head; /* first: cf_emit sets CF_ENCODE_ESCAPE_REFS */
    cf_sink*        out;
    size_t          base;    /* where the document begins in the sink */
    size_t          objects; /* written so far */
    size_t          refs;    /* and the references that they will have */
    int             depth;
    int             most;
    cf_u32*         items; /* of each open container, twice, and 1 more for an array */
    cf_u32          own[CF_MAX_DEPTH];
} bp_enc;

/* cf_emit keeps these on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char px_enc_fits[(sizeof(px_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];
typedef char bp_enc_fits[(sizeof(bp_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

cf_bool cfi_plist_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
size_t  cfi_plist_enc_room(size_t most);
void    cfi_plist_enc_deepen(void* state, void* room, size_t most);

cf_bool cfi_bplist_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
size_t  cfi_bplist_enc_room(size_t most);
void    cfi_bplist_enc_deepen(void* state, void* room, size_t most);

#endif

#endif /* CONFIGFORGE_PLIST_INTERNAL_H */
