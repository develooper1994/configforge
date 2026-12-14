"""Bounded 1–3 character exponent accumulation glued to the existing exact readers."""
from pathlib import Path
old=r'''        a = s->p;
        while (s->p < s->end && cf_is_digit((unsigned char)*s->p)) {
            ++s->p;
        }
        if ((size_t)(s->p - a) > 3u) {
            exp_ok = CF_FALSE;
        } else {
            while (a < s->p) {
                exponent = exponent * 10 + (*a++ - '0');
            }
            if (eneg) {
                exponent = -exponent;
            }
        }
'''
new=r'''        /* First digit is validated. Accumulate up to three digits once.
           Longer spellings still use the original complete-span fallback. */
        exponent = *s->p++ - '0';
        if (s->p < s->end && cf_is_digit((unsigned char)*s->p)) {
            exponent = exponent * 10 + (*s->p++ - '0');
            if (s->p < s->end && cf_is_digit((unsigned char)*s->p)) {
                exponent = exponent * 10 + (*s->p++ - '0');
                if (s->p < s->end && cf_is_digit((unsigned char)*s->p)) {
                    exp_ok = CF_FALSE;
                    do {
                        ++s->p;
                    } while (s->p < s->end && cf_is_digit((unsigned char)*s->p));
                }
            }
        }
        if (eneg) {
            exponent = -exponent;
        }
'''
for base,output in [('shared','exponent'),('cursor','merged')]:
    s=Path(f'json-{base}.c').read_text()
    at=s.index(old)
    assert s.count(old)==1
    decl=s.rindex('        const char* a;\n',0,at)
    assert s[decl:at].count('const char* a;')==1
    s=s[:decl]+s[decl:at].replace('        const char* a;\n','',1)+new+s[at+len(old):]
    Path(f'json-{output}.c').write_text(s)
