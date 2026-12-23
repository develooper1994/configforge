import csv,os,pathlib,random,statistics,subprocess,collections
os.sched_setaffinity(0,{sorted(os.sched_getaffinity(0))[-2]})
root=pathlib.Path.cwd()
def call(e,n,seed,count,dump=False):
 exe="writer-direct" if e=="direct" else "writer-base"
 q=subprocess.run([root/exe,"lib" if e=="libcbor" else "cf",str(n),str(seed),str(count)]+(['dump'] if dump else []),capture_output=True,check=True)
 return q.stdout,q.stderr
g=collections.defaultdict(list); exact=0
with open('heads.csv','w',newline='') as f:
 w=csv.writer(f);w.writerow(['rows','seed','phase','order','engine','repeats','cpu_ns','wall_ns','rss_kib','digest'])
 for n,reps in [(24,400),(2048,40),(16000,12)]:
  for seed in range(92,100):
   want=call('libcbor',n,seed,1,True)[0]
   assert want.startswith(b'\xbf') and want.endswith(b'\xff')
   for e in ('base','direct'):
    assert want==call(e,n,seed,1,True)[0],(n,seed,e)
    exact+=1
   for phase,k in [('first',1),('warm',reps)]:
    labels=['base','AA','direct','libcbor'];random.Random(9308+seed+n+k).shuffle(labels);ref=None
    for pos,e in enumerate(labels):
     d,t=call(e,n,seed,k)
     if ref is None:ref=d
     assert d==ref
     cpu,wall,rss=map(int,t.split());w.writerow([n,seed,phase,pos,e,k,cpu,wall,rss,d.decode().strip()])
     if phase=='warm':g[n,e].append((cpu/1e6/k,rss))
print(exact,'exact CBOR output pairs')
for n in (24,2048,16000):print(n,[(e,*[round(statistics.median(x),5) for x in zip(*g[n,e])]) for e in ('base','AA','direct','libcbor')])
