/*
 * key.c - validation of canonical configuration keys. C89.
 */

#include "configforge/cf_error.h"
#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"

#include <stddef.h>

/* A byte of a name but for '-', ':' and '#'. */
static cf_bool key_word(char c) {
    return (cf_is_lower((unsigned char)c) || cf_is_digit((unsigned char)c) ||
            (c == '_'))
               ? CF_TRUE
               : CF_FALSE;
}

/* A ':' or a '#' at key[i], i below len, where a key may have it: XML's "p:port" and
   "#text" (D-310). A ':' is between two bytes of a name, so that "${key:-text}" and
   "${name::text}" are read one way; a '#' begins a segment that goes on. */
static cf_bool key_mark(const char* key, size_t len, size_t i) {
    cf_bool ok = CF_FALSE;

    if (((i + 1u) < len) && (key_word(key[i + 1u]) != CF_FALSE)) {
        if (key[i] == ':') {
            ok =
                ((i != 0u) && (key_word(key[i - 1u]) != CF_FALSE)) ? CF_TRUE : CF_FALSE;
        } else {
            ok = ((key[i] == '#') && ((i == 0u) || (key[i - 1u] == '.'))) ? CF_TRUE
                                                                          : CF_FALSE;
        }
    }
    return ok;
}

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
        if ((c == '_') || (c == '-') || (key_mark(key, len, i) != CF_FALSE)) {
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
