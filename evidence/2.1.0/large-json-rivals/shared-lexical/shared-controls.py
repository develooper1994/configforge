"""Two untimed controls for the chosen portable shared-reader formula."""
import json, shlex, subprocess
from pathlib import Path
p=Path.cwd()
cc=Path('gcc.path').read_text().strip()
cxx=cc[:-3]+'g++'
entries=json.loads((p/'build/compile_commands.json').read_text())
def flags(tail):
    ent=next(e for e in entries if e['file'].endswith(tail) and 'configforge_serialize.dir' in e['command'])
    return [a for a in shlex.split(ent['command']) if a.startswith(('-I','-D'))]
opts=flags('/lib/numeric/src/numeric.c')
for k,flags2,ldflags in [
('no128',['-U__SIZEOF_INT128__'],[]),
('ubsan',['-fsanitize=undefined','-fno-sanitize-recover=all'],['-fsanitize=undefined','-fno-sanitize-recover=all'])]:
    objs=[f'{k}-numeric.o',f'{k}-json.o']
    subprocess.run([cc,'-O2','-std=c90',*opts,*flags2,'-c','numeric-shared.c','-o',objs[0]],check=True)
    subprocess.run([cc,'-O2','-std=c90',*flags('/lib/serialize/src/json.c'),*flags2,'-c','json-shared.c','-o',objs[1]],check=True)
    subprocess.run([cxx,'-O2','-std=c++17',*opts,'json-diff.cpp',*objs,'support.a',*ldflags,'-lm','-o',k+'-jsondiff'],check=True)

s=Path('shared-diff.py').read_text()
s=s[s.index('seed=918320619'):]
s=s.replace("for v in variants:","for v in ('hybrid','shared','no128','ubsan'):")
s=s.replace("assert results[0]==results[1]==results[2]","assert all(x==results[0] for x in results)")
s="import hashlib,json,random,subprocess\n"+s
variants=('hybrid','shared','no128','ubsan')
exec(compile(s,'shared-controls-receipts','exec'))
