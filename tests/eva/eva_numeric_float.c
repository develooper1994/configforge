/* EVA harness for the float readers of lib/numeric (card L-14a, D-154).
   Run by scripts/check/eva.cmake; never built into the library. A text is
   64 unknown bytes with a length in 0..64 and need not be NUL-terminated
   (the API takes a length); every bit pattern covers its whole range. The
   printer and the digit generator are L-14b's (eva_numeric_print.c); a
   text longer than 64 bytes, which reaches the clamp of CF_PARSE_DIGITS,
   is left to the unit tests and the fuzzers (docs/Safety.md). */
#include "__fc_builtin.h"
#include <stddef.h>

#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"

#define BUF 64

int main(void) {
    char   text[BUF];
    size_t len = (size_t)Frama_C_interval(0, BUF);
    size_t end;
    double d;
    cf_u64 hi;
    cf_u64 lo;

    Frama_C_make_unknown(text, BUF);

    (void)cf_text_to_f64(text, len, &d, &end);
    (void)cf_text_to_f64(text, len, &d, NULL);

    hi = (cf_u64)Frama_C_unsigned_int_interval(0, 0xFFFFFFFFu);
    lo = (cf_u64)Frama_C_unsigned_int_interval(0, 0xFFFFFFFFu);
    (void)cf_f64_from_bits((hi << 32) | lo);
    (void)cf_f64_from_f16_bits((cf_u32)Frama_C_unsigned_int_interval(0, 0xFFFFu));
    (void)cf_f64_from_f32_bits((cf_u32)Frama_C_unsigned_int_interval(0, 0xFFFFFFFFu));
    return 0;
}
