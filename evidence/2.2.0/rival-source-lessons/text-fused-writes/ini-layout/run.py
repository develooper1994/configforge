import csv,os,random,statistics as s,subprocess,tempfile,time
from pathlib import Path
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
builds={'base':'base','aa':'base','inline':'inline','noinline':'noinline','split':'split','layout':'layout','release':'rel'}
def execbuf(cmd):
 p=subprocess.run(cmd,capture_output=True,check=True)
 return p.stdout,p.stderr
def cli(a,path):
 return [f'./b-{a}/tools/bin/configforge','codec','convert',path,'--as','ini','--to','ini']
def clitime(a,path):
 with tempfile.TemporaryFile() as out,tempfile.TemporaryFile() as err:
  start=time.monotonic_ns()
  p=subprocess.Popen(cli(a,path),stdout=out,stderr=err)
  _,ws,u=os.wait4(p.pid,0);p.returncode=os.waitstatus_to_exitcode(ws)
  if p.returncode:err.seek(0);raise RuntimeError(err.read())
  return round((u.ru_utime+u.ru_stime)*1e9),time.monotonic_ns()-start,u.ru_maxrss
def read(a,path,reps,op):
 return [f'./reader-{a}','ini','cf',path,str(reps),str(op)]
def write(a,n,seed,reps,wide,action,style=0):
 return [f'./writer-{a}','ini','cf',*map(str,(n,seed,reps,wide,0,action,style))]
def mk(n,wide,seed):
 Path('fixtures').mkdir(exist_ok=True)
 f=Path('fixtures')/f'{n}-{wide}-{seed}.ini'
 g=random.Random(seed)
 with f.open('w') as out:
  for i in range(n):
   tail=''.join(g.choices('abcdefghijklmnopqrstuvwxyz',k=g.randrange(25,70))) if wide else ''
   out.write(f'k{i:07}{tail} = {g.randrange(-20000,20000)}\n')
 return str(f)
checks=0
for wide in (0,1):
 for style in (0,1,2,3):
  for seed in (1743,98213):
   expected=execbuf(write('base',8,seed,1,wide,2,style))[0]
   for a in ('inline','noinline','split','layout'):
    assert execbuf(write(a,8,seed,1,wide,2,style))[0]==expected,(a,wide,seed,style)
    checks+=1
print(checks,'clipped/count-only transcript pairs',flush=True)
with open('raw.csv','w',newline='') as f:
 w=csv.writer(f)
 w.writerow('series stage n wide seed pair order mode reps cpu_ns wall_ns rss_kib'.split())
 for series,seeds in [(1,(4689,35289,29411)),(2,(210731,92381,432985))]:
  rng=random.Random(3922+series)
  for n,wide in [(32,0),(4096,0),(16000,1)]:
   if series==2 and n==32:continue
   for op in ('read','write','convert'):
    out={k:[] for k in builds}
    for seed in seeds:
     path=mk(n,wide,seed)
     r=6 if n==16000 else 14 if n==4096 else 2000
     def cmd(a,count,action):
      if op=='read':return read(a,path,count,action)
      if op=='write':return write(a,n,seed,count,wide,action)
      return cli(a,path)
     expected=execbuf(cmd('base',1,1))
     for k,a in builds.items():
      got=execbuf(cmd(a,1,1))
      assert got[0]==expected[0] and (op!='convert' or got[1]==expected[1]),(k,n,wide,op,seed)
     for trial in range(5):
      order=list(builds);rng.shuffle(order)
      for i,k in enumerate(order):
       a=builds[k]
       if op=='convert':
        vals=clitime(a,path);reps=1
       else:
        vals=tuple(map(int,execbuf(cmd(a,r,0))[1].split()))[:3];reps=r
       w.writerow([series,op,n,wide,seed,trial,i,k,reps,*vals]);out[k].append(vals[0]/reps/1000)
    f.flush()
    print(series,op,n,wide,*(f'{k}={s.median(v):.3f}' for k,v in out.items()),flush=True)
