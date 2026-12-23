import hashlib,json,os,pathlib,random,secrets,statistics,struct,subprocess,sys
p=pathlib.Path.cwd()
modes=['hybrid','adaptive','pair-arithmetic','pair-lut','swar4','simd','simdswar','yy','rapid']
cfg={'hybrid','adaptive','pair-arithmetic','pair-lut','swar4'}
def sha(b):return hashlib.sha256(b).hexdigest()
def run(name,f,reps):
 return subprocess.check_output([p/(name+'-micro'),f,str(reps)],text=True,timeout=40)
seed=int(sys.argv[1],16) if len(sys.argv)>1 else secrets.randbits(128)
rng=random.Random(seed)
def token(r,kind):
 k=r.randint(2,7) if kind=='tiny' else r.randint(3,13) if kind=='short' else r.randint(10,16) if kind=='wide-short' else r.choice((r.randint(2,8),r.randint(9,17),r.randint(21,90)))
 body=str(r.randrange(1,10))+''.join(str(r.randrange(10)) for _ in range(k-1))
 i=r.randrange(1,k)
 x=('-' if r.randrange(2) else '')+body[:i]+'.'+body[i:]
 if r.randrange(3)!=0:
  sign=r.choice(['-','+',''])
  x+=r.choice('eE')+sign+str(r.randint(0,22 if kind!='mixed' else min(190,300-i)))
 return x
print(json.dumps({'stage':'freeze','seed':format(seed,'032x'),'binaries':{n:sha((p/(n+'-micro')).read_bytes()) for n in modes},
 'sources':{n:sha((p/('numeric-'+n+'.c')).read_bytes()) for n in cfg}}),flush=True)
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
f=p/'pair-fresh-tokens.txt'
for case in ('tiny','short','wide-short','mixed','vendor'):
 vals={n:[] for n in modes}
 bad={n:0 for n in modes}
 for i in range(13 if case!='vendor' else 7):
  rs=rng.getrandbits(64);rr=random.Random(rs)
  if case=='vendor':
   all=[]
   for name in ['sample','menu','webapp']:
    fp=p/'rival/rapid/bin/data'/(name+'.json')
    if fp.is_file(): json.loads(fp.read_bytes(),parse_float=lambda a:all.append(a) or a)
   assert all
   ts=all[:];rr.shuffle(ts)
  else: ts=[token(rr,case) for _ in range(1450)]
  raw=('\n'.join(ts)+'\n').encode();f.write_bytes(raw)
  receipt=['1 '+struct.pack('>d',float(t)).hex() for t in ts]
  order=modes[:];rr.shuffle(order)
  sample={}
  witness=set()
  repeat=max(16,36000//len(ts))
  for n in order:
   checks=run(n,f,0).splitlines()
   mismatches=sum(x!=y for x,y in zip(checks,receipt))
   assert len(checks)==len(receipt)
   if mismatches:
    assert n not in cfg,(case,i,n,mismatches)
    bad[n]+=mismatches
    continue
   perf,w,reject=run(n,f,repeat).split();assert not int(reject)
   witness.add(w);sample[n]=round(float(perf),3);vals[n].append(float(perf))
  assert len(witness)==1,(case,i,witness)
  print(json.dumps({'stage':'trial','case':case,'round':i,'seed':format(rs,'016x'),'sha256':sha(raw),'n':len(ts),'samples':sample}),flush=True)
 print(json.dumps({'stage':'summary','case':case,'rounds':13 if case!='vendor' else 7,'mismatches':bad,
 'median_ns':{n:round(statistics.median(s),2) for n,s in vals.items() if len(s)==(13 if case!='vendor' else 7)}}),flush=True)
