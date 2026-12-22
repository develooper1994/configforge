/*
 * number_internal.h - what the readers of numbers share (D-241).
 */
#ifndef CF_NUMBER_INTERNAL_H
#define CF_NUMBER_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"
#include "configforge/cf_value.h"

#include <float.h>

/* The refusal cf_number_options.underflow asks for. */
#define CFI_UNDERFLOW_TEXT "a real too small for a double, read as zero"

#if CF_WITH_REAL
/* Whether a value is a real that is not finite, which most formats have no
   spelling for. */
CF_INLINE cf_bool cfi_value_nonfinite(const cf_value* v) {
    return (v->type == CF_TYPE_REAL && !(v->u.r <= DBL_MAX && v->u.r >= -DBL_MAX))
               ? CF_TRUE
               : CF_FALSE;
}

/* An infinity, or NaN (which has no sign here), by its bits: no arithmetic
   that raises, and no macro C89 lacks. */
#define cfi_f64_nonfinite(is_nan, neg)                                                 \
    cf_f64_from_bits((cf_u64)((is_nan) ? 0x7FF8u : ((neg) ? 0xFFF0u : 0x7FF0u)) << 48)
#else
#define cfi_value_nonfinite(v) CF_FALSE
#endif

#endif
