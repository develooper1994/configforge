"""Build all comparators with the same optimization level."""
import json, pathlib, shlex, subprocess, sys
b,pp,toru,out=map(lambda x:pathlib.Path(x).resolve(),sys.argv[1:])
out.mkdir(exist_ok=True)
e=next(x for x in json.loads((b/'compile_commands.json').read_text())
       if x['file'].endswith('/lib/serialize/src/toml.c') and 'configforge_serialize.dir' in x['command'])
opts=[x for x in shlex.split(e['command']) if x.startswith(('-D','-I'))]
source=str(pathlib.Path(__file__).resolve().with_name('compare.cpp'))
common=['c++','-std=c++17','-O3','-DNDEBUG',source]
variants={
    'configforge':[*opts,str(b/'libconfigforge_serialize.a'),'-lm'],
    'tomlpp':['-DLAB_TOMLPP','-I',str(pp/'include')],
    'toml11':['-DLAB_TOML11','-I',str(toru/'include')],
}
procs=[subprocess.Popen([*common,*a,'-o',str(out/k)]) for k,a in variants.items()]
if any(p.wait()!=0 for p in procs):raise SystemExit('compile failed')
