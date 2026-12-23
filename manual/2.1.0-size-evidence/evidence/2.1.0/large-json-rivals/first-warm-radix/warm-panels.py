from pathlib import Path
import hashlib,json,os,random,secrets,struct,subprocess
p=Path.cwd()
variants=('both','early9','early19','yy')
cpu=min(os.sched_getaffinity(0))
os.sched_setaffinity(0,{cpu})
master=secrets.randbits(128);R=random.Random(master)
def sha(b):return hashlib.sha256(b).hexdigest()
def digitbody(r,n):
 return str(r.randint(1,9))+''.join(str(r.randint(0,9)) for _ in range(n-1))
print(json.dumps(dict(stage='freeze',seed=master,cpu=cpu,binaries={
 v+'-'+k:sha((p/(v+'-'+k)).read_bytes()) for v in variants for k in ('int','real')
})),flush=True)
for case,k,n in [('short-int','int',95000),('wide-int','int',68000),
                 ('plain-decimal','real',93000),('scientific','real',75000)]:
    for i in range(9):
        seed=R.getrandbits(64);r=random.Random(seed)
        nums=[]
        if case=='short-int':
            for _ in range(n):
                x=r.randint(1,9)
                nums.append(str(r.randrange(-10**x+1,10**x)))
        elif case=='wide-int':
            edge=(-2**63,-2**63+1,-9007199254740993,9007199254740993,2**63-2,2**63-1,0,-1,1)
            nums=[str(r.choice(edge) if r.randrange(7)==0 else r.randrange(-2**63,2**63)) for _ in range(n)]
        else:
            for _ in range(n):
                width=r.randint(2,10) if case=='plain-decimal' else r.randint(2,18)
                s=digitbody(r,width); dot=r.randrange(1,width)
                nstr=('-' if r.randrange(2) else '')+s[:dot]+'.'+s[dot:]
                if case=='scientific':
                    nstr+='e'+str(r.randrange(-24,25))
                nums.append(nstr)
        raw=('{"quotes":['+','.join(nums)+']}').encode()
        f=Path('warm-input.json')
        f.write_bytes(raw)
        bits=[struct.pack('>q',int(s)).hex() if k=='int' else struct.pack('>d',float(s)).hex() for s in nums]
        sign=sha(('\n'.join(bits)+'\n').encode())
        checksum=sum(int(b,16) for b in bits)&((1<<64)-1)
        order=list(variants);r.shuffle(order);q={}
        # Each output audit runs in its own process; benchmark processes
        # cannot inherit that parser instance. OS file caching is expected.
        for v in order:
            args=[p/(v+'-'+k),f]
            a=subprocess.check_output(args+['0'],timeout=18)
            assert sha(a)==sign,(v,k,case,seed)
        for v in order:
            a=subprocess.check_output([p/(v+'-'+k),f,'14'],timeout=25).split()
            assert (int(a[-2]),int(a[-1],16))==(n,checksum),(v,k,case,seed)
            q[v]=[float(x) for x in a[:-2]]
        print(json.dumps(dict(stage='trial',case=case,kind=k,trial=i,seed=seed,n=n,sha256=sha(raw),
                              typed_sha256=sign,metrics=q)),flush=True)
