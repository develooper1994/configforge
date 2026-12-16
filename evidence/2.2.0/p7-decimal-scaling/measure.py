import hashlib, json, os, random, statistics, subprocess, sys, time
from pathlib import Path
w=Path(sys.argv[1])
bins={k:w/(k+'-build/tools/bin/configforge-codec') for k in ('base','pilot')}
def digest(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def token(r,hard):
 if hard:
  return ('-' if r.getrandbits(1) else '')+str(r.randrange(10**16,10**17))+'e'+str(r.choice([-338,-330,-320,-307,-192,-52,-24,0,26,55,166,288]))
 return str(r.randrange(100,9999))+'.'+str(r.randrange(10,99))
def sample(b,p):
 t=time.perf_counter_ns()
 ch=os.posix_spawn(str(b),[str(b),'check',str(p)],os.environ,file_actions=[
   (os.POSIX_SPAWN_OPEN,1,'/dev/null',os.O_WRONLY,0),(os.POSIX_SPAWN_OPEN,2,'/dev/null',os.O_WRONLY,0)])
 _, status, u=os.wait4(ch,0)
 assert status==0,(p,status)
 return ((time.perf_counter_ns()-t)/1e6,(u.ru_utime+u.ru_stime)*1000,u.ru_maxrss)
results=[]
for seed in [103479,399722,2017759]:
 for kind in ['hard','common']:
  for fmt in ['json','toml']:
   r=random.Random(seed)
   vals=[token(r,kind=='hard') for _ in range(16500)]
   p=w/f'{kind}-{seed}.{fmt}'
   p.write_text(('{"values":[' if fmt=='json' else 'values = [')+','.join(vals)+(']}' if fmt=='json' else ']\n'),encoding='ascii')
   cmd=['convert',str(p),'--to','json','--strict','--compact']
   verified={}
   for k,b in bins.items():
    x=subprocess.run([str(b),*cmd],capture_output=True,timeout=30)
    assert x.returncode==0,(fmt,kind,x.stderr)
    verified[k]=(x.stdout,x.stderr)
    sample(b,p)
   assert verified['base']==verified['pilot'],(fmt,kind)
   rows={k:[] for k in bins}
   for _ in range(11):
    order=list(bins);r.shuffle(order)
    for k in order:rows[k].append(sample(bins[k],p))
   stats={k:list(map(statistics.median,zip(*v))) for k,v in rows.items()}
   results.append(dict(seed=seed,format=fmt,input=kind,bytes=p.stat().st_size,source_sha256=digest(p),output_sha256=hashlib.sha256(verified['base'][0]).hexdigest(),wall_cpu_rss=stats,raw=rows))
print(json.dumps({'reps':11,'metrics':['wall_ms','cpu_ms','peak_rss_KiB'],'tools':{k:dict(size=b.stat().st_size,sha256=digest(b)) for k,b in bins.items()},'results':results},indent=2))
