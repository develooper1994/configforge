/*
 * value_arg.c - a value given on the command line, for `codec set` (edit.c) and
 * `configforge patch` (patch.c). It sees the library's internal tier, for the reading
 * of numbers: see CMakeLists.txt. C89.
 */

#include "codec.h"

#include "configforge/cf_numeric.h"

#include <string.h>

cf_bool codec_value_as(const char* type, const char* s, cf_value* v) {
    const size_t n = strlen(s);
    cf_i64       i;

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
        if (!cf_text_to_i64(s, n, &i, NULL)) {
            return CF_FALSE;
        }
        cf_value_int(v, i);
        return CF_TRUE;
    }
#if CF_WITH_REAL
    {
        double d;

        if (cf_text_to_f64(s, n, &d, NULL)) {
            cf_value_real(v, d);
            return CF_TRUE;
        }
    }
#endif
    return CF_FALSE;
}

const char* codec_reads_as(const char* s) {
    if (strcmp(s, "null") == 0 || strcmp(s, "~") == 0 || s[0] == '\0') {
        return "null";
    }
    if (strcmp(s, "true") == 0 || strcmp(s, "false") == 0) {
        return "bool";
    }
    switch (cf_infer_scalar(s, strlen(s))) {
    case CF_SCALAR_INT:
        return "int";
    case CF_SCALAR_REAL:
        return "real";
    case CF_SCALAR_BOOL:
    case CF_SCALAR_TEXT:
        break;
    }
    return "text";
}
