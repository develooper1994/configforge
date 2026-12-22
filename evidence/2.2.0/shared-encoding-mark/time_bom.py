"""Paired process CPU measurements for recoding and configured loading."""
import csv
import os
from pathlib import Path
import random
import resource
import statistics
import subprocess

rng = random.Random(697281)
lanes = ("base", "new")
codec = [Path("b"+n+"/tools/bin/configforge-codec").resolve() for n in lanes]
loader = [Path("probe-"+n).resolve() for n in lanes]
work=Path("bom-perf-fixtures").resolve()
work.mkdir(exist_ok=True)
if hasattr(os, "sched_setaffinity"):
    os.sched_setaffinity(0, {max(os.sched_getaffinity(0))})
cases = []
for seed in (981731, 187117, 492112):
    r = random.Random(seed)
    for n in (16, 12000):
        variant = f"{seed}-{n}.json"
        value = "Türkçe" + "".join(r.choice("abcdeföıü") for _ in range(n))
        (work/variant).write_bytes(b"\xff\xfe"+ ('{"key":"'+value+'"}').encode("utf-16le"))
        cases.append((seed, n, "recode", codec, ["recode", variant]))
        cases.append((seed, n, "source", loader, [variant, "json", "auto"]))


def run(exe, args):
    a = resource.getrusage(resource.RUSAGE_CHILDREN)
    p = subprocess.run([exe, *args], cwd=work, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, check=False)
    b = resource.getrusage(resource.RUSAGE_CHILDREN)
    assert p.returncode == 0
    return round(1e6 * ((b.ru_utime - a.ru_utime) + (b.ru_stime - a.ru_stime)))


stats = {}
for _, _, _, exe, args in cases:
    for v in exe:
        run(v, args)
with open("bom-timings.csv", "w", newline="") as f:
    w=csv.writer(f, lineterminator="\n")
    w.writerow(("seed","text_chars","work","iteration","variant","cpu_us"))
    for rep in range(25):
        rng.shuffle(cases)
        for seed, n, name, exe, args in cases:
            order = [0, 1, 2]
            rng.shuffle(order)
            t = {}
            for variant in order:
                t[variant] = run(exe[variant==2], args)
                w.writerow((seed,n,name,rep,variant,t[variant]))
            stats.setdefault((name,n,seed),[]).append(
                ((t[2]-t[0])/t[0]*100,(t[1]-t[0])/t[0]*100))
for key, rows in sorted(stats.items()):
    print(*key, *(round(statistics.median(vals),2) for vals in zip(*rows)))
