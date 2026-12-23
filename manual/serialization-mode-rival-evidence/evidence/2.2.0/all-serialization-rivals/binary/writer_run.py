import csv,os,pathlib,random,statistics,subprocess
os.sched_setaffinity(0,{sorted(os.sched_getaffinity(0))[len(os.sched_getaffinity(0))//2]})
exe=pathlib.Path('./writer').resolve()
def call(eng,n,seed,rep,dump=False):
 r=subprocess.run([exe,eng,str(n),str(seed),str(rep)]+(['dump'] if dump else []),capture_output=True)
 assert r.returncode==0,(eng,n,seed,r.stderr)
 return r
with open('writer_runs.csv','w',newline='') as f:
 w=csv.writer(f);w.writerow(['records','seed','phase','order','engine','cpu_ns_per_document','wall_ns_per_document','peak_kib','digest'])
 for n,reps in [(24,400),(2048,40),(16000,12)]:
  for seed in range(6):
   a=call('cf',n,seed,1,True).stdout;b=call('lib',n,seed,1,True).stdout
   assert a==b and a.startswith(b'\xbf') and a.endswith(b'\xff')
   for phase,count in [('first',1),('warm',reps)]:
    engines=['cf','cf2','lib'];random.Random(seed+n+count).shuffle(engines);ds=set()
    for order,eng in enumerate(engines):
     q=call('cf' if eng=='cf2' else eng,n,seed,count)
     x,y,z=map(int,q.stderr.split());d=q.stdout.decode().strip();ds.add(d)
     w.writerow([n,seed,phase,order,eng,x/count,y/count,z,d])
    assert len(ds)==1
print('18 byte-exact writer pairs and 108 timing observations')
rows=list(csv.DictReader(open('writer_runs.csv')))
for e in ('cf','cf2','lib'):
 a=[x for x in rows if x['engine']==e and x['records']=='16000' and x['phase']=='warm']
 print(e,statistics.median(float(x['cpu_ns_per_document'])/1e6 for x in a),statistics.median(int(x['peak_kib']) for x in a))
