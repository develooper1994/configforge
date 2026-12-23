/* What the sources that read a file share for compressed bytes (Y-18, D-200). */
#ifndef CONFIGFORGE_BRIDGE_UNPACK_H
#define CONFIGFORGE_BRIDGE_UNPACK_H

#include "configforge/cf_alloc.h"
#include "configforge/cf_error.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

struct cf_unpacker;

/* The program's own methods, borrowed; the built-in ones come after them. */
typedef struct cfi_unpackers {
    const struct cf_unpacker* const* list;
    size_t                           n;
} cfi_unpackers;

/* What the two calls below take as `flags` for one document: `flags`, or
   CFI_UNPACK_LEAVE when they name no method and the document goes to a codec of
   the program's own: `handed`, or one of `codecs` by `format` or by the whole
   `path`. Such a codec may unpack the bytes itself. */
#define CFI_UNPACK_LEAVE 1u
unsigned cfi_unpack_flags(unsigned flags, const cf_codec* handed,
                          const cf_codec* const* codecs, size_t ncodecs,
                          const char* format, const char* path);

/* `path` as the format is chosen by it: without its last extension when that
   is a method's and `flags` do not say CF_COMPRESSED_NONE, a copy from `ar`;
   else `path` itself. `*packed` says which. NULL when `ar` is full. */
const char* cfi_unpack_inner(unsigned flags, const cfi_unpackers* own, const char* path,
                             cf_bool* packed, cf_arena* ar);

/* `raw` as a reader wants it: itself, `*used` NULL, or what a method made of
   it in `ar`, `*used` that method's name and out->name "app.toml.gz (gzip)".
   The flags decide, then the last extension of raw->name, then the first
   bytes. False with `err` set. */
cf_bool cfi_unpack(unsigned flags, const cfi_unpackers* own, const cf_blob* raw,
                   cf_blob* out, const char** used, cf_arena* ar, cf_error* err);

#endif
