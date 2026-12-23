import csv,os,random,statistics as st,subprocess,tempfile,time
from pathlib import Path
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
lanes={'orig':('shared','original'),'aa':('shared','original'),'fused':('shared','fused'),'dev':('base',None),'inline':('inline',None),'release':('rel',None)}
def dataset(n,wide,seed):
 p=Path('fixtures');p.mkdir(exist_ok=True)
 f=p/f'{n}-{wide}-{seed}.ini'; g=random.Random(seed)
 with f.open('w') as out:
  for i in range(n):
   tail=''.join(g.choices('abcdefghijklmnopqrstuvwxyz',k=g.randrange(28,72))) if wide else ''
   out.write(f'k{i:07}{tail} = {g.randrange(-20000,20000)}\n')
 return str(f)
def args(k,op,fx,n,seed,wide,rep,action,style=0):
 a,m=lanes[k]
 env={l:v for l,v in os.environ.items() if l!='CF_INI_PROBE'}
 if m:env['CF_INI_PROBE']=m
 if op=='read':cmd=[f'./reader-{a}','ini','cf',fx,str(rep),str(action)]
 elif op=='write':cmd=[f'./writer-{a}','ini','cf',*map(str,(n,seed,rep,wide,0,action,style))]
 else:cmd=[f'./b-{a}/tools/bin/configforge','codec',op,fx,'--as','ini']+(['--to','ini'] if op=='convert' else [])
 return cmd,env
def execbuf(*a):
 cmd,env=args(*a)
 p=subprocess.run(cmd,env=env,capture_output=True)
 return p.returncode,p.stdout,p.stderr
def cli_time(*a):
 cmd,env=args(*a)
 with tempfile.TemporaryFile() as out,tempfile.TemporaryFile() as err:
  start=time.monotonic_ns()
  p=subprocess.Popen(cmd,env=env,stdout=out,stderr=err)
  _,status,u=os.wait4(p.pid,0);p.returncode=os.waitstatus_to_exitcode(status)
  if p.returncode:err.seek(0);raise RuntimeError(err.read())
  return round((u.ru_utime+u.ru_stime)*1e9),time.monotonic_ns()-start,u.ru_maxrss
# Prove the wrapper is used by both paths: a deliberate failure encoder aborts
# conversion, but checking the same valid document succeeds without calling it.
fx=dataset(8,0,310)
def sentinel(op):
 a,env=args('orig',op,fx,8,310,0,1,0);env['CF_INI_PROBE']='test-fail'
 return subprocess.run(a,env=env,capture_output=True).returncode
assert sentinel('check')==0 and sentinel('convert')!=0
checks=0
for wide in (0,1):
 for style in (0,1,2,3):
  for seed in (1743,98213):
   gold=execbuf('orig','write',fx,8,seed,wide,1,2,style)
   for k in ('fused','dev','inline'):
    got=execbuf(k,'write',fx,8,seed,wide,1,2,style)
    assert got[:2]==gold[:2] and got[0]==0,(k,seed,style,wide)
    checks+=1
print(checks,'clipped/count-only exact transcripts',flush=True)
with open('raw.csv','w',newline='') as f:
 w=csv.writer(f)
 w.writerow('series stage n wide seed pair order mode reps cpu_ns wall_ns rss_kib'.split())
 for series,seeds in [(1,(47622,8617,32901)),(2,(293171,418972,107275))]:
  rng=random.Random(33221+series)
  for n,wide in [(32,0),(4096,0),(16000,1)]:
   if series==2 and n==32:continue
   for op in ('read','write','check','convert'):
    out={k:[] for k in lanes}
    for seed in seeds:
     fx=dataset(n,wide,seed)
     r=7 if n==16000 else 14 if n==4096 else 1400
     gold=execbuf('orig',op,fx,n,seed,wide,1,1)
     assert gold[0]==0
     for k in lanes:
      got=execbuf(k,op,fx,n,seed,wide,1,1)
      assert got[:2]==gold[:2] and (op in ('read','write') or got[2]==gold[2]),(k,n,op,seed)
     for pair in range(5):
      order=list(lanes);rng.shuffle(order)
      for i,k in enumerate(order):
       if op in ('check','convert'):
        vals=cli_time(k,op,fx,n,seed,wide,1,0);reps=1
       else:
        x=execbuf(k,op,fx,n,seed,wide,r,0)
        if x[0]:raise RuntimeError(x)
        vals=tuple(map(int,x[2].split()))[:3];reps=r
       w.writerow([series,op,n,wide,seed,pair,i,k,reps,*vals])
       out[k].append(vals[0]/reps/1000)
    f.flush()
    print(series,op,n,wide,*(f'{k}={st.median(v):.3f}' for k,v in out.items()),flush=True)
