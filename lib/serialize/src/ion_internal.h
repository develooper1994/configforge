/*
 * ion_internal.h - what ion.c, the reader and the codec's table, has of ion_emit.c, the
 * writer. C89.
 */

#ifndef CONFIGFORGE_ION_INTERNAL_H
#define CONFIGFORGE_ION_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

#include <stddef.h>

#if CF_WITH_ION && CF_WITH_EMIT

typedef struct ion_enc {
    cf_encoder_head head;  /* first: cf_emit sets CF_ENCODE_ESCAPE_REFS */
    int             depth; /* of the container that is open, -1 before the top */
    int             most;
    cf_u32          symbol; /* the number of the next name */
    cf_sink*        out;
    size_t          base;  /* where the document begins in the sink */
    size_t          names; /* the bytes of the names written so far */
    size_t* open; /* where each open container begins, twice, and 1 for a list */
    size_t  used; /* of `seen` */
    size_t  next; /* the name in it that came after the last one found */
    size_t  own[CF_MAX_DEPTH];
    /* Names that have a number: each its length, its number in four bytes, its text. */
    unsigned char seen[CF_KEY_MAX];
} ion_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char ion_enc_fits[(sizeof(ion_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

cf_bool cfi_ion_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
size_t  cfi_ion_enc_room(size_t most);
void    cfi_ion_enc_deepen(void* state, void* room, size_t most);

#endif

#endif /* CONFIGFORGE_ION_INTERNAL_H */
