"""Generate a parser-local, conservative fast-probe fallback experiment."""
from pathlib import Path
p=Path('json-fused.c')
s=p.read_text()
a='''    cf_text_track      tr;'''
assert s.count(a)==1
s=s.replace(a,a+'''
#if CF_WITH_REAL
    unsigned json_short_cooldown;
#endif''')
a='''    if (!s->json5) {
        size_t used;
        double value;
        if (cfi_json_short_real(start, (size_t)(s->end-start), &used, &value)) {
            s->p += used;
            cf_value_real(v, value);
            return CF_TRUE;
        }
    }
'''
b='''    if (!s->json5) {
        if (s->json_short_cooldown == 0u) {
            size_t used;
            double value;
            if (cfi_json_short_real(start, (size_t)(s->end-start), &used, &value)) {
                s->p += used;
                cf_value_real(v, value);
                return CF_TRUE;
            }
            /* If a shape is not supported, amortize the duplicate scan.
               The ordinary checked conversion handles all skipped probes. */
            s->json_short_cooldown = 7u;
        } else {
            --s->json_short_cooldown;
        }
    }
'''
assert s.count(a)==1
s=s.replace(a,b)
a='''    s.json5 = json5;'''
assert s.count(a)==1
s=s.replace(a,a+'''
#if CF_WITH_REAL
    s.json_short_cooldown = 0u;
#endif''')
# JSON5 remains on its original path. The counter is stack-local for each input.
Path('json-fused-cooldown.c').write_text(s)
