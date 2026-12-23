import json, os, subprocess as sp, sys, time
from pathlib import Path
from statistics import median
root=Path.cwd()
data=sorted(root.glob('data/[0-9]*'))
assert len(data)==700
more=[root/'data/bad.json',root/'data/missing.toml']
def original(paths):
    return sp.run([root/'base','check',*paths],capture_output=True,timeout=10)
def wrapper(paths,input=None):
    if input is None: input=b''.join(os.fsencode(p)+b'\0' for p in paths)
    return sp.run([sys.executable,'batch_check.py',root/'base'],input=input,capture_output=True,timeout=15)
def sig(r): return r.returncode,r.stdout,r.stderr
for paths in [data,data[:69]+more+data[69:]]:
    assert sig(original(paths))==sig(wrapper(paths))
for name in ('--as','-','one space.json','one\nline.json'):
    p=Path(name);p.write_text('{"ok":true}')
assert sig(original(['./--as','./-','./one space.json','./one\nline.json']))==sig(wrapper(['--as','-','one space.json','one\nline.json']))
for invalid in [b'x',b'\0',b'x'*4097+b'\0']:
    r=wrapper([],input=invalid);assert r.returncode==2 and b'batch-check:' in r.stderr
times=[]
manifest=b''.join(os.fsencode(p)+b'\0' for p in data)
for _ in range(11):
    t=time.perf_counter()
    sp.run([sys.executable,'batch_check.py',root/'base'],input=manifest,stdout=sp.DEVNULL,stderr=sp.DEVNULL,timeout=10,check=True)
    times.append((time.perf_counter()-t)*1e3)
print('batch-contract: 6/6; median wall ms',round(median(times),3),'range',round(min(times),3),round(max(times),3))
