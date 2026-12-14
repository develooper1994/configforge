import hashlib,json,pathlib,random,statistics,subprocess,sys
p=pathlib.Path(sys.argv[1]).resolve()
fmt=sys.argv[2]
seed=int(sys.argv[3])
rng=random.Random(seed)
sha=lambda b:hashlib.sha256(b).hexdigest()
def cbor(kind,x):
    lead=kind<<5
    if x<24:return bytes([lead|x])
    n=1 if x<256 else 2 if x<65536 else 4 if x<4294967296 else 8
    return bytes([lead|{1:24,2:25,4:26,8:27}[n]])+x.to_bytes(n,'big')
def txt(s):
    b=s.encode();return cbor(3,len(b))+b
variants={'ini':{'configforge':[p/'configforge'],'inih':[p/'inih-bin']},
          'properties':{'configforge':[p/'configforge'],'openjdk':['java','-Xms32m','-Xmx128m','-Xbatch','-cp',str(p),'Props']},
          'cbor':{'configforge':[p/'configforge'],'tinycbor':[p/'tiny-bin'],'libcbor':[p/'libcbor-bin']}}[fmt]
for label,n,rpt in [('tiny',19,120),('many',2600,15)]:
    indices=list(range(n));rng.shuffle(indices)
    v={}
    for i in indices:
        k=f'key{i:05d}'
        if fmt=='cbor' and i%3==0:
            v[k]=rng.randrange(-(2**63),2**63)
        else:
            alpha='ABCabc zam019' if fmt in ('ini','properties') else 'ABCabc zam019 Çé界'
            v[k]='start'+''.join(rng.choices(alpha,k=rng.randrange(10,103)))+'end'
    if fmt=='cbor':
        b=cbor(5,len(v))+b''.join(txt(k)+(txt(x) if isinstance(x,str) else cbor(0,x) if x>=0 else cbor(1,-1-x)) for k,x in v.items())
    elif fmt=='ini':b=('[flat]\n'+''.join(f'{k} = {s}\n' for k,s in v.items())).encode()
    else:b=''.join(f'{k} = {s}\n' for k,s in v.items()).encode()
    gold=[]
    for k,s in sorted(v.items()):
        if fmt=='ini':k='flat.'+k
        z=('s'+s if isinstance(s,str) else 'i'+str(s)).encode()
        gold.append(f'{len(k)}:{k}{len(z)}:'.encode()+z+b'\n')
    gold=b''.join(gold)
    f=p/f'input-{fmt}-{seed}-{label}';f.write_bytes(b)
    exact={}
    def call(k,mode):
        return subprocess.run([*variants[k],f,mode,fmt],check=True,capture_output=True,timeout=35).stdout
    for k in variants:
        o=call(k,'exact');exact[k]=sha(o)
        assert o==gold,(fmt,label,k, o[:160],gold[:160])
    samples={k:[] for k in variants}
    for _ in range(9):
        queue=list(variants);rng.shuffle(queue);w=set()
        for k in queue:
            cpu,wall,count=call(k,str(rpt)).split();w.add(count)
            samples[k].append([float(cpu),float(wall)])
        assert len(w)==1,(fmt,label,w)
    print(json.dumps(dict(fmt=fmt,case=label,seed=seed,bytes=len(b),input_sha256=sha(b),
                          expected_sha256=sha(gold),verified=exact,
                          median_ns={k:list(map(statistics.median,zip(*x))) for k,x in samples.items()},
                          samples_ns=samples)),flush=True)
