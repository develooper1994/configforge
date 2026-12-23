"""Draw fresh paired inputs after freezing binaries; save seed and input digest."""
import hashlib,json,os,pathlib,random,secrets,statistics,struct,subprocess,sys
p=pathlib.Path.cwd()
names=['lazy','wide','prefix','digits','adaptive','hybrid','simd','simdswar','yy','rapid']
def digest(f): return hashlib.sha256(f.read_bytes()).hexdigest()
def run(n,path,reps):
 return subprocess.check_output([p/(n+'-micro'),path,str(reps)],text=True,timeout=30)
def sample(r,case):
 count,e=({'short':(r.randint(2,14),r.randint(-9,9)),
           'long':(r.randint(36,128),r.randint(-80,80)),
           'mixed':(r.choice([r.randint(2,14),r.randint(15,30),r.randint(31,128)]),r.randint(-315,285))})[case]
 body=str(r.randint(1,9))+''.join(str(r.randrange(10)) for _ in range(count-1))
 split=r.randint(1,len(body)-1)
 # Finite-binary64 speed lane only; overflow is a separate acceptance lane.
 e=min(e,300-(split-1))
 return ('-' if r.randrange(2) else '')+body[:split]+'.'+body[split:]+'e'+str(e)
bins={n:digest(p/(n+'-micro')) for n in names}
seed=int(sys.argv[1],16) if len(sys.argv)>1 else secrets.randbits(128)
print(json.dumps(dict(stage='frozen',seed=f'{seed:032x}',binaries_sha256=bins,
                       configforge_source_sha256={n:digest(p/f) for n,f in
                       dict(lazy='numeric-lazy.c',wide='numeric-wide-fixed.c',prefix='numeric-prefix.c',digits='numeric-digits.c',adaptive='numeric-adaptive.c',hybrid='numeric-hybrid.c').items()})),flush=True)
pool=random.Random(seed); seen=set()
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
dest=p/'fresh-tokens.txt'
for case in ('short','long','mixed'):
 data={n:[] for n in names}
 excluded={n:0 for n in names}
 for rnd in range(13):
  cohort_seed=pool.getrandbits(64);r=random.Random(cohort_seed)
  ts=[sample(r,case) for _ in range(1600)]
  b=('\n'.join(ts)+'\n').encode()
  dest.write_bytes(b)
  fingerprint=digest(dest)
  assert fingerprint not in seen
  seen.add(fingerprint)
  expected=['1 '+struct.pack('>d',float(t)).hex() for t in ts]
  order=names[:];r.shuffle(order)
  samples={}; witnesses=set()
  for n in order:
   assert digest(p/(n+'-micro'))==bins[n],n
   results=run(n,dest,0).splitlines()
   assert len(results)==len(expected)
   diffs=sum(x!=y for x,y in zip(results,expected))
   if diffs:
    assert n in ('simd','simdswar','yy','rapid'),(case,n,cohort_seed,diffs)
    excluded[n]+=diffs
    print(json.dumps(dict(stage='contract-mismatch',reader=n,case=case,round=rnd,count=diffs)),flush=True)
    continue
   speed,witness,bad=run(n,dest,30).split()
   assert bad=='0'
   witnesses.add(witness)
   samples[n]=round(float(speed),3)
   data[n].append(float(speed))
  assert len(witnesses)==1,(case,rnd)
  print(json.dumps(dict(stage='trial',case=case,round=rnd,seed=f'{cohort_seed:016x}',sha256=fingerprint,count=len(ts),samples_ns=samples)),flush=True)
 print(json.dumps(dict(stage='summary',case=case,rounds=13,excluded=excluded,
 median_ns={n:round(statistics.median(s),2) for n,s in data.items() if len(s)==13})),flush=True)
