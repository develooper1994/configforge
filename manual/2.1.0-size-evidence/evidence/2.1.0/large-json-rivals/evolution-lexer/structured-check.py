"""Raw published fixtures + fresh non-numeric-heavy validation; secondary CLI scope."""
import hashlib,json,os,random,secrets,statistics,subprocess
from pathlib import Path
p=Path.cwd(); modes=['shared','ready','strictspace','combined','localcolumn','yy','simd','rapid']
rng=random.Random(secrets.randbits(128))
os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
def invoke(v, file):
    a=subprocess.run([p/(v+'-codec'),'check',file],capture_output=True,timeout=25)
    return a.returncode,a.stdout,a.stderr
def timing(v,file):
    a=subprocess.check_output([p/'measure',p/(v+'-codec'),'check',file],text=True,timeout=25)
    wall,u,sys,mem=map(float,a.split())
    return [wall,u+sys,mem]
for case in ('vendor-menu','vendor-webapp','structured-text','nested-objects'):
    records=[]
    for i in range(9):
        seed=rng.getrandbits(64)
        r=random.Random(seed)
        if case.startswith('vendor'):
            name=case.split('-',1)[1]
            f=p/'rival/rapid/bin/data'/(name+'.json'); raw=f.read_bytes()
        else:
            f=p/'structured.json'
            pool='abcdef0123456éαا日本🧪 " \\ \t'
            if case=='structured-text':
                doc={'items':[{'name':''.join(r.choices(pool,k=r.randrange(12,100))),
                               'n':r.randrange(-300000,300000),'ok':r.choice([True,False,None])}
                              for j in range(6000)]}
            else:
                doc={'widgets':[{'name':str(j),'state':[{"x":r.randrange(0,3000),"active":r.random()<.4}]}
                                 for j in range(7500)]}
            raw=json.dumps(doc,ensure_ascii=bool(i%2),indent=(2 if i%3==0 else None),separators=None if i%3==0 else (',',':')).encode()
            f.write_bytes(raw)
        base=invoke('shared',f)
        assert base[0]==0,(case,base)
        assert all(invoke(v,f)==base for v in modes),(case,[invoke(v,f)[0] for v in modes])
        order=modes[:];r.shuffle(order)
        d={v:timing(v,f) for v in order};records.append(d)
        print(json.dumps(dict(stage='trial',case=case,trial=i,sha256=hashlib.sha256(raw).hexdigest(),seed=hex(seed),bytes=len(raw),samples=d)),flush=True)
    print(json.dumps(dict(stage='summary',case=case,ms_kib={v:[round(statistics.median(x),5) for x in zip(*[d[v] for d in records])] for v in modes})),flush=True)
