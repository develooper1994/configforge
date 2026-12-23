import csv, os, pathlib, random, statistics, subprocess, tempfile
os.sched_setaffinity(0,{sorted(os.sched_getaffinity(0))[len(os.sched_getaffinity(0))//2]})
exe=pathlib.Path('./rival').resolve()
def hdr(m,v):
 if v<24:return bytes([m|v])
 for n,f in [(1,24),(2,25),(4,26),(8,27)]:
  if v<1<<(n*8):return bytes([m|f])+v.to_bytes(n,'big')
def call(x,m,p,n,dump=False):
 return subprocess.run([exe,x,m,p,str(n)]+(['dump'] if dump else []),capture_output=True)
exact=negative=0
with tempfile.TemporaryDirectory() as td, open('runs.csv','w') as f:
 p=pathlib.Path(td)/'input.cbor';w=csv.writer(f);w.writerow(['records','seed','mode','phase','engine','cpu_ns_per_document','wall_ns_per_document','peak_kib'])
 for n,reps in [(24,100),(2048,20),(16000,4)]:
  for seed in range(6):
   g=random.Random(seed);keys=list(range(n));g.shuffle(keys); rows=[(f'k{k:07}',g.randrange(0,2**g.choice([4,8,16,32,55]))) for k in keys]
   data=hdr(160,n)+b''.join(hdr(96,len(k))+k.encode()+hdr(0,v) for k,v in rows);p.write_bytes(data)
   expected=''.join(f'{k}:{v}\n' for k,v in rows).encode()
   for mode in ['sax','dom','select','index']:
    for eng in ['cf','lib']:
     r=call(eng,mode,p,1,True);assert r.returncode==0 and r.stdout==(expected if mode in ('sax','dom') else next(x+b'\n' for x in expected.splitlines() if x.startswith(b'k0000000:'))),(eng,mode,r.stderr[:180]);exact+=1
    for phase,r in [('first',1),('warm',reps)]:
     engines=['cf','cf2','lib'];g.shuffle(engines);outs=set()
     for eng in engines:
      q=call(eng if eng!='cf2' else 'cf',mode,p,r);assert q.returncode==0,q.stderr
      outs.add(q.stdout);a,b,c=map(int,q.stderr.split());w.writerow([n,seed,mode,phase,eng,a/r,b/r,c])
     assert len(outs)==1
 for data in [data[:-1],data+b'\x00']:
  p.write_bytes(data)
  for eng in ['cf','lib']:
   for mode in ['sax','dom','select','index']:
    assert call(eng,mode,p,1).returncode==1;negative+=1
print(exact,'exact,',negative,'same-reject')
