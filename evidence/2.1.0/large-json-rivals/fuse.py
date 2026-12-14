from pathlib import Path
p=Path('src/lib/text/src/encoding.c')
s=p.read_text()
i=s.index('#include ')
s=s[:i]+'#include "lanes/lanes.h"\n\n'+s[i:]
old='    at = (n == 0) ? 0 : cf_text_utf8_valid(p, n);'
new='''    /* Explicit host trial: select only once per large text input.
       Keep the original scalar path for tiny inputs, no AVX2 CPU/OS,
       or obvious leading non-ASCII. No input padding or extra index. */
    if (n >= 1024u && (unsigned char)p[0] < 0x80u) {
        const lanes_ops* ops = lanes_by_isa(LANES_ISA_AVX2);

        at = ops != NULL ? ops->utf8_valid((const unsigned char*)p, n)
                         : cf_text_utf8_valid(p, n);
    } else {
        at = (n == 0u) ? 0u : cf_text_utf8_valid(p, n);
    }'''
assert s.count(old)==1
p.write_text(s.replace(old,new))
