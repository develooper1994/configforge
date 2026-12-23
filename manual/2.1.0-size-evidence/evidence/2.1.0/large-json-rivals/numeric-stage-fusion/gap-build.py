import json,shlex,subprocess,sys
from pathlib import Path
p=Path.cwd()
cc=Path('gcc.path').read_text().strip()
cxx=cc[:-3]+'g++'
items=json.loads(Path('build/compile_commands.json').read_text())
def flags(end):
    e=next(x for x in items if x['file'].endswith(end) and 'configforge_serialize.dir' in x['command'])
    return [t for t in shlex.split(e['command']) if t.startswith(('-I','-D'))]
common=['-O3','-g','-DNDEBUG','-march=haswell']
variants=tuple(sys.argv[1:]) or ('shared','cursor','yy')
decl='extern "C" void stage_start(void);\nextern "C" void stage_end(void);\n'
for kind,source in [('cf','E/pair-fusion/memory-stage.cpp'),('yy','E/shared-lexical/typed-rival.cpp')]:
    s=Path(source).read_text()
    marker='    const auto start=' if kind=='cf' else '    auto begin='
    stop='    const auto stop=' if kind=='cf' else '    auto end='
    Path('profile-'+kind+'.cpp').write_text(decl+s.replace(marker,'    stage_start();\n'+marker).replace(stop,stop).replace(
       '    if(n)std::printf(' if kind=='cf' else '    if(loops)std::printf(',
       '    stage_end();\n'+('    if(n)std::printf(' if kind=='cf' else '    if(loops)std::printf('),1))
subprocess.run([cc,'-O2','-g','-c','stage-sample.c','-o','stage-sample.o'],check=True)
if any(v!='yy' for v in variants):
    subprocess.run([cc,*common,'-std=c90','-pedantic','-Werror',*flags('/lib/numeric/src/numeric.c'),'-c','numeric-shared.c','-o','numeric.o'],check=True)
for v in variants:
    src='profile-cf.cpp'
    if v=='yy':
        src='profile-yy.cpp'
        subprocess.run([cc,*common,'-I','rival','-c','rival/yyjson.c','-o','yyjson.o'],check=True)
        pre=['-DYY','-I','rival']
        link=['yyjson.o']
    else:
        subprocess.run([cc,*common,'-std=c90','-pedantic','-Werror',*flags('/lib/serialize/src/json.c'),'-c',f'json-{v}.c','-o',f'json-{v}.o'],check=True)
        pre=flags('/lib/numeric/src/numeric.c')
        link=[f'json-{v}.o','numeric.o','support.a','-lm']
    subprocess.run([cxx,'-std=c++17',*common,'-no-pie',*pre,src,'stage-sample.o',*link,'-o',v+'-mem'],check=True)
