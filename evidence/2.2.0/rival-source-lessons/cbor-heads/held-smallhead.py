import csv,os,pathlib,random,statistics,subprocess,collections
root=pathlib.Path.cwd()
os.sched_setaffinity(0,{sorted(os.sched_getaffinity(0))[-2]})
g=collections.defaultdict(list)
def call(e,n,seed,k,mode,sz,dump=False):
 env=dict(os.environ,CBOR_WORKLOAD=mode)
 env.pop('CBOR_EXACT_CAP',None)
 if sz=='tight':env['CBOR_EXACT_CAP']='1'
 exe='writer-'+e if e in ('direct','onebyte') else 'writer-base'
 q=subprocess.run([root/exe,'lib' if e=='libcbor' else 'cf',str(n),str(seed),str(k)]+(['dump'] if dump else []),env=env,capture_output=True,check=True)
 return q.stdout,q.stderr
num=0
with open('held-smallhead.csv','w',newline='') as f:
 w=csv.writer(f);w.writerow(['rows','width','capacity','seed','order','engine','reps','cpu_ns','wall_ns','rss_kib'])
 for n,k in [(24,500),(2048,50),(16000,15)]:
  for mode in ('small','wide'):
   for sz in ('loose','tight'):
    for seed in range(671,677):
     expect=call('libcbor',n,seed,1,mode,sz,True)[0]
     for e in ('base','direct','onebyte'):
      assert call(e,n,seed,1,mode,sz,True)[0]==expect
      num+=1
     labels=['base','AA','direct','onebyte','libcbor'];random.Random(n+seed+len(sz)+len(mode)).shuffle(labels);ref=None
     for pos,e in enumerate(labels):
      d,t=call(e,n,seed,k,mode,sz)
      if ref is None:ref=d
      assert d==ref
      cpu,wall,rss=map(int,t.split())
      w.writerow([n,mode,sz,seed,pos,e,k,cpu,wall,rss]);g[n,mode,sz,e].append(cpu/k/1e6)
print(num,'byte-exact held-out pairs')
for k in sorted({k[:3] for k in g}):print(*k,*[round(statistics.median(g[(*k,e)]),6) for e in ('base','AA','direct','onebyte','libcbor')])
