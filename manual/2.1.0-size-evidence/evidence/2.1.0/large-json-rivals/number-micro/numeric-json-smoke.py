"""Targeted strict JSON numeric read, not a complete competing-reader benchmark."""
from pathlib import Path
import hashlib,json,subprocess,random,os,statistics
p=Path.cwd()
for mode in ['long-41-110','mixed']:
    ts=(p/'tokens'/f'{mode}.txt').read_text().splitlines()
    fs=p/f'numeric-{mode}.json'
    raw=('{"samples":['+','.join(ts*6)+']}').encode()
    fs.write_bytes(raw)
    print(json.dumps({'case':mode,'bytes':len(raw),'sha':hashlib.sha256(raw).hexdigest()}),flush=True)
    names=('lazy','wide-fixed','prefix','digits')
    res=[subprocess.run([p/(n+'-codec'),'check',fs],capture_output=True,check=True) for n in names]
    assert all((x.stdout,x.stderr)==(res[0].stdout,res[0].stderr) for x in res)
    rs=random.Random(721)
    samples={n:[] for n in names}
    for _ in range(11):
        order=list(names);rs.shuffle(order)
        for n in order:
            w,u,s,r=map(float,subprocess.check_output([p/'measure',p/(n+'-codec'),'check',fs]).split())
            samples[n].append([w,u+s,r])
    print(json.dumps({'case':mode,'columns':['wall_ms','cpu_ms','peak_RSS_KiB'],
        'median':{n:[round(statistics.median(x),3) for x in zip(*s)] for n,s in samples.items()},
        'samples':samples}),flush=True)
