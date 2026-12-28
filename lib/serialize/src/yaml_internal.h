/*
 * yaml_internal.h - what yaml.c and yaml_emit.c share (D-150). Private to
 * lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_YAML_INTERNAL_H
#define CONFIGFORGE_YAML_INTERNAL_H

#include "configforge/cf_serialize.h"
#include "configforge/cf_yamlparse.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#if CF_WITH_YAML && !CF_YAML_LIBFYAML && !CF_YAML_LIBYAML
/* cf_yaml_parse over a feed (yamlparse.c), its window from ev->work, which grows
   it for a longer line. `*read` is how far the document is read when an alias is
   met. */
cf_bool cfi_yaml_parse_window(cfi_window* w, const char* file, const cf_yp_events* ev,
                              size_t most, size_t* read, cf_error* err);
/* cf_yaml_parse of a document of up to `most` levels (D-331). */
cf_bool cfi_yaml_parse_within(const cf_blob* in, const char* file,
                              const cf_yp_events* ev, size_t most, cf_error* err);
#endif

#if CF_WITH_YAML && CF_WITH_EMIT

typedef struct yaml_enc {
    cf_encoder_head head; /* first: CF_ENCODE_COMPACT (D-243) */
    cf_sink*        out;
    int             depth; /* containers open, the top-level one included */
    int             most;  /* what depth may reach */
    unsigned char*  is_seq;
    unsigned char*  empty; /* opened, nothing in it yet */
    unsigned char   own_seq[CF_MAX_DEPTH + 1];
    unsigned char   own_empty[CF_MAX_DEPTH + 1];
} yaml_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char yaml_enc_fits[(sizeof(yaml_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

/* The encoder of cf_codec_yaml: yaml_emit.c. */
cf_bool cfi_yaml_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
/* The bytes of room for `most` levels past the build's, and the state made by
   the encoder moved into it (D-331, cfi_encoder_deepen). */
size_t cfi_yaml_enc_room(size_t most);
void   cfi_yaml_enc_deepen(void* state, void* room, size_t most);

/* A key, and a value, as the encoder writes them, for the editor
   (yaml_edit.c): CF_FALSE for text that is not UTF-8, with less written. */
cf_bool cfi_yaml_put_key(cf_sink* out, const char* p, size_t n);
cf_bool cfi_yaml_put_value(cf_sink* out, const cf_value* v);

#endif /* CF_WITH_YAML && CF_WITH_EMIT */

#endif /* CONFIGFORGE_YAML_INTERNAL_H */
