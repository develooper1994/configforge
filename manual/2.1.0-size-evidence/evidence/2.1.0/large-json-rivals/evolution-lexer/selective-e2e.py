from pathlib import Path
import hashlib,json,random,os,secrets,statistics,struct,subprocess,sys

p=Path.cwd()
cfg=['shared','strictspace','combined','selective']
rivals=['yy','simd','rapid']
def digest(b):return hashlib.sha256(b).hexdigest()
def invoke(n,args,**kw):
    return subprocess.run([p/n,*args],capture_output=True,timeout=50,**kw)
def token(r,case):
    k=r.randint(2,10) if case.startswith('short') else r.choice((r.randint(2,10),r.randint(11,18),r.randint(22,70))) if case=='mixed' else r.randint(36,120)
    t=str(r.randint(1,9))+''.join(str(r.randrange(10)) for _ in range(k-1))
    cut=r.randrange(1,k)
    v=('-' if r.randrange(2) else '')+t[:cut]+'.'+t[cut:]
    if r.randrange(4)!=0:
        v+='e'+str(r.randint(-90 if k>15 else -15,65 if k>15 else 12))
    return v
def cli_sig(ver,file):
    d=invoke(ver+'-codec',['check',file])
    return d.returncode,d.stdout,d.stderr

# Untimed differential check of strict grammar and diagnostic precedence.
samples=['0','-0','0.0','-0.0','3e0','-0e+0','1.','2e','2e+','2e-','-.5','+1.0','01.2','1.2suffix',
         '1.2345678901234567890987654321','1.7976931348623157e308','2e309','9e-400','5e-324',
         '2.2250738585072014e-308','1.00000000000000011102230246251565404236316680908203125',
         '3.1234567890123456,1.2','7.0\r\n , 8.0', '0e-17', '0.01\u00a0']
badfile=p/'diagnostic.json'
for s in samples:
 for t in ('{"v":['+s+']}','{"v":'+s+'}'):
    badfile.write_text(t,encoding='utf-8')
    base=cli_sig('shared',badfile)
    for v in cfg[1:]:
        assert cli_sig(v,badfile)==base,(v,t)
# Configuration-specific BOM/encoding errors, exact status/diagnostics.
for b in [b'\xef\xbb\xbf{"x":[-0.0,1e-9]}',b'{"x":[1.2]}\xff',b'{"x":[1.2] }\0']:
    badfile.write_bytes(b)
    base=cli_sig('shared',badfile)
    assert all(cli_sig(v,badfile)==base for v in cfg[1:])
print(json.dumps({'stage':'codec-status-diagnostics','vectors':2*len(samples)+3,'variants':cfg}),flush=True)
master=int(sys.argv[1],16) if len(sys.argv)>1 else secrets.randbits(128)
rr=random.Random(master)
print(json.dumps({'stage':'freeze','seed':format(master,'032x'),'codec_sha256':{v:digest((p/(v+'-codec')).read_bytes()) for v in cfg+rivals},
'memory_sha256':{v:digest((p/(v+'-mem')).read_bytes()) for v in cfg+rivals},
'source_pins':{f:digest((p/f).read_bytes()) for f in ('json-fused.c','numeric-fused.c','json-shared.c','numeric-shared.c')}}),flush=True)
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
d=p/'throughput.json'
for case,n in [('short-small',1024),('short-large',208000),('short-pretty',120000),('mixed',54000),('mixed-front-only',54000),('long',16000)]:
    obs={k:[] for k in cfg+rivals}
    pv={k:[] for k in ('utf8','raw','shared-checked','strictspace-checked','combined-checked','selective-checked','yy-checked','simd-checked','rapid-checked')}
    typed_disagreements=set()
    for i in range(9):
        seed=rr.getrandbits(64)
        rng=random.Random(seed)
        tokens=[token(rng,case) for _ in range(n)]
        if case.endswith('pretty'):
            bb=('{\r\n  "quotes": [\r\n    '+',\r\n    '.join(tokens)+'\r\n  ]\r\n}').encode()
        elif case=='mixed-front-only':
            bb=('{\n "quotes":['+','.join(tokens)+']}').encode()
        else:
            bb=('{"quotes":['+','.join(tokens)+']}').encode()
        d.write_bytes(bb)
        packed=[struct.pack('>d',float(x)) for x in tokens]
        exp=sum(int.from_bytes(x,'big') for x in packed)&((1<<64)-1)
        # Ordered typed-bit verification on a full held-out doc per cohort;
        # rotating trials also check counts and aggregate numeric bits.
        if i==0:
            ordered=digest(b''.join(q.hex().encode()+b'\n' for q in packed))
            for v in cfg+rivals:
                a=invoke(v+'-mem',['checked',d,'0'])
                if a.returncode or digest(a.stdout)!=ordered:
                    assert v not in cfg,(v,case,a.returncode)
                    typed_disagreements.add(v)
                    print(json.dumps({'stage':'ineligible-ordered','case':case,'reader':v,'status':a.returncode}),flush=True)
        order=cfg+rivals;order=order[:];rng.shuffle(order)
        base=cli_sig('shared',d);assert base[0]==0
        sample={}
        for v in order:
            sig=cli_sig(v,d)
            assert sig==base,(v,case,sig[0],base[0])
            a=invoke('measure',[p/(v+'-codec'),'check',d],check=True)
            w,u,s,mem=map(float,a.stdout.split())
            sample[v]=[w,u+s,mem];obs[v].append(sample[v])
        # UTF-8-only and raw parsing are separate measured operations; avoid
        # attributing total CPU by subtraction (different cache behavior).
        sel=[('shared','utf8','utf8'),('shared','raw','raw'),
             *[(v,'checked',v+'-checked') for v in cfg],
             *[(v,'checked',v+'-checked') for v in rivals if v not in typed_disagreements]]
        rng.shuffle(sel)
        stages={}
        reps=max(4,min(33,250000//n))
        for v,mode,k in sel:
            a=invoke(v+'-mem',[mode,d,str(reps)])
            fields=a.stdout.split()
            ok=a.returncode==0 and len(fields)==3
            if ok:
                ms,c,total=fields
                ok=int(c)==(0 if mode=='utf8' else n*reps) and int(total,16)==(0 if mode=='utf8' else (exp*reps)&((1<<64)-1))
            if not ok:
                assert v not in cfg,(case,v,a.returncode)
                typed_disagreements.add(v)
                print(json.dumps({'stage':'ineligible-receipt','case':case,'trial':i,'reader':v,'status':a.returncode}),flush=True)
                continue
            pv[k].append(float(ms));stages[k]=round(float(ms),5)
        print(json.dumps({'stage':'trial','case':case,'trial':i,'seed':format(seed,'016x'),'bytes':len(bb),'n':n,'sha256':digest(bb),
              'cpu_wall_rss':sample,'memory_stages_ms':stages}),flush=True)
    print(json.dumps({'stage':'summary','case':case,'columns':['wall_ms','cpu_ms','rss_KiB'],
       'full':{v:[round(statistics.median(x),4) for x in zip(*ys)] for v,ys in obs.items()},
       'typed_disagreements':sorted(typed_disagreements),'in_memory_ms':{v:round(statistics.median(ys),5) for v,ys in pv.items() if ys and not any(v==r+'-checked' for r in typed_disagreements)}}),flush=True)
