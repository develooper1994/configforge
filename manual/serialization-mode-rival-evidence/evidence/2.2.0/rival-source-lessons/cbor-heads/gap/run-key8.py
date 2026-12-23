import csv,os,random,statistics,subprocess
mode={'event':('sd',0),'aa':('sd',0),'direct-call':('sd',1),'typed':('sd',2),'short-key':('key',0),'key8':('key8',0),'libcbor':('sd',3)}
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
def run(k,n,s,r,names,cap,op):
    b,m=mode[k]
    p=subprocess.run([f'./gap-{b}',*map(str,(m,n,s,r,names,cap,op))],capture_output=True,check=True)
    return p.stdout, (tuple(map(int,p.stderr.split())) if op!=2 else ())
for s in [32,41,993,3019]:
 for names in [0,1]:
  expected=run('event',16,s,1,names,0,2)[0]
  for k in ['direct-call','typed','short-key','key8']:
   assert run(k,16,s,1,names,0,2)[0]==expected
print('32 clipped/counted full transcripts matched',flush=True)
with open('trials.csv','w',newline='') as f:
 w=csv.writer(f);w.writerow('series n long_names tight seed order mode reps cpu_ns wall_ns rss_kib'.split())
 for series,rseed in [(1,77106),(2,21731)]:
  rng=random.Random(rseed)
  for n in ([32,16000] if series==1 else [16000]):
   for names in [0,1]:
    for tight in [0,1]:
     samples={k:[] for k in mode}
     for s in rng.sample(range(100,400000),13):
      g=list(mode);rng.shuffle(g)
      expected=run('event',n,s,1,names,tight,1)[0]
      rep=31 if n==16000 else 3500
      for idx,k in enumerate(g):
       assert run(k,n,s,1,names,tight,1)[0]==expected
       metrics=run(k,n,s,rep,names,tight,0)[1]
       w.writerow([series,n,names,tight,s,idx,k,rep,*metrics])
       samples[k].append(metrics[0]/rep/1000)
     f.flush()
     print(series,n,names,tight,*(f'{statistics.median(samples[k]):.3f}' for k in mode),flush=True)
