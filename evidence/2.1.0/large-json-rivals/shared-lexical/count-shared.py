"""Untimed branch counts on the exact first shared-reader held-out input."""
import hashlib,json,random,shlex,subprocess
from pathlib import Path
p=Path.cwd()
cc=Path('gcc.path').read_text().strip()
cxx=cc[:-3]+'g++'
entry=next(x for x in json.loads((p/'build/compile_commands.json').read_text()) if
    x['file'].endswith('/lib/serialize/src/json.c') and 'configforge_serialize.dir' in x['command'])
flags=[x for x in shlex.split(entry['command']) if x.startswith(('-I','-D'))]
s=Path('json-shared.c').read_text()
marker='cf_bool cfi_number_f64_parts('
s=s.replace(marker,'unsigned long parts_full, parts_prefix, parts_fallback;\n'+marker,1)
a='''            cf_value_real(v, d);
            return CF_TRUE;
        }
    }
    return js_number_value(s, start, is_real, v);'''
b='''            if (digits == kept) ++parts_full;
            else ++parts_prefix;
            cf_value_real(v, d);
            return CF_TRUE;
        }
    }
    ++parts_fallback;
    return js_number_value(s, start, is_real, v);'''
assert s.count(a)==1
Path('count-json.c').write_text(s.replace(a,b))
m=Path('memory-stage.cpp').read_text()
m='extern "C" unsigned long parts_full, parts_prefix, parts_fallback;\n'+m
m=m.replace('    return 0;', '    std::fprintf(stderr,"full=%lu prefix=%lu fallback=%lu\\n",parts_full,parts_prefix,parts_fallback);\n    return 0;')
Path('count-mem.cpp').write_text(m)
subprocess.run([cc,'-O3','-march=haswell','-std=c90',*flags,'-c','count-json.c','-o','count-json.o'],check=True)
subprocess.run([cxx,'-O3','-march=haswell','-std=c++17',*flags,'count-mem.cpp','count-json.o','shared.o','support.a','-lm','-o','shared-count'],check=True)
ctx={}
exec(Path('shared-e2e.py').read_text().split('# Untimed differential')[0],ctx)
q=p/'counted.json'
for x in map(json.loads,open('shared-e2e.jsonl')):
    if x.get('stage')!='trial' or x['trial']!=0: continue
    r=random.Random(int(x['seed'],16))
    ts=[ctx['token'](r,x['case']) for _ in range(x['n'])]
    b=('{"quotes":['+','.join(ts)+']}').encode()
    assert hashlib.sha256(b).hexdigest()==x['sha256']
    q.write_bytes(b)
    ans=subprocess.run(['./shared-count','checked',q,'1'],check=True,capture_output=True,text=True)
    print(x['case'],x['n'],ans.stderr.strip())
