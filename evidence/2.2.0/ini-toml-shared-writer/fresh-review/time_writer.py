"""Paired CPU timing for the public encoder callback path, without decoding."""
import csv
import os
from pathlib import Path
import random
import resource
import statistics
import subprocess

R = random.Random(194012)
paths = [Path(f"writer-{n}").resolve() for n in ("base", "cand")]
if hasattr(os, "sched_setaffinity"):
    os.sched_setaffinity(0, {max(os.sched_getaffinity(0))})
fixtures = [
    (f, k, c, s, [f, n, rep, c, section, s])
    for f in ("ini", "toml")
    for k, n, rep, section in (("tiny", "12", "3200", "0"),
                               ("sections", "4096", "24", "1"))
    for c in ("0", "1")
    for s in ("198303", "480013", "938411")
]
for f, k, c, seed, args in fixtures:
    a = subprocess.check_output([paths[0], *args], stderr=subprocess.PIPE)
    b = subprocess.check_output([paths[1], *args], stderr=subprocess.PIPE)
    assert a == b, (f, k, c, seed, a, b)
print("Matching total length and full final buffer digest:",len(fixtures),flush=True)


def cpu(exe, args):
    before = resource.getrusage(resource.RUSAGE_CHILDREN)
    r = subprocess.run([exe, *args], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       check=False)
    after = resource.getrusage(resource.RUSAGE_CHILDREN)
    assert r.returncode == 0
    return round(1e6 * (after.ru_utime + after.ru_stime - before.ru_utime - before.ru_stime))

groups = {}
with open("writer-timings.csv", "w", newline="") as f:
    w = csv.writer(f, lineterminator="\n")
    w.writerow(("format","workload","compact","seed","round","variant","cpu_us"))
    for i in range(19):
        R.shuffle(fixtures)
        for fmt, kind, compact, seed, args in fixtures:
            order = [0,1,2]
            R.shuffle(order)
            us = {}
            for v in order:
                us[v] = cpu(paths[v==2], args)
                w.writerow((fmt,kind,compact,seed,i,v,us[v]))
            groups.setdefault((fmt,kind,compact,seed),[]).append(
                ((us[2]-us[0])*100/us[0], (us[1]-us[0])*100/us[0]))
for k, g in sorted(groups.items()):
    print(*k, *(round(statistics.median(x),2) for x in zip(*g)))
