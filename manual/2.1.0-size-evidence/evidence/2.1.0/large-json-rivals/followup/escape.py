from pathlib import Path
p = Path('src/lib/serialize/src/json.c')
s = p.read_text()
start = '''    cf_text_esc_decode(s->json5 ? &js5_family : &js_family, s->p, s->end, &r);'''
fast = r'''    /* Strict JSON: a measure-only simple escape contributes one byte.
       Leave all Unicode/invalid escapes to the ordinary decoder. */
    if (dst == NULL && !s->json5 && s->p < s->end) {
        switch (*s->p) {
        case '"':
        case '\\':
        case '/':
        case 'b':
        case 'f':
        case 'n':
        case 'r':
        case 't':
            ++s->p;
            if (1 >= cap - *n) {
                return js_too_long(s);
            }
            ++*n;
            return CF_TRUE;
        default:
            break;
        }
    }
'''
assert s.count(start) == 1
p.write_text(s.replace(start, fast+start))
