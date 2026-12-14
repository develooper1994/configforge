"""Differential receipts and balanced warmed decode samples; no input-specific code."""
import hashlib, json, pathlib, random, shlex, statistics, subprocess, sys
path = pathlib.Path(sys.argv[1]).resolve()
variants = ('base', 'copy', 'avx', 'both')
seed = int(sys.argv[2])
rng = random.Random(seed)
sha = lambda b: hashlib.sha256(b).hexdigest()
measure = path/'measure'
subprocess.run(['cc','-O2',str(pathlib.Path(__file__).resolve().parent.parent/'measure.c'),'-o',str(measure)],check=True)
corpus = []
alphabet = ['a','\\"','\\\\','\\u00e9','\\uD83D\\uDE00','\\t','é','🍀','/']
issues = ['','\\uZZ00','\\uD800','\\q','\x00','\r','\n','\\','"']
for i in range(10080):
    count = rng.randint(0,680)
    if i % 7 == 0: count = (0,1,30,31,32,33,63,64,65,95,96,97,254,255,256,257)[i//7%16]
    p = rng.choice(('J','J','J','J','R','N','5'))
    prefix = rng.choice('abcdefz0123') * count
    tail = ''.join(rng.choices(alphabet,k=rng.randrange(0,21))) if i % 3 else ''
    issue = rng.choice(issues) if i % 4 == 0 else ''
    doc = '{"a": ["'+prefix+issue+tail+'", {"x":-0.0,"m":9223372036854775807,"p":false}],"after":"ok"}'
    if i % 21 == 0: doc=doc[:-rng.randrange(1,min(40,len(doc)))]
    if i % 31 == 0: doc='\ufeff\n'+doc
    if p=='5' and i%2: doc="{/* pre */x:'"+prefix+"\\\n"+tail+"',}"
    corpus.append((p+doc).encode())
for j in range(1,384):
    # String as key crosses both scanner and fixed name-storage bounds.
    corpus.append(('J{"'+'q'*j+'\\u0061":null,"z":"x"}').encode())
for j in range(0,130):
    for suffix in (b'\\uD800',b'\\uD83D\\uDE03',b'\x00',b'\\u0000',b'\\n',b'\t'):
        corpus.append(b'J{"x":"'+b'a'*j+suffix+b'"}')
raw = b'\x1e'.join(corpus)+b'\x1e'
receipts = [subprocess.run([path/v],input=raw,stdout=subprocess.PIPE,check=True).stdout for v in variants]
for v,r in zip(variants,receipts):
    if r!=receipts[0]:
        for i,(a,b) in enumerate(zip(receipts[0].splitlines(),r.splitlines())):
            if a!=b: raise AssertionError((v,i,a[:400],b[:400]))
        raise AssertionError(v)
assert len(receipts[0].splitlines())==len(corpus)
print(json.dumps(dict(seed=seed,exact=len(corpus),corpus=sha(raw),receipts=sha(receipts[0]))),flush=True)
if "--exact-only" in sys.argv:
    sys.exit(0)
clock = random.Random(seed+543)
def doc(val): return json.dumps({'v':val},ensure_ascii=False,separators=(',',':')).encode()
slab = lambda n: (''.join(rng.choices('ABCDabcdfg- 123456!@λ',k=2048))*(1+n//2048))[:n]
panels = {
    'ascii4m': (doc(slab(4<<20).replace('λ','a')), 5),
    'unicode4m':(doc(('çЖ😺漢'+slab(2048))*1750),5),
    'escapes4m':(doc(('a\\\n"é_'+slab(12))*200000),4),
    'short-many':(doc([slab(rng.randint(3,56)) for _ in range(12000)]),18),
    'numeric':(doc([rng.randrange(-2**63,2**63) for _ in range(45000)]),5),
    'tiny':(doc([slab(3), 45, True]),50000),
}
for label,(payload,repeats) in panels.items():
    data=path/(label+'.json')
    data.write_bytes(payload)
    # Include large cases in the exact output check, but not in timing.
    outs=[subprocess.run([path/v],input=b'J'+payload+b'\x1e',stdout=subprocess.PIPE,check=True).stdout for v in variants]
    assert all(x==outs[0] for x in outs) and outs[0].endswith(b'OK\n'), label
    rs={v:[] for v in variants}
    for _ in range(11):
        order=list(variants);clock.shuffle(order)
        hints=set()
        for v in order:
            # The runner's RSS and CPU are for the full process. The driver's
            # ns per document only times the loop after one untimed decode.
            prefix=shlex.split(__import__('os').environ.get('PIN',''))
            timer=path/'timed'
            timer.write_text('#!/bin/sh\nexec "$1" "$2" "$3" > "$4"\n')
            timer.chmod(0o755)
            result=path/'receipt'
            x=subprocess.check_output([*prefix,str(measure),str(timer),str(path/v),str(data),str(repeats),str(result)],text=True)
            ns,hint=result.read_text().split()
            wall,user,syscpu,rss=map(float,x.split())
            rs[v].append([float(ns),user+syscpu,int(rss)])
            hints.add(hint)
        assert len(hints)==1,label
    med={v:[statistics.median(a) for a in zip(*xs)] for v,xs in rs.items()}
    paired={}
    for v in variants[1:]:
        xs=[100*(r[0]/b[0]-1) for r,b in zip(rs[v],rs['base'])]
        bs=sorted(statistics.median(clock.choices(xs,k=len(xs))) for _ in range(2000))
        paired[v]=[round(statistics.median(xs),2),round(bs[49],2),round(bs[1950],2)]
    print(json.dumps(dict(case=label,bytes=len(payload),sha256=sha(payload),full_receipt=sha(outs[0]),
                          repeats=repeats,median=med,paired_pct_95=paired,samples=rs)),flush=True)
