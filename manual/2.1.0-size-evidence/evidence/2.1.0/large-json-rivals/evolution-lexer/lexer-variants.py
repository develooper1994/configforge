"""Generate independent strict JSON dispatch/space pilots from shared-lexical champ."""
from pathlib import Path
base=Path('json-shared.c').read_text()
decl='static cf_bool js_value(js_scan* s, const char* name, size_t nlen);'
assert base.count(decl)==1
ready=base.replace(decl,decl+'\nstatic cf_bool js_value_ready(js_scan* s, const char* name, size_t nlen);',1)
i=ready.index('static cf_bool js_array(js_scan* s,')
j=ready.index('/* A string value:',i)
a,b,c=ready[:i],ready[i:j],ready[j:]
assert b.count('js_value(s, NULL, 0)')==1
ready=a+b.replace('js_value(s, NULL, 0)','js_value_ready(s, NULL, 0)')+c
old='''static cf_bool js_value(js_scan* s, const char* name, size_t nlen) {
    cf_value    v;
    cf_loc      at;
    const char* start;
    cf_bool     textual = CF_FALSE;

    if (!js_space(s)) {
        return CF_FALSE;
    }
'''
new='''static cf_bool js_value(js_scan* s, const char* name, size_t nlen) {
    if (!js_space(s)) {
        return CF_FALSE;
    }
    return js_value_ready(s, name, nlen);
}

/* js_between already consumes trivia before array values. */
static cf_bool js_value_ready(js_scan* s, const char* name, size_t nlen) {
    cf_value    v;
    cf_loc      at;
    const char* start;
    cf_bool     textual = CF_FALSE;

'''
assert ready.count(old)==1
ready=ready.replace(old,new)
def strict_space(s):
    old=r'''    const char*           bad;
    const cf_text_syntax* sy = s->json5 ? &js5_syntax : &js_syntax;

    if (cf_text_skip(sy, &s->tr, &s->p, s->end, &bad) == CF_SKIP_UNCLOSED) {'''
    new=r'''    const char* bad;

    if (!s->json5) {
        const char* p = s->p;
        while (p < s->end) {
            int ch = (unsigned char)*p;
            if (ch == '\n') {
                ++p;
                s->tr.line_start = p;
                ++s->tr.line;
            } else if (ch == ' ' || ch == '\t' || ch == '\r') {
                ++p;
            } else {
                break;
            }
        }
        s->p = p;
        return CF_TRUE;
    }
    if (cf_text_skip(&js5_syntax, &s->tr, &s->p, s->end, &bad) == CF_SKIP_UNCLOSED) {'''
    syntax='static const cf_text_syntax js_syntax  = {CF_BLANK_INI, CF_NL_LF, 0};\n'
    assert s.count(old)==1 and s.count(syntax)==1
    return s.replace(old,new).replace(syntax,'')
for n,s in [('ready',ready),('strictspace',strict_space(base)),('combined',strict_space(ready))]:
    Path(f'json-{n}.c').write_text(s)
s=strict_space(ready)
loc='out->col  = cf_text_track_col(&s->tr, at);'
assert s.count(loc)==1
Path('json-localcolumn.c').write_text(s.replace(loc,'out->col  = (unsigned int)(at - s->tr.line_start) + 1u;'))
