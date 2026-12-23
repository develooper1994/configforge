/*
 * tlv_internal.h - what tlv.c and tlv_edit.c share (F-3h, D-131). Private to
 * lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_TLV_INTERNAL_H
#define CONFIGFORGE_TLV_INTERNAL_H

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"

#if CF_WITH_TLV

/* The layout of a codec cf_tlv_codec made, NULL for any other codec. */
const cf_tlv_layout* cfi_tlv_layout_of(const cf_codec* c);

/* A CF_TLV_ type's word, with its article: "an int". */
const char* cfi_tlv_type_word(int type);

#endif /* CF_WITH_TLV */

#endif /* CONFIGFORGE_TLV_INTERNAL_H */
