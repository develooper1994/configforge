import csv,os,pathlib,random,subprocess,tempfile,statistics,collections,html
core=sorted(os.sched_getaffinity(0))[-2]
os.sched_setaffinity(0,{core})
root=pathlib.Path.cwd()
def mode(e,path,m,cap=None):
 env=dict(os.environ);env.pop('CF_TEST_XML_WORK_LIMIT',None)
 if cap is not None:env['CF_TEST_XML_WORK_LIMIT']=str(cap)
 q=subprocess.run([root/('modes-'+e),'xml',m,path,'target'],env=env,capture_output=True)
 return q.returncode,q.stdout,q.stderr
def timer(e,p,k):
 tool='native-probe' if e=='probe' else 'native-base'
 q=subprocess.run([root/tool,'libxml2' if e=='libxml2' else 'cf','sax',p,str(k),'xml'],capture_output=True,check=True)
 return q.stdout,tuple(map(int,q.stderr.split()))
def comparable(n,width,seed):
 r=random.Random(seed+637)
 rows=[(f'k{i:05d}'+(''.join(r.choices('abcdefghijklmnop',k=width)) if width else ''),'x'+''.join(r.choices('xy&Ü< ',k=34))+'y') for i in range(n-1)]
 rows.append(('target','value & €')); r.shuffle(rows)
 return '<doc>'+''.join(f'<{a}>{html.escape(b)}</{a}>' for a,b in rows)+'</doc>'
q=0; rng=random.Random(2150)
with tempfile.TemporaryDirectory() as t,open('probe.csv','w',newline='') as dst:
 p=pathlib.Path(t)/'f.xml'; w=csv.writer(dst);w.writerow(['rows','extra_name_bytes','seed','order','engine','repeats','cpu_ns','wall_ns','rss_kib'])
 for n in [1,31,32,33,63,64,65,129,1025]:
  names=''.join(f'<key{i}>value</key{i}>' for i in range(n))
  for doc,ok in [
     (f'<doc>{names}<target>x</target><target>y</target></doc>',True),
     (f'<doc zon="west">{names}<inner><zon>y</zon></inner><target>a</target></doc>',True),
     (f'<doc>{names}<target>a</target><inner><target>aux</target></inner><target>b</target></doc>',False),
     (f'<doc k="{n}">{names}<k>same</k></doc>',False),
     (f'<doc>{names}<target>c</target><bad></doc>',False),
  ]:
   for enc in ('utf-8','utf-16'):
    p.write_bytes(doc.encode(enc))
    for cap in (None,0,1535,1536,3071,3072):
     for m in ('sax','dom','select','index'):
      a=mode('base',p,m,cap);b=mode('probe',p,m,cap)
      assert a==b,(n,enc,cap,m,a[:1],b[:1],a[2],b[2])
      assert (a[0]==0)==ok,(n,enc,cap,m,a[0],a[2])
      q+=1
 print(q,'exact decode/status/output/diagnostics pairs')
 for n,reps in [(24,100),(2048,12),(16000,3)]:
  for width in (0,28):
   for seed in range(6):
    p.write_text(comparable(n,width,seed))
    order=['base','aa','probe','libxml2'];rng.shuffle(order);ref=None
    for i,e in enumerate(order):
     d,m=timer(e,p,reps)
     if ref is None:ref=d
     assert d==ref,(n,seed,e,d,ref)
     w.writerow((n,width,seed,i,e,reps,*m))
g=collections.defaultdict(list)
for r in csv.DictReader(open('probe.csv')):
 g[r['rows'],r['extra_name_bytes'],r['engine']].append(int(r['cpu_ns'])/1e6/int(r['repeats']))
for n,b in sorted({k[:2] for k in g}):
 print(n,b,[(e,round(statistics.median(g[n,b,e]),4)) for e in ['base','aa','probe','libxml2']])
