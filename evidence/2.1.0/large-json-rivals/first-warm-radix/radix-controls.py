import hashlib,json,random,subprocess
from pathlib import Path
p=Path.cwd();r=random.Random(393419)
samples=['v=12.25','v=1e2','v=[-1,1.5,0xF,0b11,0o10]','v=2026-12-14',
         'v=0xffff_ffff_ffff_ffffq','v=0xffff_ffff_ffff_fffff.',
         'v=0b10_','v=0x','v=0o9','v=0b12','v=1__0','v=01','v=1.','v=.5']
for base,prefix,k in [(2,'0b','b'),(8,'0o','o'),(16,'0x','x')]:
    edges=[0,1,base-1,base,2**31-1,2**32,2**63-1,2**63,2**64-1,2**64,2**128]
    for v in edges:
        for sig in ('','+','-'):
            for trail in ('','_','__0','x','1z','+',' ','\n','q','..1'):
                samples.append('v='+sig+prefix+format(v,k)+trail)
    for i in range(2400):
        n=format(r.getrandbits(r.randrange(1,160)),k)
        if i%4==0:n='_'.join(n)
        if i%14==0:n+='x'
        if i%11==0:n='0'*300+n
        samples.append('v='+prefix+n)
raw=('\x1e'.join(samples)+'\x1e').encode()
ref=subprocess.check_output([p/'original-tomldiff'],input=raw)
for v in ('shift','radix'):
    x=subprocess.check_output([p/(v+'-tomldiff')],input=raw)
    assert x==ref,(v,x.splitlines()[:3])
assert len(ref.splitlines())==len(samples)
print(json.dumps(dict(cases=len(samples),corpus_sha256=hashlib.sha256(raw).hexdigest(),
                      receipt_sha256=hashlib.sha256(ref).hexdigest())))
