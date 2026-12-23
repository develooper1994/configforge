import json, shlex,subprocess,os
from pathlib import Path
p=Path.cwd()
b=p/'build'
cc=Path('gcc.path').read_text().strip()
cxx=cc[:-3]+'g++'
items=json.loads((b/'compile_commands.json').read_text())
def flags(end):
    e=next(x for x in items if x['file'].endswith(end) and 'configforge_serialize.dir' in x['command'])
    return [t for t in shlex.split(e['command']) if t.startswith(('-I','-D'))]
opts=flags('/lib/numeric/src/numeric.c')
common=['-O3','-DNDEBUG','-march=haswell']
linkpath=b/'tools/codec'
link=shlex.split((linkpath/'CMakeFiles/configforge_codec.dir/link.txt').read_text())
link=[x for x in link if not x.startswith('-Wl,--dependency-file=')]
cobjs=[]
for name in ('hybrid','adaptive','pair-arithmetic','pair-lut','swar4','fused'):
    objs=[str(p/(name+'.o'))]
    subprocess.run([cc,*common,'-std=c90','-pedantic','-Werror',*opts,'-c','numeric-'+name+'.c','-o',objs[0]],check=True)
    if name=='fused':
        objs.append(str(p/'fused-json.o'))
        subprocess.run([cc,*common,'-std=c90','-pedantic','-Werror',*flags('/lib/serialize/src/json.c'),'-c','json-fused.c','-o',objs[-1]],check=True)
    else:
        subprocess.run([cxx,'-std=c++17',*common,'-DCF',*opts,'speed.cpp',*objs,'support.a','-lm','-o',name+'-micro'],check=True)
    subprocess.run([cxx,'-std=c++17',*common,*opts,'memory-stage.cpp',*objs,'support.a','-lm','-o',name+'-mem'],check=True)
    linkargs=link[:]
    linkargs[linkargs.index('-o')+1]=str(p/(name+'-codec'))
    lib=next(i for i,x in enumerate(linkargs) if x.endswith('libconfigforge_serialize.a'))
    subprocess.run(linkargs[:lib]+objs+linkargs[lib:],cwd=linkpath,check=True)
subprocess.run([cc,'-O2','measure.c','-o','measure'],check=True)
