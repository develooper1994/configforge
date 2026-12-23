import hashlib, json, pathlib, random, shlex, statistics, struct, subprocess
from collections import Counter

d=pathlib.Path.cwd()
def sha(b): return hashlib.sha256(b).hexdigest()
def invoke(name, *args, **kw):
    return subprocess.run([d/name, *args], capture_output=True, timeout=30, **kw)

r=random.Random(783967)
cases = ['0','-0','1e+','10x','2.2250738585072014e-308','4.9406564584124654e-324',
         '1.7976931348623157e308','1.7976931348623159e308','9007199254740993',
         '1.00000000000000011102230246251565404236316680908203125','-1.2345678901234567e-17',
         '1e-490','9'*290+'e-290','0.'+'0'*350+'8']
oracle_ids=[]
for e in range(-50,51):
    for n in (1,2,3,2**52-1,2**52,2**53-1,2**53,2**53+1,2**53+3,2**54-1,2**63,10**19-1,10**19,10**19+1):
        for sign in ('','-'):
            cases.append(f'{sign}{n}e{e}')
            oracle_ids.append(len(cases)-1)
for _ in range(100000):
    n=r.randrange(10**r.randint(1,19))
    cases.append(f'{"-" if r.randrange(2) else ""}{n}e{r.randint(-60,60)}')
    oracle_ids.append(len(cases)-1)
for _ in range(12000):
    n=''.join(str(r.randrange(10)) for _ in range(r.randint(1,64)))
    frac=''.join(str(r.randrange(10)) for _ in range(r.randint(1,290)))
    cases.append(f'-{n}.{frac}e{r.randint(-400,325)}')
commands=json.loads((d/'build/compile_commands.json').read_text())
ent=next(e for e in commands if e['file'].endswith('/lib/numeric/src/numeric.c'))
flags=[c for c in shlex.split(ent['command']) if c.startswith(('-D','-I'))]
for n in ('lazy','interval'):
    subprocess.run(['gcc','-O3',*flags,'bit-probe.c',n+'-numeric.a','-lm','-o','probe-'+n],check=True)
raw=('\n'.join(cases)+'\n').encode()
a,b=[invoke('probe-'+n,input=raw,check=True).stdout.splitlines() for n in ('lazy','interval')]
assert len(a)==len(b)==len(cases)
for i,(x,y) in enumerate(zip(a,b)):
    assert x==y,(i,cases[i],x,y)
for i in oracle_ids:
    v=struct.pack('=d',float(cases[i])).hex()
    assert b[i].decode().split()==['1',str(len(cases[i])),v],(i,cases[i],b[i],v)
print(json.dumps(dict(stage='numeric-parity',seed=783967,total=len(cases),independent_python=len(oracle_ids),sha256=sha(raw))),flush=True)

data=d/'large-data'
for seed in (46719,199253):
    rr=random.Random(seed)
    fs=data/f'numeric-holdout-{seed}.json'
    with fs.open('w',encoding='ascii') as f:
        f.write('{"heterogeneous":[')
        for j in range(150000):
            if j: f.write(',')
            mode=rr.randrange(7)
            if mode==0: tok=f'{rr.randrange(10**12)}e{rr.randrange(-120,120)}'
            elif mode==1: tok=f'{rr.randrange(10**18,10**19)}e{rr.randrange(-45,46)}'
            elif mode==2: tok=f'-{rr.randrange(1,100000)}.{rr.randrange(10**17):017d}'
            elif mode==3: tok=f'{rr.randrange(10**15)}.{rr.randrange(10**9):09d}e{rr.randrange(-41,-2)}'
            elif mode==4: tok=str(rr.randrange(-10**14,10**14))
            elif mode==5: tok=str(rr.randrange(-10**6,10**6)/1024)
            else: tok=f'{rr.randrange(1,10**17)}e{rr.randrange(-324,-300)}'
            f.write(tok)
        f.write(']}')
extra=d/'escape-parity'
extra.mkdir(exist_ok=True)
samples={
    'simple':r'{"\u0041":"\t\b\r\f\n\/\"\\","nul":"\u0000","pair":"\uD834\uDD1E","utf":"\u007F\u0080\u07FF\u0800\uFFFF"}',
    'bad':r'{"bad":"\q"}','bad-hex':r'{"bad":"\u12x4"}',
    'bad-pair':r'{"bad":"\uD800\u0010"}','bad-truncated':r'{"bad":"' + chr(92),
    'portable':'{"a":[-0.0,9.007199254740993e15,-1.2345678901234567e-17,4.9406564584124654e-324]}',
}
for name,value in samples.items(): (extra/(name+'.json')).write_text(value)
for i in range(12):
    rr=random.Random(80522+i)
    value=[''.join(rr.choices('a\n\r\f\t\b\\"/÷Ω🎵漢\0',k=rr.randrange(100))) for _ in range(97)]
    (extra/f'seeded-{i}.json').write_text(json.dumps({'v':value},ensure_ascii=i%2==0))
paths=[*sorted(data.glob('*.json')),*sorted((d/'rival/docs').glob('*.json')), *sorted(extra.glob('*.json'))]
variants=['lazy','interval','interval-escape']
def exact(x): return (x.returncode,sha(x.stdout),sha(x.stderr))
for path in paths:
    res=[exact(invoke(n,'check',path)) for n in variants]
    assert res[0]==res[1]==res[2],(path,res)
for path in sorted(extra.glob('*.json')):
    if path.stem.startswith('bad'): continue
    a,b=[invoke(n,'convert',path,'--to','json','--strict') for n in ('lazy','interval-escape')]
    assert exact(a)==exact(b) and a.returncode==0,(path,a.args,a.stderr,b.stderr)
print(json.dumps(dict(stage='cli-parity',check=len(paths),convert=sum(1 for p in extra.glob('*.json') if not p.stem.startswith('bad')))),flush=True)
for group in (1,2):
    rng=random.Random(38100+group)
    count=Counter()
    for path in paths:
        if path.parent==extra or path.stem in ('ascii-1MiB','encoding-before-syntax'):
            continue
        if group==2 and path.stem not in ('numbers-4MiB','numeric-holdout-46719','numeric-holdout-199253','escaped-4MiB','ascii-16MiB','dense-UTF8-4MiB','random-997'):
            continue
        compare=['fused',*variants,'yyjson','rapidjson-sax','simdjson-dom']
        witnesses=[invoke(n,'check',path) for n in compare]
        if not all(o.returncode==0 and witnesses[0].stdout==o.stdout for o in witnesses):
            print(json.dumps(dict(stage='not-comparable',case=path.stem,status=dict(zip(compare,[q.returncode for q in witnesses])))),flush=True)
            continue
        samples={n:[] for n in compare}
        for _ in range(21):
            order=compare[:];rng.shuffle(order)
            for n in order:
                wall,u,sys,rss=map(float,invoke('measure',d/n,'check',path,check=True).stdout.split())
                samples[n].append([wall,u+sys,rss])
        print(json.dumps(dict(stage='benchmark',round=group,case=path.stem,bytes=path.stat().st_size,sha256=sha(path.read_bytes()),
            columns=['wall_ms','cpu_ms','peak_rss_KiB'],samples=samples,
            median={v:[round(statistics.median(q),3) for q in zip(*z)] for v,z in samples.items()})),flush=True)
