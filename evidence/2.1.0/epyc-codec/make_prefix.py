from pathlib import Path
import subprocess, sys
w=int(sys.argv[1])
subprocess.run([sys.executable, 'make_span.py',str(w)],check=True)
p=Path('src/lib/serialize/src/json.c')
s=p.read_text().replace('static cf_bool js_plain_block','static size_t js_plain_block')
if w==32:
    s=s.replace('return _mm256_movemask_epi8(_mm256_or_si256(_mm256_or_si256(q, e), c)) == 0;', '''const unsigned int mask =
        (unsigned int)_mm256_movemask_epi8(_mm256_or_si256(_mm256_or_si256(q, e), c));
    return mask != 0 ? (size_t)__builtin_ctz(mask) : 32u;''')
else:
    s=s.replace('return (q | e | c) == 0;', '''const unsigned long long mask = (unsigned long long)(q | e | c);
    return mask != 0 ? (size_t)__builtin_ctzll(mask) : 64u;''')
    s=s.replace('const unsigned long long mask = (unsigned long long)(q | e | c);','const unsigned long mask = (unsigned long)(q | e | c);').replace('__builtin_ctzll(mask)','__builtin_ctzl(mask)')
old=f'''        if (!s->json5 && (size_t)(s->end - s->p) >= {w}u &&
            cap - n > {w}u && js_plain_block(s->p)) {{
            if (dst != NULL) {{
                memcpy(dst + n, s->p, {w}u);
            }}
            s->p += {w}u;
            n += {w}u;
            continue;
        }}'''
new=f'''        if (!s->json5 && (size_t)(s->end - s->p) >= {w}u && cap - n > {w}u) {{
            const size_t span = js_plain_block(s->p);
            if (span != 0u) {{
                if (dst != NULL) {{
                    memcpy(dst + n, s->p, span);
                }}
                s->p += span;
                n += span;
                if (span == {w}u) {{
                    continue;
                }}
            }}
        }}'''
assert s.count(old)==1
p.write_text(s.replace(old,new))
