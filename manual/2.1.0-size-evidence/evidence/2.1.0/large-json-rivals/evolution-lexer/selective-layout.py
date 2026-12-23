from pathlib import Path
s=Path('json-combined.c').read_text()
m='    cf_text_track      tr;'
assert s.count(m)==1
s=s.replace(m,m+'\n    cf_bool            fast_layout;',1)
a='''static const cf_text_syntax js5_syntax ='''
assert s.count(a)==1
s=s.replace(a,'''static const cf_text_syntax js_syntax  = {CF_BLANK_INI, CF_NL_LF, 0};
'''+a,1)
a='''    if (!s->json5) {
        const char* p = s->p;
        while'''
assert s.count(a)==1
s=s.replace(a,a.replace('!s->json5','s->fast_layout'),1)
a='''    if (cf_text_skip(&js5_syntax, &s->tr, &s->p, s->end, &bad) == CF_SKIP_UNCLOSED) {'''
assert s.count(a)==1
s=s.replace(a,'''    if (cf_text_skip(s->json5 ? &js5_syntax : &js_syntax, &s->tr, &s->p, s->end,
                     &bad) == CF_SKIP_UNCLOSED) {''')
a='''        if (!js_value_ready(s, NULL, 0)) {'''
assert s.count(a)==1
s=s.replace(a,'''        if (s->fast_layout ? !js_value_ready(s, NULL, 0) : !js_value(s, NULL, 0)) {''')
a='''    s.json5 = json5;'''
assert s.count(a)==1
s=s.replace(a,a+'\n    s.fast_layout = CF_FALSE;',1)
a='''    if (!js_object(&s, NULL, 0) || !js_space(&s)) {'''
assert s.count(a)==1
h=r'''    /* Input-layout hint only. The fallback and fast path have the
       same strict trivia grammar and scalar event contract. */
    if (!json5 && (size_t)(s.end - s.p) >= 4096u &&
        (s.p[1] == ' ' || s.p[1] == '\t' || s.p[1] == '\r' || s.p[1] == '\n') &&
        (s.p[2] == ' ' || s.p[2] == '\t' || s.p[2] == '\r' || s.p[2] == '\n')) {
        s.fast_layout = CF_TRUE;
    }
'''
s=s.replace(a,h+a)
Path('json-selective.c').write_text(s)
