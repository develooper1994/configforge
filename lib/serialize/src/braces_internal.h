/*
 * braces_internal.h - what hcl.c and hocon.c, the readers and the codecs' tables, have
 * of braces_emit.c, the writer of both. C89.
 */

#ifndef CONFIGFORGE_BRACES_INTERNAL_H
#define CONFIGFORGE_BRACES_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

#include <stddef.h>

#if (CF_WITH_HCL || CF_WITH_HOCON) && CF_WITH_EMIT

typedef struct brace_enc {
    cf_encoder_head head;
    cf_sink*        out;
    char*           open;  /* '{' or '[' of each level, own_open or lent room */
    int             depth; /* the levels that are open, the document the first */
    int             most;
    int             tables; /* the tables among them, which are what indents */
    cf_bool         hcl;
    cf_bool         some; /* the level that is open has something */
    char            own_open[CF_MAX_DEPTH + 1];
} brace_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char brace_enc_fits[(sizeof(brace_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

#if CF_WITH_HCL
cf_bool cfi_hcl_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
#endif
#if CF_WITH_HOCON
cf_bool cfi_hocon_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
#endif
size_t cfi_brace_enc_room(size_t most);
void   cfi_brace_enc_deepen(void* state, void* room, size_t most);

#endif

#endif /* CONFIGFORGE_BRACES_INTERNAL_H */
