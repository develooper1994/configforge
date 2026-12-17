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
    if (n >= 4 && ((u[0] == 0xFF && u[1] == 0xFE && u[2] == 0 && u[3] == 0) ||
                   (u[0] == 0 && u[1] == 0 && u[2] == 0xFE && u[3] == 0xFF))) {
        return CF_FALSE;
    }
    if (n >= 2 && u[0] == 0xFF && u[1] == 0xFE) {
        *enc  = CF_ENCODING_UTF16LE;
        *skip = 2;
    } else if (n >= 2 && u[0] == 0xFE && u[1] == 0xFF) {
        *enc  = CF_ENCODING_UTF16BE;
        *skip = 2;
    }
    return CF_TRUE;
}

#endif
