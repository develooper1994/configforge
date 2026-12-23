from pathlib import Path
import hashlib,json,os,random,shlex,subprocess
e=next(x for x in json.loads(Path('build/compile_commands.json').read_text()) if x['file'].endswith('/lib/numeric/src/numeric.c') and 'configforge_serialize.dir' in x['command'])
opts=[t for t in shlex.split(e['command']) if t.startswith(('-I','-D'))]
s=Path('numeric-hybrid.c').read_text()
anchor='/* Fixed ASCII-byte classification.'
s=s.replace(anchor,'unsigned long route_short, route_words;\n'+anchor,1)
s=s.replace('k += 8u;','k += 8u; ++route_words;',1)
s=s.replace('if (len <= 18u && cf_short_exact(s, len, out)) {','if (len <= 18u && cf_short_exact(s, len, out)) {\n        ++route_short;',1)
Path('adaptive-counts.c').write_text(s)
wrapper=Path('speed.cpp').read_text()
wrapper='extern "C" unsigned long route_short, route_words;\n'+wrapper
wrapper=wrapper.replace('  return 0;\n}', '  std::fprintf(stderr,"short=%lu word_blocks=%lu\\n",route_short,route_words);\n  return 0;\n}')
Path('adaptive-counts.cpp').write_text(wrapper)
common=['-O3','-DNDEBUG','-march=haswell']
subprocess.run([os.environ['NUM_CC'],*common,'-std=c90',*opts,'-c','adaptive-counts.c','-o','adaptive-counts.o'],check=True)
subprocess.run([os.environ['NUM_CXX'],*common,'-std=c++17','-DCF',*opts,'adaptive-counts.cpp','adaptive-counts.o','support.a','-lm','-o','hybrid-count'],check=True)
f=Path('fresh-adaptive.py')
ns={}
exec(f.read_text().split('bins={')[0],ns)
for j in map(json.loads,open('adaptive-fresh.jsonl')):
 if j.get('stage')!='trial' or j['round']!=0: continue
 r=random.Random(int(j['seed'],16))
 b=('\n'.join(ns['sample'](r,j['case']) for _ in range(j['count']))+'\n').encode()
 h=hashlib.sha256(b).hexdigest()
 assert h==j['sha256']
 p=Path('fresh-activation.txt');p.write_bytes(b)
 for n in ('hybrid','simd','simdswar'):
  a=subprocess.run(['./'+n+'-count',str(p),'1'],text=True,capture_output=True,check=True)
  print(j['case'],n,a.stdout.strip().split()[1:],a.stderr.strip())
