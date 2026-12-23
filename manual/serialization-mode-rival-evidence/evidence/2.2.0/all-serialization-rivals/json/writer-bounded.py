import csv,json,os,pathlib,random,subprocess,tempfile
os.sched_setaffinity(0,{max(os.sched_getaffinity(0))})
exe=pathlib.Path('writer-bounded').resolve()
rng=random.Random(9015)
def run(e, p, k, dump=False):
    return subprocess.run([exe,e,p,str(k)]+(['dump'] if dump else []),capture_output=True,check=True)
with tempfile.TemporaryDirectory() as d,open('writer-bounded.csv','w',newline='') as f:
    p=pathlib.Path(d)/'in.tsv'
    out=csv.writer(f);out.writerow(['rows','style','seed','phase','order','engine','repeats','cpu_ns','wall_ns','peak_kib','digest'])
    nchecks=0
    for n,rep in [(24,100),(2048,10),(16000,3)]:
      for style in ('plain','escaped'):
       for seed in range(6):
        r=random.Random(seed+1095)
        rows=[('k'+str(i),''.join(r.choices('abcdefghij',k=r.randint(24,84)))) for i in range(n)]
        r.shuffle(rows)
        if style=='escaped':rows=[(k,v[:9]+'\tü'+chr(34)+chr(92)+v[9:]) for k,v in rows]
        p.write_text(''.join(k+'\t'+v+'\n' for k,v in rows),encoding='utf-8')
        expected=(json.dumps(dict(rows),ensure_ascii=False,indent=2)+'\n').encode()
        for e in ('cf','rapid'):
            assert run(e,p,1,True).stdout==expected
            nchecks+=1
        ref=None
        for phase,repeats in [('first',1),('warm',rep)]:
         engines=['cf','cf2','rapid'];rng.shuffle(engines)
         for order,e in enumerate(engines):
            q=run('cf' if e=='cf2' else e,p,repeats)
            if ref is None:ref=q.stdout
            assert q.stdout==ref
            out.writerow([n,style,seed,phase,order,e,repeats,*map(int,q.stderr.split()),q.stdout.decode().strip()])
    print(nchecks,'byte exact writer outputs')
