import hashlib,html,json,pathlib,random,shlex,statistics,subprocess,sys
p=pathlib.Path(__file__).resolve().parent
b=p/'build'
cmd=next(x for x in json.loads((b/'compile_commands.json').read_text()) if x['file'].endswith('/xml.c') and '/configforge_serialize.dir/' in x['command'])
opts=[s for s in shlex.split(cmd['command']) if s.startswith(('-I','-D'))]
common=['c++','-O3','-DNDEBUG','-std=c++17',str(p/'xml.cpp')]
subprocess.run(common+opts+[str(b/'libconfigforge_serialize.a'),'-lexpat','-lm','-o',str(p/'cf-xml')],check=True)
subprocess.run(common+['-DPUGI','-I'+str(p/'pugi/src'),str(p/'pugi/src/pugixml.cpp'),'-o',str(p/'pugi-xml')],check=True)
for seed in (246019,945360):
 r=random.Random(seed)
 for name,n,chars,k in [('small',24,'abcdef',20),('large',3800,'abcç界 123',60),('escaped',2500,'ab&<ç界 123',70)]:
  values={f'k{x:05d}':''.join(r.choices(chars,k=k)).strip() for x in range(n)}
  f=p/f'{seed}-{name}.xml'; items=list(values.items());r.shuffle(items)
  raw=('<config>\n'+''.join(f'  <{a}> {html.escape(v)} </{a}>\n' for a,v in items)+'</config>\n').encode()
  f.write_bytes(raw)
  gold=''.join(f'{len(a)}:{a}{len(v.encode())}:{v}\n' for a,v in sorted(items)).encode()
  v=('cf-xml','pugi-xml')
  for k in v: assert subprocess.check_output([p/k,f,'exact'])==gold,(k,name)
  runs={k:[] for k in v}
  for _ in range(11):
   order=list(v);r.shuffle(order);w=[]
   for k in order:
    ns,d=subprocess.check_output([p/k,f,'320' if name=='small' else '15']).split();runs[k].append(float(ns));w.append(d)
   assert len(set(w))==1
  print(json.dumps(dict(seed=seed,case=name,bytes=len(raw),input_sha256=hashlib.sha256(raw).hexdigest(),output_sha256=hashlib.sha256(gold).hexdigest(),cpu_ns=runs,medians={k:statistics.median(z) for k,z in runs.items()})),flush=True)
