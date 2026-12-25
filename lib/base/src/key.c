/*
 * key.c - validation of canonical configuration keys. C89.
 */

#include "configforge/cf_error.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#include <stddef.h>

cf_bool cf_key_valid(const char* key, size_t len) {
    /* CF_KEY_MAX counts the terminator, as every buffer that holds a key
       does: the longest key is one byte shorter. */
    return cfi_key_valid_n(key, len, (size_t)CF_KEY_MAX - 1u);
}

cf_bool cfi_key_valid_n(const char* key, size_t len, size_t limit) {
    size_t i;

    if ((key == NULL) || (len == 0u) || (len > limit)) {
        return CF_FALSE;
    }
    if ((key[0] == '.') || (key[len - 1u] == '.')) {
        return CF_FALSE;
    }
    for (i = 0; i < len; ++i) {
        char c;

        while ((i < len) && (cf_is_lower((unsigned char)key[i]) ||
                             cf_is_digit((unsigned char)key[i]))) {
            ++i; /* most of a key */
        }
        if (i == len) {
            break;
        }
        c = key[i];

        /* Canonical form is lowercase ASCII. Uppercase is rejected
           rather than folded, because folding is where two distinct
           keys quietly become one. */
        if ((c == '_') || (c == '-')) {
            continue;
        }
        /* A dot is not the last byte, which was looked at; another dot after it
           would be an empty segment. */
        if ((c != '.') || ((i + 1u) >= len) || (key[i + 1u] == '.')) {
            return CF_FALSE;
        }
    }
    return CF_TRUE;
}
