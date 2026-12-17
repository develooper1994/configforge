import csv,json,os,pathlib,random,subprocess,tempfile,collections,statistics
os.sched_setaffinity(0,{max(os.sched_getaffinity(0))})
root=pathlib.Path.cwd()
rng=random.Random(41529)
def run(e,p,k,dump,tight):
    env=dict(os.environ)
    env.pop('EXACT_CAP',None)
    if tight:env['EXACT_CAP']='1'
    exe='writer-reserve' if e=='reserve' else 'writer-baseline'
    return subprocess.run([root/exe,'rapid' if e=='rapid' else 'cf',p,str(k)]+(['dump'] if dump else []),env=env,capture_output=True,check=True)
checks=0
with tempfile.TemporaryDirectory() as td,open('reserve-results.csv','w',newline='') as f:
 p=pathlib.Path(td)/'in.tsv';w=csv.writer(f)
 w.writerow(['rows','style','seed','sink','order','engine','repeats','cpu_ns','wall_ns','peak_kib','digest'])
 for n,reps in [(24,100),(2048,10),(16000,3)]:
  for style in ('plain','mixed','dense'):
   for seed in range(6):
    r=random.Random(61177+seed)
    rows=[('k'+str(i),''.join(r.choices('abcdefghij',k=r.randint(24,84)))) for i in range(n)]
    r.shuffle(rows)
    if style=='mixed':rows=[(k,v[:9]+'\tü"\\'+v[9:]) for k,v in rows]
    if style=='dense':rows=[(k,''.join(r.choice(('a','b','"','\\','\t','\b','\f','ü')) for _ in v)) for k,v in rows]
    p.write_text(''.join(k+'\t'+v+'\n' for k,v in rows),encoding='utf-8')
    expected=(json.dumps(dict(rows),ensure_ascii=False,indent=2)+'\n').encode()
    for tight in (False,True):
     for e in ('baseline','reserve','rapid'):
      assert run(e,p,1,True,tight).stdout==expected,(n,style,seed,tight,e)
      checks+=1
     order=['baseline','baseAA','reserve','rapid'];rng.shuffle(order);ref=None
     for i,e in enumerate(order):
      q=run(e,p,reps,False,tight)
      if ref is None:ref=q.stdout
      assert q.stdout==ref
      w.writerow([n,style,seed,'tight' if tight else 'wide',i,e,reps,*map(int,q.stderr.split()),q.stdout.decode().strip()])
print(checks,'exact whole outputs')
g=collections.defaultdict(list)
for r in csv.DictReader(open('reserve-results.csv')):
 g[r['rows'],r['style'],r['sink'],r['engine']].append(int(r['cpu_ns'])/int(r['repeats'])/1e6)
for rows in ['24','2048','16000']:
 for style in ['plain','mixed','dense']:
  for sink in ['wide','tight']:
   print(rows,style,sink,*[round(statistics.median(g[rows,style,sink,e]),4) for e in ['baseline','baseAA','reserve','rapid']])
