from pathlib import Path
from hashlib import sha256
from statistics import median
import resource, subprocess as sp, time, random, json
ROOT=Path.cwd()
DIR=ROOT/'data';DIR.mkdir(exist_ok=True)
corpus=[]
variants={
 'json':lambda i:json.dumps({'x':i,'name':'plain'}).encode(),
 'json5':lambda i:f"{{x: {i}, name: 'plain'}}\n".encode(),
 'toml':lambda i:f'x = {i}\nname = "plain"\n'.encode(),
 'yaml':lambda i:f'x: {i}\nname: plain\n'.encode(),
 'ini':lambda i:f'[root]\nx={i}\nname=plain\n'.encode(),
 'properties':lambda i:f'x={i}\nname=plain\n'.encode(),
 'cbor':lambda i:b'\xa2\x61x\x18'+bytes([i % 128 + 24])+b'\x64name\x65plain',
}
for i in range(100):
    for ext,gen in variants.items():
        path=DIR/f'{i}.{ext}';path.write_bytes(gen(i));corpus.append(path)
for n in [4094,4095,4096,8191,8192,65536]:
    (DIR/f'large-{n}.json').write_text('{"x":"'+ 'a'*(n-8)+'"}')
(DIR/'empty.ini').write_bytes(b'')
(DIR/'bad.json').write_bytes(b'{"x":}')
safety=corpus+sorted(DIR.glob('large-*'))+[DIR/'empty.ini',DIR/'bad.json',DIR/'missing.toml']
rng=random.Random(911)
def call(bin,batch,files,check=False):
    output,errors=[],[]
    worst=0
    for i in range(0,len(files),batch):
        rr=sp.run([ROOT/bin,'check',*files[i:i+batch]],stdout=sp.PIPE if check else sp.DEVNULL,stderr=sp.PIPE if check else sp.DEVNULL,timeout=10)
        if check:
            output.append(rr.stdout);errors.append(rr.stderr)
        else:
            assert rr.returncode==0,(bin,rr.returncode)
        worst=max(worst,rr.returncode)
    if check:
        return worst,sha256(b''.join(output)).hexdigest(),sha256(b''.join(errors)).hexdigest()
def tim(bin,batch,files):
    u=resource.getrusage(resource.RUSAGE_CHILDREN);t=time.perf_counter()
    call(bin,batch,files)
    w=(time.perf_counter()-t)*1000
    v=resource.getrusage(resource.RUSAGE_CHILDREN)
    return w,1000*((v.ru_utime+v.ru_stime)-(u.ru_utime+u.ru_stime))
x=call('base',700,safety,True)
assert x[0]==2
for case in [('base',1),('base',64),('candidate',700),('candidate',64)]:
    assert call(*case,safety,True)==x,case
y=call('base',700,corpus,True)
assert y[0]==0
for bin in ['base','candidate']:
    rr=sp.run([ROOT/bin,'check','--as','json','-'],input=b'{"x":1}',capture_output=True,timeout=5,check=True)
    assert rr.stdout==b'-: ok\n' and rr.stderr==b''
print('documents',len(corpus),'bytes',sum(p.stat().st_size for p in corpus),'format-count',len(variants),'parity',x,flush=True)
groups={'mixed':corpus,**{ext:[p for p in corpus if p.suffix[1:]==ext] for ext in variants}}
for name,files in groups.items():
    combinations=[('base',700),('candidate',700)] if name!='mixed' else [('base',1),('base',64),('candidate',64),('base',700),('candidate',700)]
    result={f'{b}/{n}':[] for b,n in combinations}
    for i in range(11):
        rng.shuffle(combinations)
        for b,n in combinations:
            result[f'{b}/{n}'].append(tim(b,n,files))
    print(name,{k:[[round(median(x),3),round(min(x),3),round(max(x),3)] for x in zip(*v)] for k,v in result.items()},flush=True)
