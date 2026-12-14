import json,os,random,shlex,subprocess,hashlib
from pathlib import Path
e=next(x for x in json.loads(Path('build/compile_commands.json').read_text()) if x['file'].endswith('/lib/numeric/src/numeric.c') and 'configforge_serialize.dir' in x['command'])
opts=[t for t in shlex.split(e['command']) if t.startswith(('-I','-D'))]
gcc=os.getenv('NUM_CC','gcc')
for n,p,x in [('lazy','numeric-lazy.c',[]),('adaptive','numeric-adaptive.c',[]),('hybrid','numeric-hybrid.c',[]),('pair-arithmetic','numeric-pair-arithmetic.c',[]),('pair-lut','numeric-pair-lut.c',[]),('swar4','numeric-swar4.c',[]),('swar4-ubsan','numeric-swar4.c',['-fsanitize=undefined','-fno-sanitize-recover=all']),
              ('portable','numeric-hybrid.c',['-U__SIZEOF_INT128__']),
              ('ubsan','numeric-hybrid.c',['-fsanitize=undefined','-fno-sanitize-recover=all'])]:
 subprocess.run([gcc,'-O3','-std=c90',*x,*opts,'-c',p,'-o',n+'-parity.o'],check=True)
 subprocess.run([gcc,*x,*opts,'bit-probe.c',n+'-parity.o','support.a','-lm','-o',n+'-parity'],check=True)
rng=random.Random(20261214181509)
ts=['-0','-0.0','+0e-10','1.','1e','1e+','+','-.5','.1','000.0002','2000000000000000.0',
    '1.00000000000000011102230246251565404236316680908203125','2.2250738585072014e-308',
    '1.7976931348623159e308','4.9406564584124654e-324','9'*500+'e-470']
ts.extend(f"{n}.0123e-3" for n in range(10000))
for i in range(90000):
 style=i%3
 sign=rng.choice(('', '+', '-'))
 if style==0:
  txt=sign+str(rng.randrange(10**rng.randrange(1,12)))
  if i%2: txt+='.'+str(rng.randrange(10**rng.randrange(1,7)))
  if i%7: txt+=rng.choice(('e','E'))+rng.choice(('', '+','-'))+str(rng.randrange(40))
 elif style==1:
  body=''.join(str(rng.randrange(10)) for _ in range(rng.randrange(20,340)))
  at=rng.randrange(len(body))
  txt=sign+body[:at]+'.'+body[at:]+'e'+str(rng.randint(-420,335))
 else:
  txt=''.join(rng.choices('0000000123456789eE+-.._z',k=rng.randrange(1,38)))
 if i%23==0: txt+='tail'
 ts.append(txt)
raw=('\n'.join(ts)+'\n').encode()
out={}
for n in ('lazy','adaptive','hybrid','pair-arithmetic','pair-lut','swar4','swar4-ubsan','portable','ubsan'):
 out[n]=subprocess.check_output(['./'+n+'-parity'],input=raw,timeout=60).splitlines()
 assert len(out[n])==len(ts)
for n,x in out.items():
 assert x==out['lazy'],next(((n,i,ts[i],a,b) for i,(a,b) in enumerate(zip(x,out['lazy'])) if a!=b),n)
print(json.dumps(dict(compiler=subprocess.check_output([gcc,'-dumpfullversion'],text=True).strip(),
    count=len(ts),seed=20261214181509,sha256=hashlib.sha256(raw).hexdigest(),checks=list(out))))
