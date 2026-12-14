import json,shlex,subprocess,os
from pathlib import Path
e=next(x for x in json.loads(Path('build/compile_commands.json').read_text()) if x['file'].endswith('/lib/numeric/src/numeric.c') and 'configforge_serialize.dir' in x['command'])
cmd=shlex.split(e['command'])
opts=[t for t in cmd if t.startswith(('-I','-D'))]
common=['-O3','-DNDEBUG','-march=haswell']
paths={'lazy':'numeric-lazy.c','wide':'numeric-wide-fixed.c','prefix':'numeric-prefix.c',
       'digits':'numeric-digits.c','adaptive':'numeric-adaptive.c','hybrid':'numeric-hybrid.c'}
for n,s in paths.items():
    obj=n+'-matched.o'
    subprocess.run([os.environ['NUM_CC'],*common,'-std=c90',*opts,'-c',s,'-o',obj],check=True)
    subprocess.run([os.environ['NUM_CXX'],'-std=c++17',*common,'-DCF',*opts,'speed.cpp',obj,'support.a','-lm','-o',n+'-micro'],check=True)
