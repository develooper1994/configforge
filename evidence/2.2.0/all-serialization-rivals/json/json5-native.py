import csv,json,os,pathlib,random,statistics,subprocess,tempfile
os.sched_setaffinity(0,{max(os.sched_getaffinity(0))})
exe=pathlib.Path('json5-native').resolve()
modes=('dom',)
fmt='json5'
os.environ['FORMAT']=fmt
libs=('cf','yy')
def call(lib,mode,path,repeats,dump=False):
    return subprocess.run([exe,lib,mode,path,str(repeats)]+(['dump'] if dump else []),capture_output=True)
def exact(rows):
    return b''.join(str(len(a)).encode()+b':'+a+b'\n' for r in rows for a in (r[0].encode(),r[1].encode()))
rng=random.Random(121723)
n_exact=n_neg=0
with tempfile.TemporaryDirectory() as td,open('json5-native.csv','w',newline='') as f:
  p=pathlib.Path(td)/'input.yaml'
  w=csv.writer(f);w.writerow(['shape','style','seed','bytes','mode','phase','order','engine','repeats','cpu_ns','wall_ns','peak_kib','digest'])
  for label,n,repeats in [('small',24,100),('medium',2048,10),('large',16000,3)]:
    for style in ('plain','escaped'):
      for seed in range(6):
        d=random.Random(seed+6001)
        rows=[(f'k{i:05d}',''.join(d.choices('abcdefghijk',k=d.randint(24,84)))) for i in range(n-1)]
        rows.insert(d.randrange(n),( 'target','seed_'+str(seed)))
        d.shuffle(rows)
        if style=='escaped':
          rows=[(k,v[:9]+'\tü'+chr(34)+chr(39)+v[9:]) for k,v in rows]
        def quote(v):
          return chr(39) + json.dumps(v)[1:-1].replace(chr(92)+chr(34),chr(34)).replace(chr(39),chr(92)+chr(39)) + chr(39)
        data='{\n'+',\n'.join(f'{k}: {quote(v)}' for k,v in rows)+ (', /* trailing test */' if fmt=='json5' else '')+'\n}'
        p.write_text(data,encoding='utf-8')
        checks={}
        for mode in modes:
          expected=exact(rows if mode in ('dom','sax') else [r for r in rows if r[0]=='target'])
          checks[mode]=None
          for lib in libs:
            q=call(lib,mode,p,1,True)
            assert q.returncode==0 and q.stdout==expected,(label,style,seed,lib,mode,q.stderr[:180],q.stdout[:180],expected[:180])
            n_exact+=1
          for phase,r in [('first',1),('warm',repeats)]:
            trial=['cf','cf2','yy'];rng.shuffle(trial)
            for order,lib in enumerate(trial):
              q=call('cf' if lib=='cf2' else lib,mode,p,r)
              assert q.returncode==0,(label,style,seed,lib,mode,q.stderr[:200])
              cpu,wall,peak=map(int,q.stderr.split())
              stamp=q.stdout.decode().strip()
              if checks[mode] is None: checks[mode]=stamp
              assert stamp==checks[mode]
              w.writerow([label,style,seed,len(data.encode()),mode,phase,order,lib,r,cpu,wall,peak,stamp])
  p.write_text('{"target":"known","broken":["unterminated\n',encoding='utf-8')
  for lib in libs:
    for mode in modes:
      assert call(lib,mode,p,1).returncode==1,(lib,mode)
      n_neg+=1
  p.write_text('{"k":"bir","k":"iki","target":"son"}',encoding='utf-8')
  expected=exact([('k','bir'),('k','iki'),('target','son')])
  for lib in libs:
    for mode in ('dom',):
      q=call(lib,mode,p,1,True)
      assert q.returncode==0 and q.stdout==expected,(lib,mode,q.stdout,q.stderr)
print(n_exact,'exact outputs;',n_neg,'late invalid rejections;',2,'duplicate-key parity checks')
