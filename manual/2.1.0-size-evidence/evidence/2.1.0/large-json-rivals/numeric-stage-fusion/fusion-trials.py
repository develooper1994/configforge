from pathlib import Path
from collections import defaultdict
import hashlib,json,os,random,secrets,statistics,struct,subprocess
p=Path.cwd()
names=('shared','cursor','exponent','merged','yy')
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
master=secrets.randbits(128); rng=random.Random(master)
def h(b):return hashlib.sha256(b).hexdigest()
def run(v,n,external=False):
    args=[p/(v+'-mem'),'checked','paired-input.json',str(n)]
    if external:args=[p/'measure',*args]
    return subprocess.run(args,check=True,capture_output=True,timeout=30).stdout
def number(r,lo,hi,prob):
    k=r.randint(lo,hi)
    ds=str(r.randrange(1,10))+''.join(str(r.randrange(10)) for _ in range(k-1))
    d=r.randrange(1,k)
    exponent=(r.choice(('E','e'))+str(r.randrange(-29,28))) if r.random()<prob else ''
    return ('-' if r.randrange(2) else '')+ds[:d]+'.'+ds[d:]+exponent
print(json.dumps(dict(stage='freeze',seed=master,binaries={v:h((p/(v+'-mem')).read_bytes()) for v in names})),flush=True)
for case,n,lo,hi,prob,pretty in [
    ('short-typical',140000,2,10,.75,False),('short-noexponent',140000,2,10,0.,False),
    ('short-formatted',112000,2,10,.75,True),('medium-mixedexp',90000,12,19,.55,False),
    ('long-mixedexp',23000,36,88,.50,False)]:
    med=defaultdict(list)
    for i in range(9):
        seed=rng.getrandbits(64);r=random.Random(seed)
        nums=[number(r,lo,hi,prob) for _ in range(n)]
        ws='\r\n    ' if pretty else ''
        raw=('{"quotes":['+ws+(','+ws).join(nums)+ws+']}').encode()
        Path('paired-input.json').write_bytes(raw)
        bits=[struct.pack('>d',float(t)).hex() for t in nums]
        wanted=h(('\n'.join(bits)+'\n').encode()); sum64=sum(int(b,16) for b in bits)&((1<<64)-1)
        order=list(names);r.shuffle(order)
        timing={}
        for v in order:
            assert h(run(v,0))==wanted,(v,case,seed)
            reps=8 if n>=90000 else 15
            ms,c,k=run(v,reps).split()
            assert (int(c),int(k,16))==(n*reps,(sum64*reps)&((1<<64)-1))
            # Independent process-level CPU/peak RSS control; includes input and startup.
            wall,user,sys,rss=map(float,run(v,reps,True).split())
            timing[v]=[float(ms), (user+sys)/reps, rss]
            med[v].append(timing[v])
        print(json.dumps(dict(stage='trial',case=case,trial=i,n=n,seed=seed,sha256=h(raw),
                              ordered_sha256=wanted,metrics=timing)),flush=True)
    print(json.dumps(dict(stage='summary',case=case,
         medians={v:list(map(statistics.median,zip(*x))) for v,x in med.items()})),flush=True)
