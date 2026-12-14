import hashlib,json,pathlib,random,statistics,subprocess
def sha(x):return hashlib.sha256(x).hexdigest()
for seed in (58011,43895):
 r=random.Random(seed)
 for label,n in [('small',20),('many',512),('text',260)]:
  ids=list(range(n));r.shuffle(ids)
  v=[lambda: str(r.randrange(200000)),lambda: '+0x'+format(r.randrange(100000),'x'),lambda: '.125',lambda: 'true',lambda:'null',lambda:"'"+''.join(r.choices("abc Aé01",k=r.randrange(10,42) if label!='text' else r.randrange(200,350)))+"'",lambda:r' "\x41\u00e9\t"']
  raw=('{/* fixture */\n'+''.join(f'k{i:05}: {v[5 if label=="text" else i%7]()}, // field\n' for i in ids)+'}\n').encode()
  f=pathlib.Path(f'{label}-{seed}.json5');f.write_bytes(raw)
  actual=[subprocess.run(cmd,capture_output=True) for cmd in [['./cf',f,'exact'],['./cpp',f,'exact'],['node','oracle.js',f]]]
  parity=all(x.returncode==0 and x.stdout==actual[0].stdout for x in actual)
  out=dict(case=label,seed=seed,bytes=len(raw),sha=sha(raw),parity=parity,status=[x.returncode for x in actual],receipt=[sha(x.stdout) for x in actual],err=[x.stderr.decode(errors='replace') for x in actual])
  if parity:
   a={v:[] for v in ('cf','cpp')}
   for _ in range(11):
    p=list(a);r.shuffle(p)
    for k in p:a[k].append(float(subprocess.check_output(['./'+k,f,'250' if n<50 else '2']).split()[0]))
   out.update(samples=a,cpu_ns={k:statistics.median(v) for k,v in a.items()})
  print(json.dumps(out),flush=True)
