from pathlib import Path
import csv,random,subprocess,os,statistics
R=random.Random(316)
V=['base','base-copy','fast']
valid={}
for n in [8,32,33,256,2048]:
 for seed in [4,73,231]:
  r=random.Random(seed)
  items=[f'<key{i}_{r.getrandbits(48):012x}>v{i}&amp;{r.randrange(100000)}</key{i}_{0:012x}>' for i in []]
  for i in range(n):
   key=f'key{i}_{r.getrandbits(48):012x}'
   items.append(f'<{key}>v{i}&amp;{r.randrange(100000)}</{key}>')
  valid[f'unique-{n}-{seed}']=f'<r>{"".join(items)}</r>'
  if n in [8,2048]:
   valid[f'nested-{n}-{seed}']='<r>'+''.join(f'<item flag="{i}"><key>{r.randrange(1000)}</key><pair>x</pair><pair>y</pair></item>' for i in range(n))+'</r>'
invalid={'malformed':'<r><v>ok</v><x></r>','attribute':'<r key="already"><key>new</key></r>',
         'interleaved':'<r><a>x</a><b>x</b><a>y</a></r>','namespace':'<r><x:y>z</x:y></r>','mixed':'<r>p<a>x</a></r>',
         'nested-stale':'<r><e><k>x</k></e><b>y</b><e><k>p</k></e></r>'}
def run(version,file,repeats,mode,dump=False):
 env=dict(os.environ)
 if mode=='linear':
  env['CF_BENCH_NOINDEX']='1'
 if mode=='starved':
  env['CF_BENCH_STARVED']='1'
 return subprocess.run([f'./{version}','cf','sax',file,str(repeats),'xml']+(['--dump'] if dump else []),env=env,capture_output=True)
for name,xml in {**valid,**invalid}.items():
 Path(name+'.xml').write_text(xml)
for name in list(valid)+list(invalid):
 for mode in ['index','linear','starved']:
  a,b=[run(v,name+'.xml',1,mode,True) for v in ('base','fast')]
  assert a.returncode == b.returncode == (0 if name in valid else 1),(name,mode,a.returncode,a.stderr,b.returncode,b.stderr)
  assert a.stdout == b.stdout,(name,mode,'events')
  if name in invalid:
   assert a.stderr == b.stderr,(name,mode,a.stderr,b.stderr)
  else:
   assert a.stdout,(name,mode,'empty transcript')
print('Exact pairs including positions/failures:',3*(len(valid)+len(invalid)),flush=True)
g={}
with open('raw.csv','w') as f:
 w=csv.writer(f); w.writerow(['name','repeat_set','variant','cpu_ns','wall_ns','peak_kib'])
 for name in valid:
  repeats=800 if '-8-' in name else (15 if '-2048-' in name else 100)
  expected=None
  for rep in range(11):
   order=V[:]; R.shuffle(order)
   for v in order:
    r=run(v,name+'.xml',repeats,'index'); r.check_returncode()
    expected=expected or r.stdout
    assert r.stdout==expected
    cpu,wall,peak=map(int,r.stderr.split())
    g.setdefault(('-'.join(name.split('-')[:2]),v),[]).append((cpu/repeats,wall/repeats,peak))
    w.writerow([name,rep,v,cpu/repeats,wall/repeats,peak])
for key in sorted({k for k,v in g}):
 print(key)
 vals={}
 for v in V:
  vals[v]=[round(statistics.median(x),2) for x in zip(*g[(key,v)])]
 print(vals,'cpu delta',round(100*(vals['fast'][0]/vals['base'][0]-1),2),'A/A',round(100*(vals['base-copy'][0]/vals['base'][0]-1),2),flush=True)
