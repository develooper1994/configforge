import json,shlex,subprocess
from pathlib import Path
p=Path.cwd();cc=Path('gcc.path').read_text().strip();cxx=cc[:-3]+'g++'
items=json.loads(Path('build/compile_commands.json').read_text())
def defs(end):
    e=next(z for z in items if z['file'].endswith(end) and 'configforge_serialize.dir' in z['command'])
    return [x for x in shlex.split(e['command']) if x.startswith(('-I','-D'))]
opts=['-O3','-DNDEBUG','-march=haswell']
inputs=[('numeric-shared.c','numeric.o','/lib/numeric/src/numeric.c'),
 ('json-both.c','json-both.o','/lib/serialize/src/json.c'),('json-wide.c','json-wide.o','/lib/serialize/src/json.c'),
 ('src/lib/serialize/src/toml.c','toml-stock.o','/lib/serialize/src/toml.c'),
 ('toml-radix.c','toml-radix.o','/lib/serialize/src/toml.c'),
 ('toml-radixwide.c','toml-radixwide.o','/lib/serialize/src/toml.c')]
for src,obj,profile in inputs:
    subprocess.run([cc,*opts,'-std=c90','-pedantic','-Werror',*defs(profile),'-c',src,'-o',obj],check=True)
for name,j,t in [
 ('ref','both','stock'),('json','wide','stock'),('toml','both','radix'),
 ('combined','wide','radix'),('capacity','wide','radixwide')]:
    subprocess.run([cxx,'-std=c++17',*opts,*defs('/lib/numeric/src/numeric.c'),
                    'mixed-pipeline.cpp',f'json-{j}.o',f'toml-{t}.o','numeric.o','support.a','-lm',
                    '-o',name+'-pipeline'],check=True)
