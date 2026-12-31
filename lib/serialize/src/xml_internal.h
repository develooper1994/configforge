/*
 * xml_internal.h - what xml.c and xml_emit.c share (D-150). Private to
 * lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_XML_INTERNAL_H
#define CONFIGFORGE_XML_INTERNAL_H

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#if CF_WITH_XML && CF_WITH_EMIT

/* A table is one frame and one element; an array is one frame and no element,
   and no array is in an array. */
#define XE_FRAMES (2 * CF_MAX_DEPTH + 2)

/* What the declared prefixes have for themselves; the rest of the names' room is
   theirs too. */
#define XE_PREFIXES (2 * CF_MAX_DEPTH + 8)

typedef struct xml_enc {
    cf_encoder_head head; /* first: CF_ENCODE_COMPACT, CF_ENCODE_ESCAPE_REFS */
    unsigned        most; /* what level may reach (D-331) */
    cf_sink*        out;
    /* In a table whose text is written: where in the output its next
       attribute goes. */
    size_t mark;
    /* Where the attributes begin that are still behind that text, 0 for none. */
    size_t   tail;
    unsigned frames; /* open tables and arrays */
    unsigned level;  /* open elements */
    /* What is kept by frame, and the names, in one block: own, or the room of
       cfi_encoder_deepen. First where each frame's name begins in the path, two
       bytes each (it ends where the next begins; a table in an array has the
       array's), then a byte of XE_* for each, then the path: the names from the
       front, and from the end down the prefixes declared by the open elements,
       the last first: the declaring frame, the length and the prefix. */
    cf_u16*  from; /* the block, and in it: */
    char*    path;
    unsigned plen; /* of the names in the path */
    unsigned low;  /* where the prefixes begin in the path */
    cf_u16   own[((XE_FRAMES * 3) + CF_KEY_MAX + XE_PREFIXES + 1) / 2];
} xml_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char xml_enc_fits[(sizeof(xml_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

/* The encoder of cf_codec_xml: xml_emit.c. */
cf_bool cfi_xml_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
/* The bytes of room for `most` levels past the build's, and the state made by
   the encoder moved into it (D-331, cfi_encoder_deepen). */
size_t cfi_xml_enc_room(size_t most);
void   cfi_xml_enc_deepen(void* state, void* room, size_t most);

/* Whether the reader takes the `n` bytes at `p` as one name, without a colon
   (xml.c). */
cf_bool cfi_xml_name_ok(const char* p, size_t n);

#endif /* CF_WITH_XML && CF_WITH_EMIT */

#endif /* CONFIGFORGE_XML_INTERNAL_H */
