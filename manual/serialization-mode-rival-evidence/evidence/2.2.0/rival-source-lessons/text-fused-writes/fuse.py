from pathlib import Path
import sys
for fmt in ('ini','toml'):
 p=Path(sys.argv[1])/f'lib/serialize/src/{fmt}.c'
 s=p.read_text()
 at=s.index('static cf_bool ini_enc_scalar(' if fmt=='ini' else '/* What comes before a value.')
 helper=f'''static void {fmt}_name_eq(cf_sink* out, const char* name, size_t n, cf_bool compact) {{
    const char* eq = compact ? "=" : " = ";
    size_t m = compact ? 1u : 3u;
    if (out->buf != NULL && out->len < out->cap) {{
        size_t left = out->cap - out->len;
        if (n < left && m < left - n) {{
            char* dst = out->buf + out->len;
            if (n != 0) {{
                memcpy(dst, name, n);
            }}
            memcpy(dst + n, eq, m);
            out->len += n + m;
            return;
        }}
    }}
    cf_sink_write(out, name, n);
    cf_sink_puts(out, eq);
}}

'''
 s=s[:at]+helper+s[at:]
 if fmt=='ini':
  old='''        cf_sink_puts(e->out, "[]");
    } else if (name != NULL) {
        cf_sink_write(e->out, name, n);
    }
    cf_sink_puts(e->out, ini_compact(e) ? "=" : " = ");'''
  new='''        cf_sink_puts(e->out, "[]");
        cf_sink_puts(e->out, ini_compact(e) ? "=" : " = ");
    } else if (name != NULL) {
        ini_name_eq(e->out, name, n, ini_compact(e));
    } else {
        cf_sink_puts(e->out, ini_compact(e) ? "=" : " = ");
    }'''
  assert old in s
  s=s.replace(old,new,1)
 else:
  for old,new in [('''            cf_sink_write(e->out, name, n);
            cf_sink_puts(e->out, toml_compact(e) ? "=" : " = ");''','''            toml_name_eq(e->out, name, n, toml_compact(e));'''),
  ('''    if (name != NULL) {
        cf_sink_write(e->out, name, n);
    }
    cf_sink_puts(e->out, toml_compact(e) ? "=" : " = ");''','''    if (name != NULL) {
        toml_name_eq(e->out, name, n, toml_compact(e));
    } else {
        cf_sink_puts(e->out, toml_compact(e) ? "=" : " = ");
    }''')]:
   assert old in s
   s=s.replace(old,new,1)
 p.write_text(s)
