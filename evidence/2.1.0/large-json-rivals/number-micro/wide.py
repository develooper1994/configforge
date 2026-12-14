"""Extend the compact experiment to the full useful binary64 exponent window."""
from pathlib import Path
original = Path('interval.py').read_text()
for a,b in [('range(-48, 49)','range(-343, 309)'), ('cf_interval_powers[97]','cf_interval_powers[652]'),
            ('exponent < -48 || exponent > 48','exponent < -343 || exponent > 308'),
            ('[exponent + 48]','[exponent + 343]')]:
    assert original.count(a)==1
    original=original.replace(a,b)
mark='    q = cf_interval_round(lo, shift);'
insert='''    /* The subnormal lattice is fixed at 2^-1074. Round directly
       there, never first to 53 significant bits. The product and its
       upper bound are strictly below 2^128. */
    if (power->scale + (int)shift < -1074) {
        shift = (unsigned)(-1074 - power->scale);
        if (shift == 128u) {
            return CF_FALSE;
        }
        if (shift > 128u) {
            *out = negative ? -0.0 : 0.0;
            return CF_TRUE;
        }
    }
'''
assert original.count(mark)==1
original=original.replace(mark,insert+mark)
mark='    *out = negative ? -magnitude : magnitude;'
assert original.count(mark)==1
original=original.replace(mark,'''    if (!(magnitude <= DBL_MAX)) {
        return CF_FALSE;
    }
'''+mark)
exec(compile(original,'wide-interval-generated.py','exec'))
