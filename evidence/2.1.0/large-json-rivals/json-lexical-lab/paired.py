"""Structural scanner CPU only, not a full parser or codec speed claim."""
import hashlib
import json
import os
import random
import statistics
import subprocess
from pathlib import Path
core = max(os.sched_getaffinity(0))
results = {}
for shape in ("long_string", "dense_structure", "tiny"):
    rows = []
    for trial in range(9):
        r = random.Random(199431 + trial * 7919)
        if shape == "long_string":
            d = {"data": ["".join(r.choices("abcdefghijklmnopqrstuvw0123456789", k=8192)) for _ in range(64)]}
        elif shape == "dense_structure":
            d = {"data": [[r.randrange(10000000), "a", {"k": i}] for i in range(20000)]}
        else:
            d = {"data": [r.randrange(10000000), "a", {"k": 1}], "u": "b"}
        data = json.dumps(d,separators=(",",":")).encode()
        Path("input.json").write_bytes(data)
        modes = ["scalar", "avx2"]
        r.shuffle(modes)
        per = {}
        for mode in modes:
            cpu, n, _ = subprocess.check_output(
                ["taskset","-c",str(core),"./lexical","--bench",mode,"input.json"],text=True).split()
            per[mode] = float(cpu)/int(n)
        rows.append({"sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data),
                     "order": modes, "cpu_seconds_per_document": per,
                     "delta_percent": 100*(per["avx2"]/per["scalar"]-1)})
    results[shape] = {"median_percent": statistics.median(row["delta_percent"] for row in rows), "pairs": rows}
Path("timing.json").write_text(json.dumps({"core":core,"results":results},indent=2)+"\n")
print({shape: round(row["median_percent"],2) for shape,row in results.items()})
