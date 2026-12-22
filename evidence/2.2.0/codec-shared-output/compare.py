import sys
import csv
import json
import os
from pathlib import Path
import random
import resource
import statistics
import subprocess

exe = [Path("b"+lane+"/tools/bin/configforge-codec").resolve() for lane in ("base", sys.argv[1])]
rng = random.Random(319822)
if hasattr(os, "sched_setaffinity"):
    os.sched_setaffinity(0, {max(os.sched_getaffinity(0))})
root = Path("cases-"+sys.argv[1]).resolve()
root.mkdir(exist_ok=True)


def run(i, args, cwd, stdout=None):
    r = subprocess.run([exe[i], *args], cwd=cwd, stderr=subprocess.PIPE,
                       stdout=subprocess.PIPE if stdout is None else stdout, check=False)
    return r.returncode, r.stdout, r.stderr


def compare(cwd, args, path=None, full=False):
    results = []
    for i in range(2):
        p = cwd / path if path is not None else None
        if p is not None:
            p.unlink(missing_ok=True)
        if full:
            with open("/dev/full", "wb", buffering=0) as stream:
                r = run(i, args, cwd, stream)
        else:
            r = run(i, args, cwd)
        results.append((r, p.read_bytes() if p is not None and p.is_file() else None))
    assert results[0] == results[1], (args, results[0][0][:1], results[1][0][:1])
    return results[0][0][0]


n = 0
for j in range(48):
    p = root / str(j)
    p.mkdir(exist_ok=True)
    doc = {f"key_{i}": f"val_{rng.getrandbits(32)}" for i in range([0, 2, 12, 260][j % 4])}
    (p / "source.json").write_text(json.dumps(doc), encoding="utf-8")
    (p / "source.txt").write_bytes(bytes(rng.choice(tuple(range(32, 127)) + (231, 246))
                                         for _ in range([0, 4, 99, 16000][j % 4])))
    for cmd, args in (("convert", ["source.json", "--to", "json"]),
                      ("format", ["source.json", "--compact"]),
                      ("recode", ["source.txt", "--from", "windows-1254"])):
        assert compare(p, [cmd, *args]) == 0
        n += 1
        assert compare(p, [cmd, *args, "--out", "output.dat"], "output.dat") == 0
        n += 1
        assert compare(p, [cmd, *args, "--out", "missing/output.dat"]) == 2
        n += 1
        if j % 4 != 0 and Path("/dev/full").exists():
            assert compare(p, [cmd, *args], full=True) == 2
            n += 1
print("Exact triples/output-file comparisons:", n, flush=True)

# Time identical end-to-end work with two baseline copies as noise control.
samples = {}
with open("timings-"+sys.argv[1]+".csv", "w", newline="") as f:
    out = csv.writer(f, lineterminator="\n")
    out.writerow(("workload", "seed", "trial", "variant", "cpu_us"))
    for seed in (528751, 971381, 137192):
        rng.seed(seed)
        p = root / str(seed)
        p.mkdir(exist_ok=True)
        for nkey in (8, 4000):
            doc = {f"k_{i}": f"v_{rng.getrandbits(40)}" for i in range(nkey)}
            (p / f"case{nkey}.json").write_text(json.dumps(doc), encoding="utf-8")
        for nbyte in (64, 1048576):
            (p / f"latin{nbyte}.txt").write_bytes(bytes(rng.choice((32, 41, 231, 246, 90))
                                                       for _ in range(nbyte)))
        args = {
            "convert-small": ["convert", "case8.json", "--to", "json"],
            "convert-large": ["convert", "case4000.json", "--to", "json"],
            "recode-small": ["recode", "latin64.txt", "--from", "windows-1254"],
            "recode-large": ["recode", "latin1048576.txt", "--from", "windows-1254"],
        }
        for command in args.values():
            for v in exe:
                assert subprocess.run([v, *command], cwd=p, stdout=subprocess.DEVNULL,
                                      stderr=subprocess.DEVNULL, check=False).returncode == 0
        for trial in range(37):
            for name, command in args.items():
                order = [0, 1, 2]
                rng.shuffle(order)
                d = {}
                for variant in order:
                    a = resource.getrusage(resource.RUSAGE_CHILDREN)
                    r = subprocess.run([exe[variant == 2], *command], cwd=p,
                                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                       check=False)
                    b = resource.getrusage(resource.RUSAGE_CHILDREN)
                    assert r.returncode == 0
                    us = round((b.ru_utime + b.ru_stime - a.ru_utime - a.ru_stime) * 1_000_000)
                    d[variant] = us
                    out.writerow((name, seed, trial, variant, us))
                samples.setdefault((name, seed), []).append(
                    tuple((d[i] - d[0]) / d[0] * 100 for i in (2, 1))
                )
for key, rows in sorted(samples.items()):
    print(*key, *(round(statistics.median(values), 2) for values in zip(*rows)))
