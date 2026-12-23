/*
 * compress_internal.h - what the one-call entry points (compress.c) and the
 * streams (stream.c) share: the options resolved, the bound, and the words a
 * refusal is given in, so that both say the same thing of the same bytes.
 */

#ifndef CONFIGFORGE_COMPRESS_INTERNAL_H
#define CONFIGFORGE_COMPRESS_INTERNAL_H

#include "configforge/cf_compress.h"

#define CFI_SIZE_MAX ((size_t)-1)

/* Every member of the options settled: the caller's, else the method's. */
void cfi_unpack_resolve(const cf_unpacker* u, const cf_unpack_options* o,
                        cf_unpack_options* r);
void cfi_pack_resolve(const cf_packer* p, const cf_pack_options* o, cf_pack_options* r);

/* The bound of resolved options for `n` input bytes, saturated. */
size_t cfi_unpack_bound(const cf_unpack_options* r, size_t n);

/* The method that reads the bytes `u` is given: `u`, or a chain's first. */
const cf_unpacker* cfi_unpack_first(const cf_unpacker* u);

/* A method's name for a message. */
const char* cfi_method_name(const char* name);

/* `err` for more than `limit` bytes made of `n`. */
void cfi_unpack_bomb(cf_error* err, const char* name, size_t limit, size_t n);
/* `err` for what the method `name` refused in its own words, `inner`. */
void cfi_unpack_refused(cf_error* err, const char* name, const cf_error* inner);
void cfi_pack_refused(cf_error* err, const char* name, const cf_error* inner);

/* Whether the value has the streaming form, and its `size` reaches it. */
cf_bool cfi_unpack_streams(const cf_unpacker* u);
cf_bool cfi_pack_streams(const cf_packer* p);

/* cf_unpack and cf_pack for a method that has only the streaming form: opened
   over the memory and drained into `ar`, which its state comes from too. */
cf_bool cfi_unpack_drain(const cf_unpacker* u, const cf_unpack_options* o,
                         const unsigned char* in, size_t n, cf_arena* ar,
                         unsigned char** out, size_t* out_n, cf_error* err);
cf_bool cfi_pack_drain(const cf_packer* p, const cf_pack_options* o,
                       const unsigned char* in, size_t n, cf_arena* ar,
                       unsigned char** out, size_t* out_n, cf_error* err);

#endif /* CONFIGFORGE_COMPRESS_INTERNAL_H */
