import json,shlex,subprocess
from pathlib import Path
e=next(x for x in json.loads(Path('build/compile_commands.json').read_text()) if x['file'].endswith('/lib/numeric/src/numeric.c') and 'configforge_serialize.dir' in x['command'])
cmd=shlex.split(e['command'])
flags=[t for t in cmd if t.startswith(('-I','-D'))]
base=['g++','-std=c++17','-O3','-DNDEBUG','-march=haswell','-DCF',*flags,'speed.cpp']
for t,a in (('lazy','lazy-numeric.a'),('wide','wide-fixed.a'),('prefix','prefix.a'),('digits','digits.a')):
    subprocess.run([*base,a,'-lm','-o',t+'-micro'],check=True)
for t,extra in [('ubsan',['-fsanitize=undefined','-fno-sanitize-recover=all']),('portable',['-U__SIZEOF_INT128__'])]:
    obj=str(Path(t+'.o').resolve())
    argv=cmd[:]
    argv[argv.index('-o')+1]=obj
    argv[1:1]=extra
    subprocess.run(argv,cwd=e['directory'],check=True)
    subprocess.run([*base,obj,'digits.a',*extra,'-lm','-o',t+'-micro'],check=True)
