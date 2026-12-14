from pathlib import Path
import json,shlex,subprocess
cc=Path('gcc.path').read_text().strip();cxx=cc[:-3]+'g++'
e=next(z for z in json.loads(Path('build/compile_commands.json').read_text()) if z['file'].endswith('/lib/numeric/src/numeric.c') and 'configforge_serialize.dir' in z['command'])
opts=[t for t in shlex.split(e['command']) if t.startswith(('-I','-D'))]
subprocess.run([cxx,'-std=c++17','-O3','-DNDEBUG','-march=haswell',*opts,
 'mixed-pipeline.cpp','json-both.o','toml-radixwide.o','numeric.o','support.a','-lm','-o','safecap-pipeline'],check=True)
