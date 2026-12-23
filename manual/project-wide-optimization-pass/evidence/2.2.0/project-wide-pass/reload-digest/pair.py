import json, pathlib, subprocess, sys, random, statistics, tempfile, os
root=pathlib.Path(sys.argv[1]).resolve()
out=pathlib.Path(sys.argv[2]); rounds=int(sys.argv[3])
def encode(rows, fmt):
    if fmt == "json":
        return json.dumps(dict(rows), ensure_ascii=True, separators=(",",":"))
    return "\n".join(f"{k} = "+(json.dumps(v) if fmt=="toml" else v) for k,v in rows)
raw=[]
with tempfile.TemporaryDirectory(dir=root) as tmp:
    w=pathlib.Path(tmp)
    for cohort,start in [("pilot",1134),("holdout",12199)]:
        for offset in range(12):
            seed=start+offset
            for fmt in ("ini","json","toml"):
                for size in (24,4096):
                    rng=random.Random(seed)
                    vv=[(f"key{k:05}", f"v{rng.getrandbits(32):08x}"*rng.randint(1,9)) for k in range(size)]
                    rng.shuffle(vv)
                    for p,v,extra in (("a","safe",0),("b","blocked",0),("b2","blocked",7),("c","applied",0)):
                        (w/p).write_text(encode([("mode",v),*vv],fmt)+" "*extra+"\n",encoding="ascii")
                    work={}
                    for who in (("base","new") if offset%2==0 else ("new","base")):
                        cp=subprocess.run([str(root/who/"probe"),"live."+fmt,str(rounds)],cwd=w,text=True,capture_output=True,check=True)
                        check,counts,cpu=cp.stdout.strip().split()
                        work[who]={"digest":check,"count":counts,"cpu":[int(x) for x in cpu.split(",")]}
                    assert work["base"]["digest"]==work["new"]["digest"],(seed,fmt,size,work)
                    raw.append({"cohort":cohort,"seed":seed,"format":fmt,"count":size,**work})
out.write_text(json.dumps(raw,indent=2)+"\n")
for c in ("pilot","holdout"):
    for f in ("ini","json","toml"):
        for sz in (24,4096):
            sub=[r for r in raw if (r["cohort"],r["format"],r["count"])==(c,f,sz)]
            print(c,f,sz,*[round(statistics.median((r["new"]["cpu"][i]/r["base"]["cpu"][i]-1)*100 for r in sub if r["base"]["cpu"][i]),2) for i in range(3)])
