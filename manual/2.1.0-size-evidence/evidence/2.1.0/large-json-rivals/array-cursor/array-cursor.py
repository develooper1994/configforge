"""Scratch strict array cursor from tested combined baseline. No token tape."""
from pathlib import Path
p=Path('json-combined.c').read_text()
start=p.index('static cf_bool js_array(js_scan* s,')
end=p.index('/* A string value:',start)
part=p[start:end]
a=part.index('    for (;;) {')
b=part.index('    --s->depth;',a)
legacy=part[a:b]
def strict_query():
    # Use the already-tested strict space body, with no per-token dialect test.
    start=p.index('        const char* p = s->p;',p.index('static cf_bool js_space'))
    end=p.index('        return CF_TRUE;',start)
    return '\n'.join(x[4:] for x in p[start:end].splitlines())
helper='''/* Normalize strict array trivia before inspecting one structural byte.
   No lookahead across a value or callback; s->p remains the only cursor. */
static void js_strict_array_space(js_scan* s) {
'''+strict_query()+'''
}

static cf_bool js_strict_array_body(js_scan* s) {
    js_strict_array_space(s);
    if (s->p >= s->end) {
        return js_fail(s, s->p, CF_REASON_TRUNCATED, "array is not closed");
    }
    if (*s->p == ']') {
        ++s->p;
        return CF_TRUE;
    }
    for (;;) {
        if (!js_value_ready(s, NULL, 0)) {
            return CF_FALSE;
        }
        js_strict_array_space(s);
        if (s->p >= s->end) {
            return js_fail(s, s->p, CF_REASON_TRUNCATED, "array is not closed");
        }
        if (*s->p == ']') {
            ++s->p;
            return CF_TRUE;
        }
        if (*s->p != ',') {
            return js_fail(s, s->p, CF_REASON_SYNTAX, "expected ',' or ']'");
        }
        ++s->p;
        js_strict_array_space(s);
        if (s->p >= s->end) {
            return js_fail(s, s->p, CF_REASON_TRUNCATED, "array is not closed");
        }
        if (*s->p == ']') {
            return js_fail(s, s->p, CF_REASON_SYNTAX, "trailing comma");
        }
    }
}

'''
part=part[:a]+'''    if (!s->json5) {
        if (!js_strict_array_body(s)) {
            return CF_FALSE;
        }
    } else {
'''+''.join('    '+l+'\n' for l in legacy.splitlines())+'''    }
'''+part[b:]
Path('json-cursor.c').write_text(p[:start]+helper+part+p[end:])
