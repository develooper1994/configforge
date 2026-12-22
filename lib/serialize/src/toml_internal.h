/*
 * toml_internal.h - what toml.c and toml_emit.c share (D-150). Private to
 * lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_TOML_INTERNAL_H
#define CONFIGFORGE_TOML_INTERNAL_H

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#define TOML_MAX_DEPTH CF_MAX_DEPTH

#if CF_WITH_TOML && CF_WITH_EMIT

typedef struct toml_enc {
    cf_encoder_head head; /* first: CF_ENCODE_COMPACT (D-243) */
    cf_sink*        out;
    char            path[CF_KEY_MAX];
    size_t          plen;
    size_t          hlen; /* how much of path the current [header] covers */
    cf_u16          stack[TOML_MAX_DEPTH + 2]; /* lengths within path */
    int             depth; /* tables open outside any inline value */
    int             inl;   /* inline levels open: arrays and inline tables */
    cf_u8           first[TOML_MAX_DEPTH + 2];
    cf_u8           is_array[TOML_MAX_DEPTH + 2];
    cf_bool         header_pending;
    cf_bool         headed; /* a [header] has been written */
} toml_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char toml_enc_fits[(sizeof(toml_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

/* The encoder of cf_codec_toml: toml_emit.c. */
cf_bool cfi_toml_encoder(cf_sink* out, void* state, cf_doc_sink* sink);

#endif /* CF_WITH_TOML && CF_WITH_EMIT */

#endif /* CONFIGFORGE_TOML_INTERNAL_H */
