import json,shlex,subprocess
from pathlib import Path
cc=Path('gcc.path').read_text().strip(); cxx=cc[:-3]+'g++'
items=json.loads(Path('build/compile_commands.json').read_text())
def flags(target):
    e=next(t for t in items if t['file'].endswith(target) and 'configforge_serialize.dir' in t['command'])
    return [x for x in shlex.split(e['command']) if x.startswith(('-I','-D'))]
opts=['-O3','-DNDEBUG','-march=haswell']
base=flags('/lib/numeric/src/numeric.c')
subprocess.run([cc,*opts,'-std=c90','-pedantic','-Werror',*base,'-c','numeric-shared.c','-o','shared.o'],check=True)
for v in ('both','early9','early19','yy'):
    extra=[]
    if v=='yy':
        subprocess.run([cc,*opts,'-I','rival','-c','rival/yyjson.c','-o','yyjson.o'],check=True)
        extra=['-DRIVAL','-I','rival']
        objs=['yyjson.o']
    else:
        subprocess.run([cc,*opts,'-std=c90','-pedantic','-Werror',*flags('/lib/serialize/src/json.c'),
            '-c',f'json-{v}.c','-o',f'{v}-json.o'],check=True)
        extra=base
        objs=[f'{v}-json.o','shared.o','support.a','-lm']
    for k in ('int','real'):
        defs=['-DWANT_INT'] if k=='int' else []
        subprocess.run([cxx,'-std=c++17',*opts,*extra,*defs,'warm-typed.cpp',*objs,'-o',f'{v}-{k}'],check=True)
