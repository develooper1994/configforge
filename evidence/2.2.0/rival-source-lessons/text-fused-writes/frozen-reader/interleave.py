import csv,os,statistics as s,subprocess
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
with open('interleave.csv','w',newline='') as f:
 w=csv.writer(f);w.writerow('n seed trials original_ns aa_ns fused_ns order0 order1 order2'.split())
 for n,wide,reps in [(32,0,1000),(4096,0,15),(16000,1,7)]:
  for seed in [47622,8617,32901,293171,418972,107275] if n!=32 else [47622,8617,32901]:
   path=f'fixtures/{n}-{wide}-{seed}.ini'
   p=subprocess.run(['./interleave',path,str(reps),str(seed)],capture_output=True,check=True,text=True)
   vals=[list(map(int,l.split(','))) for l in p.stdout.splitlines()]
   for row in vals:w.writerow([n,seed,*row])
   f.flush()
   print(n,seed,*[round(s.median((v[c]/v[1]-1)*100 for v in vals),2) for c in [2,3]],flush=True)
