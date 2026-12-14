"""Link the same pilot to three ConfigForge libraries and rapidyaml."""
import json,pathlib,shlex,subprocess,sys
root=pathlib.Path(sys.argv[1]).resolve()
here=pathlib.Path(__file__).resolve().parent
out=root/'bin';out.mkdir(exist_ok=True)
common=['c++','-std=c++17','-O3','-DNDEBUG',str(here/'pilot.cpp')]
for ident,build,pkg,lib in (('builtin','cfb','',''),('libyaml','cfly','ly-install','libyaml.so'),('libfyaml','cffy','fy-install','libfyaml.so')):
    d=root/build
    entry=next(x for x in json.loads((d/'compile_commands.json').read_text())
                 if x['file'].endswith('/lib/serialize/src/json.c') and 'configforge_serialize.dir' in x['command'])
    opts=[x for x in shlex.split(entry['command']) if x.startswith(('-D','-I'))]
    link=[]
    if pkg:
        ld=root/pkg/'lib';link=[str(ld/lib),'-Wl,-rpath,'+str(ld)]
    subprocess.run([*common,*opts,str(d/'libconfigforge_serialize.a'),*link,'-lm','-o',str(out/ident)],check=True)
subprocess.run([*common,'-DRY_PILOT','-I',str(root),'-o',str(out/'rapidyaml')],check=True)
