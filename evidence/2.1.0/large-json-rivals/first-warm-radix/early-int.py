"""One-pass integer exits from the existing checked array+mantissa cursor."""
from pathlib import Path
src=Path('json-both.c').read_text()
mark='''        if (p == stop && p < end) {
            /* The u64 prefix is full: find the extent without accumulating. */'''
assert src.count(mark)==1
for n in (9,19):
    small=r'''        /* At most nine decimal digits are already known to fit.
           Reuse the existing cursor; any fraction/exponent goes below. */
        if (point == NULL && (size_t)(p - first) <= 9u &&
            (p == end || (*p != '.' && *p != 'e' && *p != 'E'))) {
            s->p = p;
            cf_value_int(v, neg ? -(cf_i64)mag : (cf_i64)mag);
            return CF_TRUE;
        }
'''
    full=r'''        /* Only exit after the entire integer span, including width 19.
           Decimal, exponent and nonrepresentable values continue unchanged. */
        if (point == NULL &&
            (p == end || (*p != '.' && *p != 'e' && *p != 'E' &&
                          (p < stop || !cf_is_digit((unsigned char)*p))))) {
            const cf_u64 hi = ((cf_u64)1u << 63) - (cf_u64)1u;
            if (mag <= hi) {
                s->p = p;
                cf_value_int(v, neg ? -(cf_i64)mag : (cf_i64)mag);
                return CF_TRUE;
            }
            if (neg && mag == hi + (cf_u64)1u) {
                s->p = p;
                cf_value_int(v, -(cf_i64)hi - (cf_i64)1u);
                return CF_TRUE;
            }
        }
'''
    Path(f'json-early{n}.c').write_text(src.replace(mark,(small if n==9 else full)+mark))
