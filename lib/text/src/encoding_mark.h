#ifndef CF_ENCODING_MARK_H
#define CF_ENCODING_MARK_H

#include "configforge/cf_encoding.h"

/* Only the UTF-16/32 prefix classification. UTF-8, including its own
   mark, is left to the callers as before. UTF-32 must be checked first:
   its little-endian mark starts with the UTF-16LE mark. A false result
   leaves the default encoding and no skipped bytes. */
static cf_bool cfi_encoding_mark(const char* p, size_t n, unsigned* enc, size_t* skip) {
    const unsigned char* u = (const unsigned char*)p;

    *enc  = CF_ENCODING_UTF8;
    *skip = 0;
    if ((n >= 4u) &&
        (((u[0u] == 0xFFu) && (u[1u] == 0xFEu) && (u[2u] == 0u) && (u[3u] == 0u)) ||
         ((u[0u] == 0u) && (u[1u] == 0u) && (u[2u] == 0xFEu) && (u[3u] == 0xFFu)))) {
        return CF_FALSE;
    }
    if ((n >= 2u) && (u[0u] == 0xFFu) && (u[1u] == 0xFEu)) {
        *enc  = CF_ENCODING_UTF16LE;
        *skip = 2;
    } else if ((n >= 2u) && (u[0u] == 0xFEu) && (u[1u] == 0xFFu)) {
        *enc  = CF_ENCODING_UTF16BE;
        *skip = 2;
    } else {
        /* every other case needs nothing */
    }
    return CF_TRUE;
}

#endif
