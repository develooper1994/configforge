import random,pathlib,hashlib,html,subprocess,json,statistics
p=pathlib.Path(__file__).resolve().parent
d=p/'fixtures';d.mkdir(exist_ok=True)
sha=lambda x:hashlib.sha256(x).hexdigest()
def write(name,x):
 f=d/(name+'.xml');f.write_text(x,encoding='utf-8');return f
def run(k,n,limit,*fs):
 return subprocess.check_output([p/k,str(n),str(limit),*fs])
def exact(fs,limit):
 a=run('base',0,limit,*fs);b=run('probe',0,limit,*fs);assert a==b,(fs[0],limit)
 return sha(a)
for seed in (246019,945360):
 r=random.Random(seed)
 fs=[]
 edge=[31,32,33,63,64,65,127,128,129]
 for i in range(200):
  n=edge[i%len(edge)]
  keys=[f'k{j:04d}' for j in range(n)];r.shuffle(keys)
  repeat=''.join(f'<{k}>{r.randrange(100)}</{k}>'*(2 if r.randrange(5)==0 else 1) for k in keys)
  options=[f'<r a="é">{repeat}</r>',f'<r><nest a="水">{repeat}</nest><other>{repeat}</other></r>',f'<r {keys[0]}="x">{repeat}</r>',f'<r>{repeat}<{keys[0]}/></r>',f'<r>{repeat}<kBad></r>',f'<r>{repeat} <empty/><tail a="v"/></r>']
  fs.append(write(f'{seed}-events-{i}',options[i%len(options)]))
 h=[exact(fs,n) for n in (10000,0,5,9,14,20,26,36)]
 print(json.dumps(dict(seed=seed,case='event_and_reservation_parity',documents=len(fs),output_sha256=h,input_manifest_sha256=sha(''.join(sha(f.read_bytes()) for f in fs).encode()))),flush=True)
 for name,n,chars,width,it in [('small',24,'abcde',20,260),('unique',3800,'abcç界 12',60,15),('escaped',2500,'ab&<ç界 12',70,15),('siblings',3800,'abcde',28,15)]:
  items=list(range(n));r.shuffle(items)
  pairs=[]
  for j in items:
   k=f'k{j:05d}' if name!='siblings' else f'k{j//6:05d}'
   v=html.escape(''.join(r.choices(chars,k=width)).strip())
   pairs.append((k,v))
  if name=='siblings':pairs.sort(key=lambda x:x[0])
  f=write(f'{seed}-{name}','<config>'+''.join(f'<{k}> {v} </{k}>' for k,v in pairs)+'</config>')
  proof=exact([f],10000)
  runs={k:[] for k in ('base','probe')}
  for _ in range(13):
   ks=list(runs);r.shuffle(ks);w=[]
   for k in ks:
    cpu,witness,rss=run(k,it,10000,f).split()
    runs[k].append(dict(cpu_ns=float(cpu),rss_kib=int(rss)));w.append(witness)
   assert w[0]==w[1]
  ratios=[100*(b['cpu_ns']/a['cpu_ns']-1) for a,b in zip(runs['base'],runs['probe'])]
  print(json.dumps(dict(seed=seed,case=name,bytes=f.stat().st_size,input_sha256=sha(f.read_bytes()),output_sha256=proof,repeats=it,runs=runs,paired_median_pct=statistics.median(ratios),paired_range_pct=[min(ratios),max(ratios)])),flush=True)
