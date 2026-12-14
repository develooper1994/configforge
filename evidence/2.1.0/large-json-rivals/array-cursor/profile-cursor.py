import json,random,shlex,subprocess,os
from pathlib import Path
p=Path.cwd()
cc=Path('gcc.path').read_text().strip()
cxx=cc[:-3]+'g++'
commands=json.loads(Path('build/compile_commands.json').read_text())
def flags(end):
    e=next(x for x in commands if x['file'].endswith(end) and 'configforge_serialize.dir' in x['command'])
    return [t for t in shlex.split(e['command']) if t.startswith(('-I','-D'))]
common=['-O3','-DNDEBUG','-march=haswell','-pg']
objects=[]
for kind,file in [('numeric','numeric-shared.c'),('serialize','json-combined.c')]:
    obj='prof-'+kind+'.o'
    opts=flags('/lib/'+kind+'/src/'+('numeric.c' if kind=='numeric' else 'json.c'))
    subprocess.run([cc,*common,'-std=c90','-pedantic',*opts,'-c',file,'-o',obj],check=True)
    objects.append(obj)
subprocess.run([cxx,'-std=c++17',*common,*flags('/lib/numeric/src/numeric.c'),'memory-stage.cpp',*objects,'support.a','-lm','-o','prof-mem'],check=True)
profile_seed=6171783339
r=random.Random(profile_seed)
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
for layout,ws in [('pretty','\r\n  '),('compact','')]:
    f='profile-'+layout+'.json'
    tokens=[f"{r.randrange(-999999,999999)}.{r.randrange(0,99999)}e{r.randrange(-6,6)}" for _ in range(125000)]
    Path(f).write_bytes(('{"v":['+ws+(','+ws).join(tokens)+ws+']}').encode())
    subprocess.run([p/'prof-mem','checked',f,'360'],check=True)
    Path('gmon.out').rename('gmon-'+layout+'.out')
    with open('profile-'+layout+'.txt','w') as stream:
        subprocess.run(['gprof','-b','-p','prof-mem','gmon-'+layout+'.out'],stdout=stream,check=True)
