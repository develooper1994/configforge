/* EVA harness for the float printer of lib/numeric (card L-14b, D-154).
   Run by scripts/check/eva.cmake; never built into the library. Every
   finite double (the longest shortest form, "-1.7976931348623157e+308", is
   24 bytes) is printed into a 40-byte buffer at every capacity from 0 to
   40, so a write past the 25 bytes a double needs is visible. NaN and
   infinity return 0 (cf_numeric.h): two more calls. The reader and the bit
   conversions are L-14a's (eva_numeric_float.c). The check below is the
   harness's own assertion: the log of the run holds no
   Frama_C_show_each_bad line when the result never exceeds cap. */
#include "__fc_builtin.h"
#include <stddef.h>

#include "configforge/cf_numeric.h"
#include "configforge/cf_port.h"

#define BUF 40

int main(void) {
    volatile double zero = 0.0;
    char            buf[BUF];
    size_t          cap = (size_t)Frama_C_interval(0, BUF);
    double v = Frama_C_double_interval(-1.7976931348623157e+308,
                                       1.7976931348623157e+308);
    size_t          n;

    /* EVA keeps no relation between n and cap: one state a capacity lets the
       check below hold (without it the check fires for n in 3..39). */
    //@ split cap;
    n = cf_f64_to_text(v, buf, cap);
    if (n > cap) {
        Frama_C_show_each_bad(n);
    }
    n = cf_f64_to_text(1.0 / zero, buf, cap);
    if (n > cap) {
        Frama_C_show_each_bad(n);
    }
    n = cf_f64_to_text(zero / zero, buf, cap);
    if (n > cap) {
        Frama_C_show_each_bad(n);
    }
    return 0;
}
