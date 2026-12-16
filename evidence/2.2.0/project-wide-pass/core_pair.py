"""Compare common resolution and full-build semantics across three input codecs."""
import csv
import hashlib
import json
from pathlib import Path
import random
import subprocess
import sys
import tempfile

root = Path(sys.argv[1]).resolve()
first = int(sys.argv[2])
writer = csv.writer(sys.stdout, lineterminator='\n')
writer.writerow(('seed','work','case','variant','result','keys','candidates',
                 'arena_bytes','cpu_seconds','trace_sha256'))
variants = ('base','git')
def run(v,args):
    return subprocess.run([root/v/'core-probe',*map(str,args)],capture_output=True)

def case(seed,work,name,args,loops,expected=0):
    states = [run(v,[*args,0]) for v in variants]
    if states[0].returncode != expected or states[0].returncode != states[1].returncode:
        raise RuntimeError((name,[(p.returncode,p.stderr) for p in states]))
    if states[0].stdout != states[1].stdout or states[0].stderr != states[1].stderr:
        raise RuntimeError((name,'semantic difference'))
    sha = hashlib.sha256(states[0].stdout+states[0].stderr).hexdigest()
    if expected != 0:
        writer.writerow((seed,work,name,'both',expected,'','','','',sha))
        return
    for v in (variants if (seed-first)%2 == 0 else variants[::-1]):
        obs=run(v,[*args,loops])
        if obs.returncode != 0 or obs.stdout:
            raise RuntimeError((name,obs.returncode,obs.stderr))
        row=obs.stderr.decode().strip().split(',')
        if row[:3] != states[0].stderr.decode().strip().split(',')[:3]:
            raise RuntimeError((name,'metrics diverged'))
        writer.writerow((seed,work,name,v,0,*row,sha))

def write(path, data, codec):
    if codec == 'json':
        body=json.dumps(data)
    elif codec == 'toml':
        body=''.join(f'{k} = {v}\n' for k,v in data.items())
    elif codec == 'yaml':
        body=''.join(f'{k}: {v}\n' for k,v in data.items())
    else:
        raise ValueError(codec)
    path.write_text(body,encoding='ascii')

with tempfile.TemporaryDirectory() as t:
    td=Path(t)
    for seed in range(first,first+12):
        r=random.Random(seed)
        specs=[('unique_short',8192,1,'app',95),
               ('overlay_short',8192,4,'runtime.site',25),
               ('overlay_long',8192,4,'cache.'+'sharedprefix'*10,18),
               ('tiny',8,2,'app',5000)]
        r.shuffle(specs)
        for name,n,l,p,loops in specs:
            case(seed,'resolve',name,['resolve',n,l,p,seed],loops)
        fmt=['yaml','json','toml']
        r.shuffle(fmt)
        for codec in fmt:
            pa,pb=(td/('first.'+codec),td/('second.'+codec))
            keys=list(range(3500))
            r.shuffle(keys)
            def values(shift):
                return {f'basecommon_{k:06}': k+shift for k in keys}
            write(pa, values(0),codec)
            write(pb, values(100000),codec)
            case(seed,'files',codec,['files',pa,pb],20)
        pa,pb=(td/'bad.json',td/'valid.json')
        pa.write_text('{"x":',encoding='ascii')
        pb.write_text('{"ok":true}',encoding='ascii')
        case(seed,'files','invalid-json',['files',pa,pb],0,expected=4)
