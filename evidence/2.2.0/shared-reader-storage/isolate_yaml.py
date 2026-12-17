"""Reduce process-start noise by checking batches of repeated warmed files."""
import csv
from pathlib import Path
import random
import resource
import statistics
import subprocess
import os

where=Path("batch-isolation").resolve()
where.mkdir(exist_ok=True)
paths=[Path(x).resolve() for x in ("bbase-xml/tools/bin/configforge-codec",
                                  "breader/tools/bin/configforge-codec",
                                  "bnarrow/tools/bin/configforge-codec")]
r=random.Random(360183)
if hasattr(os, "sched_setaffinity"):
    os.sched_setaffinity(0, {max(os.sched_getaffinity(0))})
cases = []
for seed in (287719, 421657, 890177):
    rng=random.Random(seed)
    for shape,n,batch in (("plain",2600,36),("anchors",1300,30),("json",8,160),
                          ("xml",8,160)):
        ext={"plain":"yaml","anchors":"yaml","json":"json","xml":"xml"}[shape]
        p=where/f"{seed}-{shape}.{ext}"
        data={f"name{j}":f"value{rng.randrange(10**9)}" for j in range(n)}
        if shape=="plain":
            doc="".join(f"{k}: {v}\n" for k,v in data.items())
        elif shape=="anchors":
            doc="base: &shared [alpha, beta, gamma, delta]\n"+"".join(
                f"{k}: *shared\n" for k in data)
        elif shape=="json":
            import json
            doc=json.dumps(data, ensure_ascii=True)
        else:
            doc="<doc>"+"".join(f"<{k}>{v}</{k}>" for k,v in data.items())+"</doc>"
        p.write_text(doc,encoding="utf-8")
        args=["check",*([str(p)]*batch)]
        a=subprocess.run([paths[0],*args],capture_output=True,check=False)
        for exe in paths[1:]:
            b=subprocess.run([exe,*args],capture_output=True,check=False)
            assert a.returncode==b.returncode==0 and a.stdout==b.stdout and a.stderr==b.stderr
        cases.append((shape,seed,args))
print("Exact batch parity",len(cases),flush=True)
def go(v,args):
    a=resource.getrusage(resource.RUSAGE_CHILDREN)
    r=subprocess.run([paths[0 if v < 2 else v - 1],*args],stdout=subprocess.DEVNULL,
                     stderr=subprocess.DEVNULL,check=False)
    b=resource.getrusage(resource.RUSAGE_CHILDREN)
    assert r.returncode==0
    return round((b.ru_utime+b.ru_stime-a.ru_utime-a.ru_stime)*1e6)
groups={}
with open("reader-isolation.csv","w",newline="") as f:
    w=csv.writer(f,lineterminator="\n")
    w.writerow(("case","seed","trial","variant","cpu_us"))
    for trial in range(25):
        r.shuffle(cases)
        for shape,seed,args in cases:
            order=[0,1,2,3]
            r.shuffle(order)
            d={}
            for v in order:
                d[v]=go(v,args)
                w.writerow((shape,seed,trial,v,d[v]))
            groups.setdefault((shape,seed),[]).append(((d[2]-d[0])/d[0]*100,
                                                      (d[3]-d[0])/d[0]*100,
                                                      (d[1]-d[0])/d[0]*100))
for k,v in sorted(groups.items()):
    print(*k,*(round(statistics.median(x),2) for x in zip(*v)))
