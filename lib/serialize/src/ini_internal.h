/*
 * ini_internal.h - what ini.c and ini_emit.c share (D-150). Private to
 * lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_INI_INTERNAL_H
#define CONFIGFORGE_INI_INTERNAL_H

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#if CF_WITH_INI
/* `name[]` or `name[i]`, which the reader takes for an element of `name`:
   the length of `name`, or 0 when `key` is neither (ini.c). */
size_t cfi_ini_bracket(const char* key, size_t klen, size_t* index);
#endif

#if CF_WITH_INI && CF_WITH_EMIT

typedef struct ini_enc {
    cf_encoder_head head; /* first: CF_ENCODE_COMPACT (D-243) */
    cf_sink*        out;
    char            path[CF_KEY_MAX];
    size_t          plen;
    cf_u16          stack[CF_MAX_DEPTH]; /* lengths within path */
    int             depth;
    /* The depth of the open table whose section the output is in, 1 before
       any header; 0 when it is in none of the open tables'. */
    int section;
    /* Inside an array: its name is path[arr_from, plen), written before
       each element's "[] = ". */
    cf_bool arrays;
    size_t  arr_from;
} ini_enc;

/* cf_emit keeps this on its own frame, in CF_ENCODER_STATE_MAX bytes. */
typedef char ini_enc_fits[(sizeof(ini_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

/* The encoder of cf_codec_ini: ini_emit.c. */
cf_bool cfi_ini_encoder(cf_sink* out, void* state, cf_doc_sink* sink);

/* For ini_edit.c: whether the reader gives back a value's name, or a segment
   of a section's; and a finite value with no line break as INI spells it. */
cf_bool cfi_ini_key_ok(const char* p, size_t n, cf_bool array);
cf_bool cfi_ini_segment_ok(const char* p, size_t n);
void    cfi_ini_put_value(cf_sink* out, const cf_value* v);

#endif /* CF_WITH_INI && CF_WITH_EMIT */

#endif /* CONFIGFORGE_INI_INTERNAL_H */
