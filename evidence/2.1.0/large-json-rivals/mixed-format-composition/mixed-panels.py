from pathlib import Path
import hashlib,json,os,random,secrets,struct,subprocess
p=Path.cwd()
vs=['ref','json','toml','combined','capacity']
cpu=min(os.sched_getaffinity(0))
os.sched_setaffinity(0,{cpu})
seed=secrets.randbits(128);master=random.Random(seed)
H=lambda b:hashlib.sha256(b).hexdigest()
print(json.dumps(dict(stage='freeze',seed=seed,cpu=cpu,binaries={v:H((p/(v+'-pipeline')).read_bytes()) for v in vs})),flush=True)
def doc(kind,r):
    n=22000 if kind.startswith('j') else 9000
    if kind=='ji':
        vals=[r.randrange(-2**63,2**63) for _ in range(n)]
        vals[:5]=[-2**63,2**63-1,-9007199254740993,0,1]
        spell=list(map(str,vals))
    elif kind=='js':
        vals=[r.randrange(-10**k,10**k) for k in (r.randrange(1,10) for _ in range(n))]
        spell=list(map(str,vals))
    elif kind in ('jf','je'):
        spell=[]
        for _ in range(n):
            x=r.randrange(1,10**r.randrange(1,10));y=r.randrange(0,10**r.randrange(1,10))
            spell.append(('-' if r.randrange(2) else '')+f'{x}.{y}'+(f'e{r.randrange(-21,21)}' if kind=='je' else ''))
        vals=list(map(float,spell))
    else:
        spec={'tb':(2,'0b','b',39),'to':(8,'0o','o',63),'th':(16,'0x','x',63),'td':(10,'','d',63)}
        _,prefix,k,bits=spec[kind]
        vals=[r.randrange(0,2**r.randrange(4,bits+1)) for _ in range(n)]
        spell=[]
        for j,v in enumerate(vals):
            a=format(v,k);mid=len(a)//2
            if j%5==0 and len(a)>3:a=a[:mid]+'_'+a[mid:]
            spell.append(prefix+a)
    if kind.startswith('j'): f='json'; text='{"quotes":['+','.join(spell)+']}'
    else: f='toml';text='quotes=['+','.join(spell)+']\n'
    return f,text.encode(),[('R',struct.pack('>d',v).hex()) if isinstance(v,float)
                                  else ('I',struct.pack('>q',v).hex()) for v in vals]
for case,spec in [('wide-radix-heavy',['ji','tb','to','th']),('common-controls',['js','jf','td']),
                  ('mixed-workload',['ji','js','jf','je','tb','to','th','td'])]:
    for i in range(9):
        s=master.getrandbits(64);r=random.Random(s);kinds=spec[:];r.shuffle(kinds)
        args=[];words=[];digests={}
        for kind in kinds:
            f,raw,order=doc(kind,r)
            path=Path('mixed-'+kind+'.'+f)
            path.write_bytes(raw);words.extend(order);args.extend([f,str(path)])
            digests[kind]=H(raw)
        sig=H(''.join(f'{tag} {x}\n' for tag,x in words).encode())
        checksum=sum(int(x,16) for _,x in words)&((1<<64)-1)
        ints=sum(tag=='I' for tag,_ in words);real=len(words)-ints
        order=list(vs);r.shuffle(order)
        for v in order:
            x=subprocess.check_output([p/(v+'-pipeline'),'0',*args],timeout=30)
            assert H(x)==sig,(case,s,v)
        out={}
        for v in order:
            x=subprocess.check_output([p/(v+'-pipeline'),'10',*args],timeout=35).split()
            assert (int(x[-3]),int(x[-2]),int(x[-1],16))==(ints,real,checksum),(v,case,s,x)
            out[v]=[float(y) for y in x[:-3]]
        print(json.dumps(dict(stage='trial',case=case,trial=i,seed=s,order=kinds,
                              sha256=H(json.dumps(digests,sort_keys=True).encode()),files=digests,
                              receipt=sig,metrics=out)),flush=True)
