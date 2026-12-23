import json,pathlib,shlex,subprocess,random,statistics
d=pathlib.Path.cwd()
lines=json.loads((d/'build/compile_commands.json').read_text())
entry=next(x for x in lines if x['file'].endswith('/lib/numeric/src/numeric.c'))
options=[s for s in shlex.split(entry['command']) if s.startswith(('-D','-I'))]
for n,lib in [('p7-probe','p7-numeric.a'),('lazy-probe','build/libconfigforge_serialize.a')]:
    subprocess.run(['gcc','-O3',*options,'bit-probe.c',lib,'-lm','-o',n],check=True)
rng=random.Random(991804)
data=['0','-0','2.2250738585072014e-308','4.9406564584124654e-324',
      '1.7976931348623157e308','9007199254740993','1.00000000000000011102230246251565404236316680908203125',
      '0.'+'0'*350+'8','9'*290+'e-290','0.0000000000000000000','1e','1e+','10x']
for i in range(30000):
    pre=''.join(str(rng.randrange(10)) for _ in range(rng.randrange(0,50)))
    post=''.join(str(rng.randrange(10)) for _ in range(rng.randrange(1,360) if i%20==0 else rng.randrange(1,24)))
    data.append(('' if i%2 else '-')+pre+'.'+post+'e'+str(rng.randrange(-420,331)))
raw=('\n'.join(data)+'\n').encode()
a,b=[subprocess.run([d/n],input=raw,capture_output=True,check=True).stdout for n in ('p7-probe','lazy-probe')]
assert a==b, next((i,data[i],x,y) for i,(x,y) in enumerate(zip(a.splitlines(),b.splitlines())) if x!=y)
print(json.dumps(dict(bit_parity=len(data),rng_seed=991804)),flush=True)
for name in ['numbers-4MiB','ascii-4MiB']:
    path=d/'large-data'/f'{name}.json'
    vals={n:[] for n in ('numeric','lazy')}
    for _ in range(21):
        order=list(vals);rng.shuffle(order)
        for v in order:
            s=subprocess.check_output([d/'measure',d/v,'check',path],text=True,timeout=30)
            w,u,sys,r=map(float,s.split());vals[v].append([w,u+sys,r])
    print(json.dumps(dict(case=name,median={k:[round(statistics.median(x),3) for x in zip(*a)] for k,a in vals.items()},samples=vals)),flush=True)
