import collections, hashlib, json, math, pathlib, random, statistics, struct, subprocess, os
p=pathlib.Path.cwd()
d=p/'tokens';d.mkdir(exist_ok=True)
rng=random.Random(281901)
n=6144
def digs(a,b):
    return str(rng.randrange(1,10))+''.join(str(rng.randrange(10)) for _ in range(rng.randint(a,b)-1))
def token(k,e):
    z=digs(*k)
    return ('-' if rng.randrange(2) else '') + z[0]+'.'+z[1:]+'e'+str(rng.randint(*e))
cases={
 'short-decimal':[token((2,12),(-8,8)) for _ in range(n)],
 'long-15-19':[token((15,19),(-35,35)) for _ in range(n)],
 'long-20-40':[token((20,40),(-35,35)) for _ in range(n)],
 'long-41-110':[token((41,110),(-35,35)) for _ in range(n)],
 'wide-normal':[token((12,30),(-290,290)) for _ in range(n)],
 'subnormal-positive':[token((12,26),(-324,-309)).lstrip('-') for _ in range(n)],
}
orig=[]
for name in ('sample','webapp','menu'):
    path=p/'rival/rapid/bin/data'/(name+'.json')
    json.loads(path.read_bytes(),parse_float=lambda x:orig.append(x) or x)
if orig:
    cases['rapidjson-original-tokens']=orig
cases['mixed']=[cases[k][i] for i in range(n//6) for k in
                ('short-decimal','long-15-19','long-20-40','long-41-110','wide-normal','subnormal-positive')]
rng.shuffle(cases['mixed'])
print(json.dumps({'stage':'setup' ,'seed':281901,'counts':{k:len(v) for k,v in cases.items()}}),flush=True)
def run(name,path,n):
    return subprocess.check_output([p/(name+'-micro'),path,str(n)],text=True,timeout=45)
pin=min(os.sched_getaffinity(0))
os.sched_setaffinity(0,{pin})
nums=('lazy','wide','prefix','digits','portable','ubsan','yy','simd','simdswar','simdbounded','rapid')
for name,ts in cases.items():
    path=d/(name+'.txt'); raw=('\n'.join(ts)+'\n').encode();path.write_bytes(raw)
    values={v:run(v,path,0).splitlines() for v in nums}
    expected=['1 '+struct.pack('>d',float(t)).hex() for t in ts]
    for v in ('lazy','wide','prefix','digits','portable','ubsan'):
        assert values[v]==expected,next(((i,ts[i],x,y) for i,(x,y) in enumerate(zip(values[v],expected)) if x!=y),v)
    mismatches={v:sum(x!=y for x,y in zip(values[v],expected)) for v in ('yy','simd','simdswar','simdbounded','rapid')}
    eligible=['lazy','wide','prefix','digits']+[v for v,num in mismatches.items() if not num]
    obs={v:[] for v in eligible}
    repeat=max(7,49152//len(ts))
    for i in range(13):
        seq=eligible[:];rng.shuffle(seq)
        seen=set()
        for v in seq:
            ns,count,bad=run(v,path,repeat).split()
            assert bad=='0'
            seen.add(count)
            obs[v].append(float(ns))
        assert len(seen)==1,(name,seen)
    print(json.dumps(dict(stage='tokens',case=name,count=len(ts),sha256=hashlib.sha256(raw).hexdigest(),rounds=13,repeat=repeat,
      mismatch=mismatches,median_ns={v:round(statistics.median(s),2) for v,s in obs.items()},samples=obs)),flush=True)
# Business-level numeric contract parity: consumption, sign, status and finite result.
# More than 290 significant digits are checked against ConfigForge baseline only.
edges=['-0','-0.0','-0e-275','0.1e','1e+','-','1e900','1e-492',
       '9007199254740993','1.7976931348623157e308','1.7976931348623159e308',
       '1.00000000000000011102230246251565404236316680908203125',
       '2.2250738585072014e-308','4.9406564584124654e-324',
       '0.'+'0'*320+'1','9'*500+'e-470'] 
for e in range(-350,310):
    for n in (1,2,17,18,19,9007199254740993,9999999999999999998,9999999999999999999,10000000000000000001):
        edges.extend((f'{n}e{e}',f'-{n}e{e}'))
for i in range(49000):
    a='0'*rng.randrange(4)+digs((1),(45))
    b=digs(1,340 if i%7==0 else 42)
    edges.append(('-' if i%2 else '')+a+'.'+b+'e'+str(rng.randint(-420,335))+('tail' if i%11==0 else ''))
flags=['-DCF_INTERNAL_API=1','-I'+str(p/'src/lib/numeric/include'),'-I'+str(p/'src/lib/port/include'),'-I'+str(p/'src/lib/base/include'),'-I'+str(p/'build/generated')]
for v,o in [('lazy',['lazy-numeric.a']),('wide',['wide-fixed.a']),('prefix',['prefix.a']),('digits',['digits.a']),('portable',['portable.o','digits.a']),('ubsan',['ubsan.o','digits.a','-fsanitize=undefined','-fno-sanitize-recover=all'])]:
    subprocess.run(['gcc',*flags,'bit-probe.c',*o,'-lm','-o','bits-'+v],check=True)
raw=('\n'.join(edges)+'\n').encode()
obs={v:subprocess.check_output([p/('bits-'+v)],input=raw,timeout=45).splitlines() for v in nums[:6]}
for v,out in obs.items():
    assert out==obs['lazy'],next(((i,edges[i],x,y) for i,(x,y) in enumerate(zip(out,obs['lazy'])) if x!=y),v)
print(json.dumps({'stage':'edge-parity','count':len(edges),'sha256':hashlib.sha256(raw).hexdigest()}),flush=True)
