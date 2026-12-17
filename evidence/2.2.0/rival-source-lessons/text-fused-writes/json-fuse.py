from pathlib import Path
d=Path('jsonfused')/'lib/serialize/src'
p=d/'blob.c';s=p.read_text()
start=s.index('void cf_sink_json_string(')
end=s.index('\nvoid cf_sink_json_value',start)
f=s[start:end]
f=f.replace('void cf_sink_json_string(cf_sink* out, const char* p, size_t n) {','static void json_string_content(cf_sink* out, const char* p, size_t n) {')
f=f.replace('    cf_sink_putc(out, \'"\');\n}', '}')
f+='''
void cf_sink_json_string(cf_sink* out, const char* p, size_t n) {
    json_string_content(out, p, n);
    cf_sink_putc(out, '"');
}

void cf_json_name_probe(cf_sink* out, const char* p, size_t n, cf_bool compact);
void cf_json_name_probe(cf_sink* out, const char* p, size_t n, cf_bool compact) {
    json_string_content(out, p, n);
    cf_sink_write(out, compact ? "\\\"" ":" : "\\\"" ": ", compact ? 2u : 3u);
}
'''
p.write_text(s[:start]+f+s[end:])
p=d/'json.c';s=p.read_text()
start=s.index('static void js_name(')
s=s[:start]+'''void cf_json_name_probe(cf_sink* out, const char* p, size_t n, cf_bool compact);
'''+s[start:]
a='''        cf_sink_json_string(e->out, name, n);
        cf_sink_puts(e->out, ((e->head.flags & CF_ENCODE_COMPACT) != 0u) ? ":" : ": ");'''
b='''        cf_json_name_probe(e->out, name, n,
                           (e->head.flags & CF_ENCODE_COMPACT) != 0u ? CF_TRUE : CF_FALSE);'''
assert a in s
p.write_text(s.replace(a,b,1))
