import json,pathlib,shlex,subprocess,sys
b=pathlib.Path(sys.argv[1]).resolve()
e=next(x for x in json.loads((b/'compile_commands.json').read_text()) if x['file'].endswith('/lib/serialize/src/tlv.c') and 'configforge_serialize.dir' in x['command'])
opts=[x for x in shlex.split(e['command']) if x.startswith(('-D','-I'))]
src,out=sys.argv[2:4]
tool=['cc','-std=c99'] if src.endswith('.c') else ['c++','-std=c++17']
subprocess.run([*tool,'-O3','-DNDEBUG',*opts,src,str(b/'libconfigforge_serialize.a'),'-lm',*sys.argv[4:],'-o',out],check=True)
