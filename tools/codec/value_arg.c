/*
 * value_arg.c - a value given on the command line, for `codec set` (edit.c) and
 * `configforge patch` (patch.c). C89.
 */

#include "codec.h"

#include <string.h>

cf_bool codec_value_as(const char* type, const char* s, cf_value* v) {
    const size_t n = strlen(s);

    if (strcmp(type, "text") == 0) {
        cf_value_text(v, s, n);
        return CF_TRUE;
    }
    if (strcmp(type, "null") == 0) {
        cf_value_null(v);
        return (strcmp(s, "null") == 0) ? CF_TRUE : CF_FALSE;
    }
    if (strcmp(type, "bool") == 0) {
        cf_value_bool(v, (strcmp(s, "true") == 0) ? CF_TRUE : CF_FALSE);
        return (strcmp(s, "true") == 0 || strcmp(s, "false") == 0) ? CF_TRUE : CF_FALSE;
    }
    if (strcmp(type, "int") == 0) {
        return cf_value_from_text(CF_TYPE_INT, s, n, v);
    }
    return cf_value_from_text(CF_TYPE_REAL, s, n, v);
}

const char* codec_reads_as(const char* s) {
    cf_value v;

    if (strcmp(s, "null") == 0 || strcmp(s, "~") == 0 || s[0] == '\0') {
        return "null";
    }
    if (strcmp(s, "true") == 0 || strcmp(s, "false") == 0) {
        return "bool";
    }
    /* Refused is what looks like a real and is past the largest. */
    if (!cf_value_infer(s, strlen(s), &v) || v.type == CF_TYPE_REAL) {
        return "real";
    }
    return (v.type == CF_TYPE_INT) ? "int" : "text";
}
