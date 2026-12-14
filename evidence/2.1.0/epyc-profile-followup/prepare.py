from pathlib import Path
import sys
v=sys.argv[1]
j=Path('src/lib/serialize/src/json.c')
s=Path('combined-json.c').read_text(); a=Path('ref-space.c').read_text()
sp=Path('src/lib/text/src/space.c')
if v=='shared':
    marker='''        size_t      n = cf_text_break(sy->rule, p, end);
        const char* next;

        if (n != 0) {'''
    new='''        const unsigned char c = (unsigned char)*p;
        size_t n;
        const char* next;

        if (c > 0x20u && c < 0x80u && c != '/' && c != '#') {
            break; /* All syntax-specific whitespace/comment starters are excluded. */
        }
        n = cf_text_break(sy->rule, p, end);
        if (n != 0) {'''
    assert a.count(marker)==1
    a=a.replace(marker,new)
elif v in {'scalar','vector'}:
    marker='''    if (cf_text_skip(sy, &s->tr, &s->p, s->end, &bad) == CF_SKIP_UNCLOSED)'''
    new='''    if (!s->json5) {
        const char* p = s->p;
        if (p == s->end || (unsigned char)*p > 0x20u) {
            return CF_TRUE;
        }
        while (p < s->end) {
            const unsigned char c = (unsigned char)*p;
VECTOR
            if (c == ' ' || c == '\\t' || c == '\\r') {
                ++p;
            } else if (c == '\\n') {
                ++p;
                cf_text_track_line(&s->tr, p);
            } else {
                break;
            }
        }
        s->p = p;
        return CF_TRUE;
    }

    if (cf_text_skip(sy, &s->tr, &s->p, s->end, &bad) == CF_SKIP_UNCLOSED)'''
    vector='''
            if (c == ' ' && (size_t)(s->end - p) >= 32u &&
                p[1] == ' ' && p[2] == ' ' && p[3] == ' ') {
                const __m256i bytes = _mm256_loadu_si256((const __m256i_u*)p);
                const __m256i ws = _mm256_cmpeq_epi8(bytes, _mm256_set1_epi8(' '));
                if ((unsigned)_mm256_movemask_epi8(ws) == 0xffffffffu) {
                    p += 32;
                    continue;
                }
            }'''
    assert s.count(marker)==1
    s=s.replace(marker,new.replace('VECTOR',vector if v=='vector' else ''))
else:
    raise ValueError(v)
j.write_text(s)
sp.write_text(a)
