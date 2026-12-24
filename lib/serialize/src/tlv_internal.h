/*
 * tlv_internal.h - what tlv.c and tlv_edit.c share (F-3h, D-131). Private to
 * lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_TLV_INTERNAL_H
#define CONFIGFORGE_TLV_INTERNAL_H

#include "configforge/cf_serialize.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#if CF_WITH_TLV

/* The layout of a codec cf_tlv_codec made, NULL for any other codec. */
const cf_tlv_layout* cfi_tlv_layout_of(const cf_codec* c);

/* What a fixed layout may say beyond its widths (D-147): each 0 in a layout from before
   2.5, whose size ends ahead of them. */
typedef struct cfi_tlv_more {
    unsigned field_order;
    unsigned tag_bits;
    unsigned length_bits;
    cf_bool  any;      /* one of them is set, or CF_TLV_IMPLIED_LENGTH is */
    cf_bool  by_width; /* a value's length is its entry's width: TVL, implied */
} cfi_tlv_more;

void cfi_tlv_more_of(const cf_tlv_layout* l, cfi_tlv_more* m);

/* A CF_TLV_ type's word, with its article: "an int". */
const char* cfi_tlv_type_word(int type);

#endif /* CF_WITH_TLV */

#endif /* CONFIGFORGE_TLV_INTERNAL_H */
