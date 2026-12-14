import json,shlex,subprocess
from pathlib import Path
cc=Path('gcc.path').read_text().strip();cxx=cc[:-3]+'g++'
entries=json.loads(Path('build/compile_commands.json').read_text())
e=next(z for z in entries if z['file'].endswith('/lib/serialize/src/toml.c') and 'configforge_serialize.dir' in z['command'])
defs=[t for t in shlex.split(e['command']) if t.startswith(('-I','-D'))]
opt=['-O3','-DNDEBUG','-march=haswell']
src=Path('warm-typed.cpp').read_text()
a='const auto ok=cfi_json_check_discard_text(&b,&sink,&err);'
assert src.count(a)==1
Path('warm-toml.cpp').write_text(src.replace(a,'const auto ok=cf_codec_decode(cf_codec_by_name("toml"),&b,&sink,&err);'))
s=Path('E/evolution-lexer/lexer-diff.cpp').read_text()
s=s.replace('const cf_codec* js5=cf_codec_by_name("json5");','const cf_codec* toml=cf_codec_by_name("toml");')
s=s.replace("        bool friendly=!row.empty() && row[0]=='5';\n","")
s=s.replace('row.data()+1,row.size()-1','row.data(),row.size()')
s=s.replace('friendly?cf_codec_decode(js5,&b,&s,&e):cfi_json_check_discard_text(&b,&s,&e)','cf_codec_decode(toml,&b,&s,&e)')
Path('radix-diff.cpp').write_text(s)
for v in ('original','shift','radix'):
    file='src/lib/serialize/src/toml.c' if v=='original' else f'toml-{v}.c'
    obj=f'{v}-toml.o'
    subprocess.run([cc,*opt,'-std=c90','-pedantic','-Werror',*defs,'-c',file,'-o',obj],check=True)
    for main,out in [('warm-toml.cpp',f'{v}-toml'),('radix-diff.cpp',f'{v}-tomldiff')]:
        subprocess.run([cxx,'-std=c++17',*opt,'-DWANT_INT',*defs,main,obj,'support.a','-lm','-o',out],check=True)
