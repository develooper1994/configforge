import csv, hashlib, json, os, pathlib, random, statistics, subprocess, sys
root=pathlib.Path(sys.argv[1]).resolve()
path=pathlib.Path(sys.argv[2])
if hasattr(os,"sched_getaffinity"):
    cpu=min(os.sched_getaffinity(0))
    os.sched_setaffinity(0,{cpu})
    print("cpu",cpu,flush=True)
with path.open("w",newline="") as fp:
    w=csv.writer(fp,delimiter="\t")
    w.writerow(["sources","keys","seed","reps","lane","cpu_us","bytes","sha256"])
    for sources,keys,reps in ((1,32,300),(1,1024,38),(8,1024,38),(16,1024,38),(16,2048,24)):
        ratio=[]; noise=[]
        for i in range(12):
            seed=71073+i*197
            orders=("A","L","B","R","B","R","A","L") if i%2==0 else ("B","R","A","L","A","L","B","R")
            observed={}; ref=None
            for lane in orders:
                side="new" if lane=="B" else "base"
                cp=subprocess.run([str(root/side/"probe"),str(keys),str(sources),str(reps),str(seed)],capture_output=True,check=True)
                us,data,_=map(int,cp.stderr.split())
                if ref is None:
                    ref=cp.stdout
                    assert len(ref)==data
                    parsed=[json.loads(l) for l in ref.splitlines()]
                    assert len(parsed)==keys and all(row["change"]=="value" and row["from"]["source"].startswith("src_") for row in parsed)
                    assert len({row["from"]["source"] for row in parsed})==sources
                elif cp.stdout!=ref:
                    raise RuntimeError((sources,keys,seed,lane))
                observed[lane]=observed.get(lane,0)+us
                w.writerow([sources,keys,seed,reps,lane,us,data,hashlib.sha256(cp.stdout).hexdigest()])
            ratio.append((observed["B"]/observed["A"]-1)*100)
            noise.append((observed["R"]/observed["L"]-1)*100)
        print(sources,keys,"AB",round(statistics.median(ratio),2),"AA",round(statistics.median(noise),2),"AA abs",round(statistics.median(map(abs,noise)),2),"wins",sum(x<0 for x in ratio),flush=True)
