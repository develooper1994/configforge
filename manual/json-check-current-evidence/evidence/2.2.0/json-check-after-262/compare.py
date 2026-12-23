import itertools,json,pathlib,random,resource,statistics,subprocess,sys
root=pathlib.Path('/tmp/cf258w')
base=str(root/'baseline'); cand=str(root/'candidate')
logs=[]
def command(bin,args,out=False):
 before=resource.getrusage(resource.RUSAGE_CHILDREN)
 p=subprocess.run([bin,*args],capture_output=out,stdout=None if out else subprocess.DEVNULL,stderr=None if out else subprocess.DEVNULL)
 after=resource.getrusage(resource.RUSAGE_CHILDREN)
 return ((p.returncode,p.stdout,p.stderr),(after.ru_utime-before.ru_utime + after.ru_stime-before.ru_stime)*1000)
def compare(args):
 a=command(base,args,True)[0]; b=command(cand,args,True)[0]
 if a!=b: raise AssertionError((args,a,b))
for seed in [21853,78103]:
 r=random.Random(seed)
 def string(n,pool):
  return ''.join(r.choices(pool,k=n))
 tests=root/'corpus'; tests.mkdir(exist_ok=True)
 corp={
  'plain':[string(16384,'azBY ⊕é978') for i in range(120)],
  'escaped':[string(4096,'aZ /"\\\n\r\t') for i in range(120)],
  'numbers':[r.randint(-2**60,2**60)*1.25 for i in range(25000)],
  'mixed':[{'x':string(128,'aZ ⊕é /"\\\n'),'i':r.randrange(1000000)} for i in range(2600)]}
 for name,obj in corp.items():
  p=tests/(name+'.json');p.write_text(json.dumps({'data': obj},ensure_ascii=False));args=['check',str(p)]
  compare(args)
  assert command(base,args,True)[0][0] == 0, name
  command(base,args);command(cand,args)
  for i in range(11):
   executable=[base,base] if i%2==0 else [base,base][::-1]
   x=command(executable[0],args)[1];y=command(executable[1],args)[1]
   swap=i%2
   q=[command(bin,args)[1] for bin in ([cand,base] if swap else [base,cand])]
   a,b=q[::-1] if swap else q
   logs.append(dict(seed=seed,mode=name,i=i,base=a,candidate=b,aa_first=x,aa_second=y))
 for i in range(40):
  p=tests/'edge.json'
  samples=[b'"'+b'A'*r.randrange(1,1600)+b'\\q"',b'{"k":1,"u":"\\uD800"}',b'{"a":'+b'"'+b'A'*300+b'"} garbage',b'["'+b'A'*300+b'","\\q", "\xff"]',b'["\\uD83D\\uDE80", "\\r", 3]',b'{"x": true,}',b'["AAA",1.2e-30]']
  p.write_bytes(samples[i%len(samples)])
  compare(['check',str(p)])
 for name,src in [('control.json5','{a: "s",}'),('control.toml','x = "z"\n'),('control.ini','[s]\nx=z\n')]:
  p=tests/name; p.write_text(src); compare(['check',str(p)])
with (root/'pairs.jsonl').open('w') as f:
 for item in logs:f.write(json.dumps(item,sort_keys=True)+'\n')
for (seed,mode),rows in itertools.groupby(logs,key=lambda x:(x['seed'],x['mode'])):
 v=list(rows);d=lambda a,b: statistics.median((x[b]/x[a]-1)*100 for x in v if x[a]>0)
 print(seed,mode,'CPU% A/B',round(d('base','candidate'),1),'A/A',round(d('aa_first','aa_second'),1))
print('94 exact status/stdout/stderr comparisons')
