import sys, csv, hashlib, json, os, random, resource, statistics, subprocess
from pathlib import Path
paths = [Path(d).resolve() / "tools/bin/configforge-codec" for d in ("bbase", sys.argv[1])]
Path("fixtures-"+sys.argv[1]).mkdir(exist_ok=True)
if hasattr(os, "sched_setaffinity"):
    os.sched_setaffinity(0, {min(os.sched_getaffinity(0))})
cases = []
for seed in (192039, 982813, 1985423):
    rng=random.Random(seed)
    for fmt in ("toml","ini"):
        for kind,n in (("tiny",12),("keys",4000),("sections",4000),("text",4000),("large",15000)):
            p=Path("fixtures-"+sys.argv[1])/f"{seed}-{fmt}-{kind}.{fmt}"
            def line(i):
                key = f"key_{rng.getrandbits(44):011x}_{i}"
                if kind=="text":
                    val = "abcdefgh0123456" * rng.randint(4,9) + " text"
                    if fmt=="toml":
                        val += '\\t\\"quoted\\"'
                    return f'{key} = "{val}"\n'
                val=rng.randint(-9000000,9000000)
                if fmt=="toml" and i%7==0:
                    return f'{key} = [ {val}, true, "{val}" ]\n'
                return f'{key} = {val}\n'
            with p.open("w") as f:
                for i in range(n):
                    if kind=="sections" and i % 12 == 0:
                        f.write(f"\n[section_{i}]\n")
                    f.write(line(i))
            for compact in (False,True):
                args=["convert",str(p),"--to",fmt]+(["--compact"] if compact else [])
                cases.append((seed,fmt,kind,int(compact),args,True))
            cases.append((seed,fmt,kind,False,["check",str(p)],False))
rng=random.Random(234216)
parity=0
def run(i,args):
    p=subprocess.run([str(paths[i]),*args],capture_output=True)
    return p.returncode,p.stdout,p.stderr
for seed,fmt,kind,compact,args,timed in cases:
    a,b=run(0,args),run(1,args)
    assert a==b and a[0]==0,(args,a[0],a[2][:500],b[0],b[2][:500])
    parity+=1
for fmt in ("ini","toml"):
    p=Path("fixtures-"+sys.argv[1])/("varied."+fmt)
    f1=['x = 42\n','x = "plain # text"\n','x = [1, "a", false]\n','x = { one = 1, two = "a" }\n','[nest.inner]\n"quoted.key" = 1\n','[nest]\n[[nest.arr]]\nz = 3\n','[nest]\n[nest.inner]\na=2\n','[broken\n','x = "unclosed\n','x=\n','[x]\n[x]\n','x = 1\nx = 2\n','x = "γ ί"\n']
    corpus=f1+[f'[{"s"*n}]\nx = 1\n' for n in (63,127,254,255,256,257)]
    for j in range(180):
        doc=rng.choice(corpus)
        if j%3==0:
            doc=doc.replace("\n","\r\n")
        if j%4==0:
            doc=doc.rstrip("\r\n")
        if j%5==0:
            doc=doc.replace("x","variant_"+str(j))
        p.write_bytes(doc.encode())
        for args in (["check",str(p)],["convert",str(p),"--to",fmt],["convert",str(p),"--to",fmt,"--compact"]):
            assert run(0,args)==run(1,args),args
            parity+=1
print("result/error comparisons",parity,flush=True)

def measure(i,args):
    a=resource.getrusage(resource.RUSAGE_CHILDREN)
    p=subprocess.run([str(paths[i]),*args],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    b=resource.getrusage(resource.RUSAGE_CHILDREN)
    assert p.returncode==0
    return (b.ru_utime+b.ru_stime-a.ru_utime-a.ru_stime)*1e6

tc=[x for x in cases if x[-1]]
for x in tc:
    for i in (0,1):
        measure(i,x[-2])
with open("timings-"+sys.argv[1]+".csv","w",newline="") as f:
    w=csv.writer(f, lineterminator="\n")
    w.writerow(("seed","format","kind","compact","rep","implementation","cpu_us","position"))
    for r in range(15):
        rng.shuffle(tc)
        for seed,fmt,kind,compact,args,_ in tc:
            group=[0,1,2]
            rng.shuffle(group)
            for pos,g in enumerate(group):
                us=measure(1 if g==2 else 0,args)
                w.writerow((seed,fmt,kind,compact,r,g,round(us),pos))
groups={}
for row in csv.DictReader(open("timings-"+sys.argv[1]+".csv")):
    k=tuple(row[x] for x in ("format","kind","compact","seed"))
    groups.setdefault(k,{}).setdefault(row["rep"],{})[row["implementation"]]=float(row["cpu_us"])
roll={}
for k,rs in sorted(groups.items()):
    ab=statistics.median((r["2"]-r["0"])/r["0"]*100 for r in rs.values())
    aa=statistics.median((r["1"]-r["0"])/r["0"]*100 for r in rs.values())
    roll.setdefault(k[:-1],[]).append((round(ab,2),round(aa,2)))
for k,v in roll.items(): print(*k,v)
