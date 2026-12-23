"""Paired native reload control: A/B with identical-executable A/A interleaved."""
import csv
import json
import os
import pathlib
import random
import statistics
import subprocess
import sys
import tempfile

root = pathlib.Path(sys.argv[1]).resolve()
output = pathlib.Path(sys.argv[2])
seeds = int(sys.argv[3]) if len(sys.argv)>3 else 16
if hasattr(os, "sched_getaffinity"):
    pinned = min(os.sched_getaffinity(0))
    os.sched_setaffinity(0, {pinned})
    print(f"affinity={sorted(os.sched_getaffinity(0))}", flush=True)
else:
    print("affinity not set", flush=True)

def encode(rows, fmt):
    if fmt == "json":
        return json.dumps(dict(rows), ensure_ascii=True, separators=(",",":"))
    return "\n".join(f"{k} = "+(json.dumps(v) if fmt=="toml" else v) for k,v in rows)

def median(xs):
    return round(statistics.median(xs), 2)

workloads = [(f, n) for f in ("ini","json","toml") for n in (24,4096)]
workloads.extend([("ini",256),("ini",1024)])
fields = ["seed","format","generated_keys","repetitions_per_process","slot",
          "binary","digest","untouched_cpu_us","rejected_rewrite_cpu_us","changed_cpu_us"]
scores = {}
with tempfile.TemporaryDirectory(dir=root) as temp, output.open("w",newline="") as fp:
    cwd = pathlib.Path(temp)
    w = csv.writer(fp, delimiter="\t")
    w.writerow(fields)
    for stage, (fmt, n) in enumerate(workloads):
        diffs = []
        for i in range(seeds):
            seed = 41077+i*109
            rng = random.Random(seed)
            rows = [(f"key{k:05}", f"v{rng.getrandbits(32):08x}"*rng.randint(1,9)) for k in range(n)]
            rng.shuffle(rows)
            for name,value,padding in (("a","safe",0),("b","blocked",0),("b2","blocked",7),("c","applied",0)):
                (cwd/name).write_text(encode([("mode",value),*rows],fmt)+" "*padding+"\n", encoding="ascii")
            rounds = 31 if n<=256 else 12 if n<4096 else 5
            rotations = [
              ["A", "B", "B", "A"], ["B", "A", "A", "B"],
              ["A", "B", "B", "A"], ["B", "A", "A", "B"],
            ]
            split = [0,1,0,1] if (i//2+stage)%2==0 else [1,0,1,0]
            buckets = [iter(rotations[i%4]),iter(["L","R","R","L"] if (i+stage)%2==0 else ["R","L","L","R"])]
            measure = {k:[] for k in "ABLR"}
            digests = set()
            for slot, bucket in enumerate(split+split):
                lane = next(buckets[bucket])
                impl = "new" if lane=="B" else "base"
                cp=subprocess.run([str(root/impl/"probe"),"live."+fmt,str(rounds)],cwd=cwd,text=True,capture_output=True,check=True)
                digest,unused,clocks=cp.stdout.strip().split()
                vals=list(map(int,clocks.split(",")))
                digests.add(digest)
                measure[lane].append(vals)
                w.writerow([seed,fmt,n,rounds,slot,lane,digest,*vals])
            assert len(digests)==1 and all(len(x)==2 for x in measure.values())
            sums={k:[sum(d) for d in zip(*v)] for k,v in measure.items()}
            ab=100.0*(sums["B"][2]/sums["A"][2]-1)
            aa=100.0*(sums["R"][2]/sums["L"][2]-1)
            other=100.0*(sums["B"][1]/sums["A"][1]-1)
            diffs.append((ab,aa,other))
            fp.flush()
        scores[(fmt,n)]=diffs
        print(fmt,n,"A/B",median([x[0] for x in diffs]),"A/A",median([x[1] for x in diffs]),
              "A/A MAD about zero",median([abs(x[1]) for x in diffs]),
              "rewrite control",median([x[2] for x in diffs]),
              "AB wins",sum(x[0]<0 for x in diffs),flush=True)
