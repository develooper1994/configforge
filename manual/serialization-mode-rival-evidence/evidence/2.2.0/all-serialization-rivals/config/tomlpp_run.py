import csv,sys,subprocess,tempfile,pathlib,random,os,statistics,collections,json
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
bench=pathlib.Path('tomlpp_bench').resolve()
def run(fmt,impl,mode,p,reps,dump=False):
    return subprocess.run([bench,impl,mode,p,str(reps)]+(['dump'] if dump else []),capture_output=True, env={**os.environ,'CF_RIVAL_FORMAT':fmt},timeout=30)
def transcript(rows):
    return b''.join(str(len(x)).encode()+b':'+x+b'\n' for pair in rows for x in (pair[0].encode(),pair[1].encode()))
exact=bad=0
rng=random.Random(447)
with tempfile.TemporaryDirectory() as tmp, open('tomlpp_raw.csv','w',newline='') as f:
    w=csv.writer(f);w.writerow('format mode shape style seed size engine order phase reps cpu_ns wall_ns rss_kib'.split())
    for fmt,rival,modes in [('toml','tomlc17',['dom']),]:
      p=pathlib.Path(tmp)/fmt
      for shape,n,reps in [('small',24,50),('medium',2048,8),('large',10000,3)]:
       for style in (['plain'] if fmt=='ini' else ['plain','escaped']):
        for seed in range(6):
         r=random.Random(seed+193)
         rows=[(f'k{i:05d}',''.join(r.choices(' abcdefghijklmnop',k=r.randint(20,76))).strip()) for i in range(n-1)]+[('target','seed '+str(seed))]
         r.shuffle(rows)
         if style=='escaped':
            rows=[(k,v[:4]+'\tü"'+v[4:]) for k,v in rows]
         data=''.join(f'{k} = {v if fmt=="ini" else json.dumps(v,ensure_ascii=True)}\n' for k,v in rows)
         p.write_text(data,encoding='utf-8')
         for mode in modes:
          expected=transcript(sorted(rows) if mode in ('sax','dom') else [row for row in rows if row[0]=='target'])
          for engine in ('cf',rival,'tomlpp'):
            q=run(fmt,engine,mode,p,1,True); assert q.returncode==0 and q.stdout==expected,(fmt,mode,shape,style,seed,engine,q.stdout[:160],q.stderr[:200])
            exact+=1
          for phase,k in [('first',1),('warm',reps)]:
           engines=['cf','cf2',rival,'tomlpp'];rng.shuffle(engines); sig=None
           for i,engine in enumerate(engines):
            q=run(fmt,'cf' if engine=='cf2' else engine,mode,p,k)
            assert q.returncode==0,(fmt,mode,shape,engine,q.stderr)
            if sig is None:sig=q.stdout
            assert sig==q.stdout
            cpu,wall,rss=map(int,q.stderr.split())
            w.writerow([fmt,mode,shape,style,seed,len(data.encode()),engine,i,phase,k,cpu,wall,rss])
      p.write_text('target = value\nmissing assignment\n' if fmt=='ini' else 'target = "value"\nbad = [\n',encoding='utf-8')
      for mode in modes:
       for engine in ('cf',rival,'tomlpp'):
        q=run(fmt,engine,mode,p,1); assert q.returncode==1,(fmt,engine,mode,q)
        bad+=1
print(exact,'exact outputs and',bad,'late-invalid rejections')
g=collections.defaultdict(list)
for row in csv.DictReader(open('tomlpp_raw.csv')):
    g[tuple(row[x] for x in ('format','mode','shape','style','phase','engine'))].append(
      (int(row['cpu_ns'])/int(row['reps'])/1e6,int(row['wall_ns'])/int(row['reps'])/1e6,int(row['rss_kib'])))
assert all(len(v)==6 for v in g.values())
with open('tomlpp_summary.csv','w',newline='') as f:
 w=csv.writer(f);w.writerow('format mode shape style phase engine cpu_ms wall_ms rss_kib'.split())
 for k,v in sorted(g.items()):
  a=[statistics.median(z) for z in zip(*v)];w.writerow([*k,*['%.4f'%x for x in a]])
  if 'large' in k and 'warm' in k:print(*k,*[round(x,3) for x in a])
