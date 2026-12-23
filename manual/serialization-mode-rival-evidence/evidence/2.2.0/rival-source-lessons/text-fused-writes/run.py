import csv,os,random,statistics,subprocess
modes={'base':('base','cf'),'aa':('base','cf'),'fused':('fused','cf'),'rival':('base','peer')}
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
def run(f,k,n,s,reps,longkeys,tight,action,style):
    b,kind=modes[k]
    p=subprocess.run([f'./writer-{b}',f,kind,*map(str,(n,s,reps,longkeys,tight,action,style))],capture_output=True,check=True)
    return p.stdout, tuple(map(int,p.stderr.split()))
for f in ('ini','toml'):
 for style in (0,1,2,3):
  for longkeys in (0,1):
   for s in (7818,1819):
    assert run(f,'base',9,s,1,longkeys,0,2,style)[0]==run(f,'fused',9,s,1,longkeys,0,2,style)[0]
print('32 complete clipped/count-only transcript pairs matched',flush=True)
with open('raw.csv','w',newline='') as fp:
 w=csv.writer(fp);w.writerow('fmt series n long_keys tight seed order mode reps cpu_ns wall_ns rss_kib'.split())
 for series,seed in [(1,909040),(2,10636)]:
  rng=random.Random(seed)
  for f in ('ini','toml'):
   for n in ([32,16000] if series==1 else [16000]):
    for longkeys in [0,1]:
     for tight in [0,1]:
      g={k:[] for k in modes}
      for s in rng.sample(range(1000,500000),11):
       order=list(modes);rng.shuffle(order)
       gold=run(f,'base',n,s,1,longkeys,tight,1,0)[0]
       rep=11 if n==16000 else 1300
       for i,k in enumerate(order):
        assert run(f,k,n,s,1,longkeys,tight,1,0)[0]==gold,(f,k,s,n,longkeys,tight)
        met=run(f,k,n,s,rep,longkeys,tight,0,0)[1]
        w.writerow([f,series,n,longkeys,tight,s,i,k,rep,*met])
        g[k].append(met[0]/rep/1000)
      fp.flush()
      print(f,series,n,longkeys,tight,*(f'{statistics.median(g[k]):.3f}' for k in modes),flush=True)
