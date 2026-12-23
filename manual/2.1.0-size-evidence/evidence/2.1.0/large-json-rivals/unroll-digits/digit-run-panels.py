from pathlib import Path
import subprocess,hashlib,json,random,secrets,os
from statistics import median
p=Path.cwd()
names=('shared','unroll0','unroll4','unroll8')
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
seed=secrets.randbits(128)
rng=random.Random(seed)
def digest(b): return hashlib.sha256(b).hexdigest()
print(json.dumps(dict(stage='freeze',seed=seed,
    binaries={x:digest(Path(x+'-run').read_bytes()) for x in names})),flush=True)
for case,lo,hi in [('tiny',1,3),('small',4,8),('medium',9,19),('long',20,128)]:
    timing={x:[] for x in names}
    for i in range(9):
        r=random.Random(k:=rng.getrandbits(64))
        lines=[]; words=[]
        for _ in range(8192):
            before=r.randrange(20) if r.randrange(4)==0 else 0
            length=r.randint(lo,hi)
            digits=''.join(str(r.randrange(10)) for _ in range(length))
            token=digits+r.choice(['','.',',','X','e','E','+','_'])
            prefix=digits[:19-before]
            w=((10**len(prefix) if before else 0)+(int(prefix) if prefix else 0))
            words.append(w^(length<<1)^((len(prefix)+before)<<9)^(length<<17))
            lines.append(f'{before} {token}\n')
        f=Path("digit-run.input")
        raw=''.join(lines).encode();f.write_bytes(raw)
        expected=''.join(f'{w:016x}\n' for w in words).encode()
        reps=65
        checksum=(sum(words)*reps)&((1<<64)-1)
        order=list(names);r.shuffle(order)
        metrics={}
        for v in order:
            out=subprocess.check_output([p/(v+'-run'),f,'0'])
            assert out==expected,(case,v,k)
            ns,h=subprocess.check_output([p/(v+'-run'),f,str(reps)]).split()
            assert int(h,16)==checksum,(case,v,k)
            metrics[v]=float(ns);timing[v].append(float(ns))
        print(json.dumps(dict(stage='trial',case=case,trial=i,seed=k,sha256=digest(raw),
              ordered_sha256=digest(expected),ns_per_run=metrics)),flush=True)
    print(json.dumps(dict(stage='summary',case=case,medians={v:median(a) for v,a in timing.items()})),flush=True)
