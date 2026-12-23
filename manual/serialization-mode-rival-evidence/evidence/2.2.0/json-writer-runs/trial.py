import csv,json,os,pathlib,random,subprocess,tempfile,collections,statistics
os.sched_setaffinity(0,{max(os.sched_getaffinity(0))})
root=pathlib.Path.cwd()
engines=['base','base2','span','bounded','both','rapid']
rng=random.Random(184403)
def run(e,p,k,dump=False):
    exe={'base2':'base','rapid':'base'}.get(e,e)
    return subprocess.run([root/('writer-'+exe),'rapid' if e=='rapid' else 'cf',p,str(k)]+(['dump'] if dump else []),capture_output=True,check=True)
checks=0
with tempfile.TemporaryDirectory() as d, open('results.csv','w',newline='') as f:
    p=pathlib.Path(d)/'in.tsv'; out=csv.writer(f);out.writerow(['rows','style','seed','phase','order','engine','repeats','cpu_ns','wall_ns','peak_kib','digest'])
    for n,repeats in [(24,100),(2048,10),(16000,3)]:
      for style in ('plain','escaped','dense'):
       for seed in range(6):
        r=random.Random(seed+1156)
        rows=[('k'+str(i),''.join(r.choices('abcdefghij',k=r.randint(24,84)))) for i in range(n)]
        r.shuffle(rows)
        if style=='escaped':rows=[(k,v[:9]+'\tü"\\'+v[9:]) for k,v in rows]
        if style=='dense':rows=[(k,''.join(r.choice(('a','b','"','\\','\t','\b','\f','ü')) for _ in v)) for k,v in rows]
        p.write_text(''.join(k+'\t'+v+'\n' for k,v in rows),encoding='utf-8')
        expected=(json.dumps(dict(rows),ensure_ascii=False,indent=2)+'\n').encode()
        for e in ('base','span','bounded','both','rapid'):
            assert run(e,p,1,True).stdout==expected,(n,style,seed,e)
            checks+=1
        ref=None
        for phase,k in [('first',1),('warm',repeats)]:
         order=engines[:];rng.shuffle(order)
         for i,e in enumerate(order):
            q=run(e,p,k)
            if ref is None:ref=q.stdout
            assert q.stdout==ref
            out.writerow([n,style,seed,phase,i,e,k,*map(int,q.stderr.split()),q.stdout.decode().strip()])
print(checks,'byte-exact output checks')
groups=collections.defaultdict(list)
for r in csv.DictReader(open('results.csv')):
    k=(r['rows'],r['style'],r['phase'],r['engine'])
    groups[k].append((int(r['cpu_ns'])/int(r['repeats'])/1e6,int(r['peak_kib'])))
for s in ('24','2048','16000'):
  for style in ('plain','escaped','dense'):
    print(s,style,[(e,*[round(statistics.median(a),4) for a in zip(*groups[s,style,'warm',e])]) for e in engines])
