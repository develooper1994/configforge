"""Retain the measured short-decimal baseline; specialize only wide integer exits."""
from pathlib import Path
s=Path('json-early19.c').read_text()
needle='''        if (point == NULL &&
            (p == end || (*p != '.' && *p != 'e' && *p != 'E' &&
'''
new='''        if (point == NULL && (size_t)(p - first) >= 10u &&
            (p == end || (*p != '.' && *p != 'e' && *p != 'E' &&
'''
assert s.count(needle)==1
Path('json-wide.c').write_text(s.replace(needle,new))
# Distinct compatibility candidate: radix scanner has no scratch and
# can keep the range guard without a decimal-sized digit-count limit.
t=Path('toml-radix.c').read_text()
a=t.index('static cf_bool toml_radix_int(')
b=t.index('static cf_bool toml_number(',a)
fn=t[a:b]
fn=fn.replace('int base, size_t cap)', 'int base)').replace('    size_t n = 0u;','    cf_bool any = CF_FALSE;')
old='''            if (n + 1u >= cap) {
                return toml_fail(s, start, CF_REASON_NUMBER, "malformed integer");
            }
            ++n;
'''
assert fn.count(old)==1
fn=fn.replace(old,'            any = CF_TRUE;\n').replace('if (n != 0u &&','if (any &&').replace('if (n == 0u)','if (!any)')
t=t[:a]+fn+t[b:]
t=t.replace('Known power-of-two radix: retain the legacy digit cap, syntax and','Known power-of-two radix: preserve syntax and')
t=t.replace('toml_radix_int(s, start, v, base, sizeof buf)','toml_radix_int(s, start, v, base)')
Path('toml-radixwide.c').write_text(t)
