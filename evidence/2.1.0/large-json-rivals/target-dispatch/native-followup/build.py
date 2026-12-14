import json, shlex, subprocess
from pathlib import Path
d=Path.cwd().parent
b=d/'test-x86_64-portable-auto-OFF'
for v,target in [('portable','portable-auto-OFF'),('automatic','auto-auto-ON'),('fixed32','word32-little-OFF')]:
    lib=d/f'test-x86_64-{target}'
    include=[f'-I{lib}/generated']+[f'-I{x}' for x in (d/'src/lib').glob('*/include')]
    subprocess.run(['gcc','-O2','-std=c99','-Wall','-Wextra','-Werror',*include,'bench.c',str(lib/'libconfigforge_serialize.a'),'-o',v],check=True)
r=next(o for o in json.loads((b/'compile_commands.json').read_text()) if o['file'].endswith('/toml.c') and 'configforge_serialize.dir' in o['command'])
f=shlex.split(r['command'])
f[f.index('-o')+1]=str(Path.cwd()/'stock.o')
f[f.index('-c')+1]=str(d/'clean/lib/serialize/src/toml.c')
subprocess.run(f,cwd=r['directory'],check=True)
include=[f'-I{b}/generated']+[f'-I{x}' for x in (d/'src/lib').glob('*/include')]
subprocess.run(['gcc','-O2','-std=c99','-Wall','-Wextra','-Werror',*include,'bench.c','stock.o',str(b/'libconfigforge_serialize.a'),'-o','stock'],check=True)
