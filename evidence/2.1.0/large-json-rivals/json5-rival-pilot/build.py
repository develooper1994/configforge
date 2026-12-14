import json,shlex,subprocess,sys
b=sys.argv[1]
cmd=next(a['command'] for a in json.load(open(b+'/compile_commands.json')) if a['file'].endswith('/serialize/src/json.c') and 'configforge_serialize.dir' in a['command'])
opts=[t for t in shlex.split(cmd) if t.startswith(('-D','-I'))]
for n,flags in [('cf',opts+[b+'/libconfigforge_serialize.a','-lm']),('cpp',['-DNATIVE','-I','native/src'])]:
 subprocess.run(['c++','-std=c++17','-O3','-DNDEBUG','pilot.cpp',*flags,'-o',n],check=True)
