from pathlib import Path
p=Path('src/lib/serialize/src/json.c')
s=p.read_text()
old='''    /* Measuring counted the lines a continuation holds: count again. */
    s->p             = start;
    s->tr.line       = at->line;
    s->tr.line_start = start - (at->col - 1u);
    if (js_string(s, text, n + 1) == (size_t)-1) {
        return CF_FALSE;
    }'''
new='''    /* Strict JSON escapes always shorten the wire representation.
       A validated strict string of unchanged length needs no replay;
       the sink still receives the same writable, terminated storage. */
    if (!s->json5 && s->p - start >= 2 && n == (size_t)(s->p - start - 2)) {
        memcpy(text, start + 1, n);
        text[n] = '\\0';
    } else {
        /* Measuring counted the lines a continuation holds: count again. */
        s->p             = start;
        s->tr.line       = at->line;
        s->tr.line_start = start - (at->col - 1u);
        if (js_string(s, text, n + 1) == (size_t)-1) {
            return CF_FALSE;
        }
    }'''
assert s.count(old)==1
p.write_text(s.replace(old,new))
