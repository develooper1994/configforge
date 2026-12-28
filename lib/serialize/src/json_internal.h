/*
 * json_internal.h - what json.c and json_emit.c share (D-150). Private to
 * lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_JSON_INTERNAL_H
#define CONFIGFORGE_JSON_INTERNAL_H

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#define JS_MAX_DEPTH CF_MAX_DEPTH

#if CF_WITH_JSON && CF_WITH_EMIT

typedef struct js_enc {
    cf_encoder_head head; /* first: the caller's flags (D-91, D-242) */
    cf_sink*        out;
    int             depth;
    int             most;       /* the levels it writes, the document the first */
    cf_u8*          need_comma; /* own_comma, or the room of cfi_encoder_deepen */
    /* Which bracket opened each level. A table and an array close
       differently and the event that closes them is the same, so the
       encoder has to remember. */
    char* brace;
    cf_u8 own_comma[JS_MAX_DEPTH + 2];
    char  own_brace[JS_MAX_DEPTH + 2];
} js_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char js_enc_fits[(sizeof(js_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

/* The encoder of cf_codec_json and cf_codec_json5: json_emit.c. */
cf_bool cfi_json_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
/* The bytes of room for `most` levels past the build's, and the state made by
   the encoder moved into it (D-331, cfi_encoder_deepen). */
size_t cfi_json_enc_room(size_t most);
void   cfi_json_enc_deepen(void* state, void* room, size_t most);

#if CF_WITH_JSONL
/* Where the writer of JSON Lines is, outside its records. */
typedef enum jsl_at {
    JSL_AT_START = 0,
    JSL_AT_TOP,  /* in the document's table */
    JSL_AT_ROWS, /* in the list */
    JSL_AT_END   /* behind it */
} jsl_at;

typedef struct jsl_enc {
    js_enc record; /* first, for its head; its depth is -1 between two records */
    jsl_at at;
} jsl_enc;

typedef char jsl_enc_fits[(sizeof(jsl_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

/* The encoder of cf_codec_jsonl: json_emit.c. */
cf_bool cfi_jsonl_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
void    cfi_jsonl_enc_deepen(void* state, void* room, size_t most);
#endif

/* A finite value as JSON spells it: json_emit.c. */
void cfi_json_put_value(cf_sink* out, const cf_value* v);

#endif /* CF_WITH_JSON && CF_WITH_EMIT */

#endif /* CONFIGFORGE_JSON_INTERNAL_H */
