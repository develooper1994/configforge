from pathlib import Path
import sys
p=Path('src/lib/serialize/src/json.c')
s=Path('json.orig.c').read_text()
w=int(sys.argv[1])
s=s.replace('#include <stddef.h>','#include <stddef.h>\n#include <immintrin.h>')
pos=s.index('static size_t js_string(')
if w==32:
    body='''
    const __m256i v = _mm256_loadu_si256((const __m256i_u*)p);
    const __m256i q = _mm256_cmpeq_epi8(v, _mm256_set1_epi8('"'));
    const __m256i e = _mm256_cmpeq_epi8(v, _mm256_set1_epi8(92));
    const __m256i bound = _mm256_set1_epi8(31);
    const __m256i c = _mm256_cmpeq_epi8(_mm256_max_epu8(v, bound), bound);
    return _mm256_movemask_epi8(_mm256_or_si256(_mm256_or_si256(q, e), c)) == 0;
'''
elif w==64:
    body='''
    const __m512i v = _mm512_loadu_si512((const void*)p);
    const __mmask64 q = _mm512_cmpeq_epi8_mask(v, _mm512_set1_epi8('"'));
    const __mmask64 e = _mm512_cmpeq_epi8_mask(v, _mm512_set1_epi8(92));
    const __mmask64 c = _mm512_cmplt_epu8_mask(v, _mm512_set1_epi8(32));
    return (q | e | c) == 0;
'''
else:
    raise ValueError(w)
s=s[:pos]+('static cf_bool js_plain_block(const char* p) {\n'+body+'}\n\n')+s[pos:]
i=s.index('    while (s->p < s->end) {',s.index('static size_t js_string('))
j=s.index("        if (c == (unsigned char)quote)",i)
s=s[:i]+f'''    while (s->p < s->end) {{
        unsigned char c;
        if (!s->json5 && (size_t)(s->end - s->p) >= {w}u &&
            cap - n > {w}u && js_plain_block(s->p)) {{
            if (dst != NULL) {{
                memcpy(dst + n, s->p, {w}u);
            }}
            s->p += {w}u;
            n += {w}u;
            continue;
        }}
        c = (unsigned char)*s->p;

'''+s[j:]
p.write_text(s)
