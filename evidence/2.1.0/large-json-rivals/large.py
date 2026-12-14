import argparse, json, random, statistics, subprocess
from hashlib import sha256
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument('--seed',type=int,default=20261214)
args=p.parse_args()
rng=random.Random(args.seed)
root=Path.cwd()
d=root/'large-data';d.mkdir(exist_ok=True)
def make(name,cell,mib):
    raw=json.dumps(cell,ensure_ascii=False,separators=(',',':')).encode()
    count=(mib*1024**2-8)//(len(raw)+1)
    path=d/(name+'.json')
    path.write_bytes(b'{"x":['+(raw+b',')*(count-1)+raw+b']}')
    return path
ascii_body='key=value-with-plain-text-0123456789 '*64
paths={**{f'ascii-{i}MiB':make(f'ascii-{i}MiB',ascii_body,i) for i in (1,4,16)},
       'escaped-4MiB':make('escaped-4MiB',('a\\b\n\t"q" ' * 70),4),
       'dense-UTF8-4MiB':make('dense-UTF8-4MiB','Türkçe Ελληνικά 日本語 😀 '*40,4),
       'numbers-4MiB':make('numbers-4MiB',-1.2345678901234567e-17,4)}
boms=d/'encoding-before-syntax.json';boms.write_bytes(b' '+b' '*2200+b'{ "broken": }\xff')
checks={**paths,'encoding-before-syntax':boms}
def invoke(bin,path):
    r=subprocess.run([root/bin,'check',path],capture_output=True,timeout=40)
    return r.returncode,sha256(r.stdout).hexdigest(),sha256(r.stderr).hexdigest()
for name,path in checks.items():
    a,b=(invoke(x,path) for x in ('check-only','fused'))
    assert a==b and a[0]==(1 if name=='encoding-before-syntax' else 0),(name,a,b)
print(json.dumps({'parity':len(checks),'seed':args.seed,'compiler':subprocess.check_output(['gcc','-dumpfullversion'],text=True).strip()}),flush=True)
for name,path in paths.items():
    data={v:[] for v in ('check-only','fused')}
    for _ in range(21):
        order=list(data);rng.shuffle(order)
        for v in order:
            s=subprocess.check_output([root/'measure',root/v,'check',path],text=True,timeout=40)
            wall,u,sys,rss=map(float,s.split());data[v].append([wall,u+sys,rss])
    print(json.dumps(dict(case=name,bytes=path.stat().st_size,input_sha256=sha256(path.read_bytes()).hexdigest(),samples=data,
          columns=('wall_ms','cpu_ms','rss_KiB'),median={v:[round(statistics.median(q),3) for q in zip(*z)] for v,z in data.items()})),flush=True)
