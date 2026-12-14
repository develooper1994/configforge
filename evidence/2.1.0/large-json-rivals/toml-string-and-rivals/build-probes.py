"""Apply the narrow scalar patch and compose a bounded SWAR probe."""
import json,pathlib,shlex,shutil,subprocess,sys
b,out=map(lambda x:pathlib.Path(x).resolve(),sys.argv[1:3])
here=pathlib.Path(__file__).resolve().parent
out.mkdir(exist_ok=True)
e=next(x for x in json.loads((b/'compile_commands.json').read_text())
       if x['file'].endswith('/lib/serialize/src/toml.c') and 'configforge_serialize.dir' in x['command'])
copy=out/'toml-copy.c'
subprocess.run(['patch','-s','-o',copy,e['file'],here/'scalar-copy.patch'],check=True)
subprocess.run([sys.executable,here/'make-word.py',copy,out/'toml-word.c'],check=True)
args=shlex.split(e['command'])
opts=[x for x in args if x.startswith(('-D','-I'))]
link=sys.argv[3:]
base=['c++','-std=c++17','-O3','-DNDEBUG',*opts,*link,here/'compare.cpp']
archive=[b/'libconfigforge_serialize.a','-lm']
subprocess.run([*base,*archive,'-o',out/'configforge'],check=True)
for n in ('copy','word'):
    vdir=out/n
    vdir.mkdir(exist_ok=True)
    o=vdir/'toml.c.o'
    cmd=args.copy()
    cmd[cmd.index('-o')+1]=str(o)
    cmd[cmd.index('-c')+1]=str(out/f'toml-{n}.c')
    subprocess.run(cmd,cwd=e['directory'],check=True)
    lib=vdir/'libconfigforge_serialize.a'
    shutil.copyfile(archive[0],lib)
    subprocess.run(['ar','r',lib,o],check=True)
    assert subprocess.check_output(['ar','t',lib])==subprocess.check_output(['ar','t',archive[0]])
    subprocess.run([*base,lib,'-lm','-o',out/f'cf_{n}'],check=True)
