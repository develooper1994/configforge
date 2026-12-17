"""Use the same inputs and validation in the control, shared and narrower builds."""
import csv, os, random, resource, statistics, subprocess
from pathlib import Path

where = Path("isolate-fixtures")
where.mkdir(exist_ok=True)
if hasattr(os, "sched_setaffinity"):
    os.sched_setaffinity(0, {max(os.sched_getaffinity(0))})
paths = [Path(d).resolve() / "tools/bin/configforge-codec"
         for d in ("bbase", "bbase", "bslim", "bnarrow")]
rng = random.Random(739287)
cases = []
for seed in (781199, 641183, 827091):
    r = random.Random(seed)
    for kind in ("tiny-ini", "section-ini", "tiny-toml", "section-toml"):
        fmt = kind.rsplit("-", 1)[-1]
        p = where / f"{seed}-{kind}.{fmt}"
        n = 12 if kind.startswith("tiny") else 4500
        lines = []
        for j in range(n):
            if kind.startswith("section") and j % 30 == 0:
                lines.append(f"[section_{j}]")
            key = f"key_{r.randrange(10**11)}_{j}"
            value = r.randint(-999999,999999)
            lines.append(f"{key} = {value}")
        p.write_text("\n".join(lines)+"\n", encoding="utf-8")
        args = ["convert", str(p), "--to", fmt, "--compact"]
        runs = [subprocess.run([binpath,*args],capture_output=True,check=False)
                for binpath in (paths[0],paths[2],paths[3])]
        a = runs[0]
        assert a.returncode==0 and all((x.returncode,x.stdout,x.stderr)==
            (a.returncode,a.stdout,a.stderr) for x in runs)
        cases.append((kind,seed,args))
print("Three-build exact parity:",len(cases),flush=True)

def cpu(i,args):
    a=resource.getrusage(resource.RUSAGE_CHILDREN)
    x=subprocess.run([paths[i],*args],stdout=subprocess.DEVNULL,
                     stderr=subprocess.DEVNULL,check=False)
    b=resource.getrusage(resource.RUSAGE_CHILDREN)
    assert x.returncode==0
    return (b.ru_utime+b.ru_stime-a.ru_utime-a.ru_stime)*1e6

groups={}
with open("ini-isolation.csv","w",newline="") as f:
    w=csv.writer(f,lineterminator="\n")
    w.writerow(("case","seed","round","variant","cpu_us"))
    for j in range(37):
        rng.shuffle(cases)
        for k,s,args in cases:
            order=[0,1,2,3]
            rng.shuffle(order)
            values={}
            for i in order:
                values[i]=cpu(i,args)
                w.writerow((k,s,j,i,round(values[i])))
            groups.setdefault((k,s),[]).append(tuple(
                (values[i]-values[0])*100/values[0] for i in (2,3,1)
            ))
for k, g in sorted(groups.items()):
    print(*k, *(round(statistics.median(i),2) for i in zip(*g)))
