"""Untimed candidate branch counts on the exact first fresh trial of each shape."""
import hashlib,json,random,shlex,subprocess
from pathlib import Path
p=Path.cwd()
cc=Path('gcc.path').read_text().strip()
cxx=cc[:-3]+'g++'
entries=json.loads((p/'build/compile_commands.json').read_text())
opts=[t for t in shlex.split(next(x for x in entries if x['file'].endswith('/lib/serialize/src/json.c') and 'configforge_serialize.dir' in x['command'])['command']) if t.startswith(('-I','-D'))]
mem=Path('memory-stage.cpp').read_text()
anchor='  return 0;'
assert anchor in mem
mem='extern "C" unsigned long fusion_try, fusion_hit;\n'+mem.replace(anchor,'  std::fprintf(stderr,"attempts=%lu exact=%lu\\n",fusion_try,fusion_hit);\n'+anchor,1)
Path('instrumented-memory.cpp').write_text(mem)
for variant in ('fused','fused-cooldown'):
    s=Path('json-'+variant+'.c').read_text()
    anchor='cf_bool cfi_json_short_real(const char* s, size_t n, size_t* used, double* out);'
    assert s.count(anchor)==1
    s=s.replace(anchor,'unsigned long fusion_try, fusion_hit;\n'+anchor,1)
    anchor='if (cfi_json_short_real(start, (size_t)(s->end-start), &used, &value)) {'
    assert s.count(anchor)==1
    s=s.replace(anchor,'++fusion_try;\n        '+anchor+'\n            ++fusion_hit;',1)
    cf=Path(variant+'-count.c');cf.write_text(s)
    co=str(cf.with_suffix('.o'))
    subprocess.run([cc,'-std=c90','-O3','-march=haswell',*opts,'-c',str(cf),'-o',co],check=True)
    subprocess.run([cxx,'-std=c++17','-O3','-march=haswell',*opts,'instrumented-memory.cpp',variant+'.o',co,'support.a','-lm','-o',variant+'-count'],check=True)
sc={}
start=Path('pair-e2e.py').read_text().split('# Untimed differential')[0]
exec(start,sc)
f=p/'counted.json'
for row in map(json.loads,open('cooldown-e2e.jsonl')):
    if row.get('stage')!='trial' or row['trial']!=0:continue
    r=random.Random(int(row['seed'],16))
    ss=[sc['token'](r,row['case']) for _ in range(row['n'])]
    b=('{"quotes":['+','.join(ss)+']}').encode()
    assert hashlib.sha256(b).hexdigest()==row['sha256']
    f.write_bytes(b)
    for variant in ('fused','fused-cooldown'):
        k=subprocess.run(['./'+variant+'-count','checked',f,'1'],capture_output=True,text=True,check=True)
        print(row['case'],row['n'],variant,k.stderr.strip())
