"""Measure the same CLI checkout with and without its discard-only option."""
import argparse
import csv
import json
import os
from pathlib import Path
import random
import statistics
import subprocess
import tempfile


def fixtures(work, rng, kind):
    if kind == "tiny":
        files = [work / f"{i}.json" for i in range(64)]
        for f in files:
            f.write_text(json.dumps({"a": rng.randint(-100000, 100000), "b": "short"}))
        return files
    f = work / "sample.json"
    if kind == "numbers":
        obj = {str(i): rng.randint(-(2**61), 2**61) for i in range(16000)}
    else:
        tokens = ("abcdEFGH", "é\n\"\\𝄞", "abcefg9é")[("plain", "escaped", "mixed").index(kind)]
        obj = {f"f{i}": "".join(rng.choices(tokens, k=2048)) for i in range(192)}
        if kind == "mixed":
            obj["numbers"] = [rng.randrange(10**16) for _ in range(12000)]
    f.write_text(json.dumps(obj, ensure_ascii=(kind == "escaped")), encoding="utf-8")
    return [f]


def observe(launcher, args):
    q = subprocess.run([launcher, *args], check=True, capture_output=True, text=True, timeout=20)
    wall, user, sys, rss = map(float, q.stdout.split())
    return wall, user + sys, int(rss)


def run(off, on, measure, output):
    os.sched_setaffinity(0, {min(os.sched_getaffinity(0))})
    with tempfile.TemporaryDirectory() as d, open(output, "w", newline="") as file:
        writer = csv.writer(file, lineterminator="\n")
        writer.writerow(("seed", "cohort", "trial", "lane", "input_bytes", "wall_ms", "cpu_ms",
                         "peak_rss_kib"))
        for seed in (538291, 1139342):
            rng = random.Random(seed)
            for kind in ("plain", "escaped", "mixed", "numbers", "tiny"):
                triples = []
                for i in range(-1, 23):
                    paths = fixtures(Path(d), rng, kind)
                    size = sum(p.stat().st_size for p in paths)
                    args = ["check", "--as", "json", *map(str, paths)]
                    outs = [subprocess.run([p, *args], capture_output=True, check=True,
                                           timeout=20) for p in (off, on)]
                    assert (outs[0].stdout, outs[0].stderr) == (outs[1].stdout, outs[1].stderr)
                    if i < 0:
                        continue
                    lanes = [("OFF", off), ("A/A", off), ("ON", on)]
                    rng.shuffle(lanes)
                    triple = {}
                    for lane, exe in lanes:
                        wall, cpu, rss = observe(measure, [exe, *args])
                        writer.writerow((seed, kind, i, lane, size, wall, cpu, rss))
                        triple[lane] = (cpu, rss)
                    triples.append(triple)
                print(seed, kind, {lane: [round(statistics.median(x[lane][0] for x in triples), 3),
                                           statistics.median(x[lane][1] for x in triples)]
                                   for lane in ("OFF", "A/A", "ON")}, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for name in ("off", "on", "launcher", "output"):
        parser.add_argument(name)
    args = parser.parse_args()
    run(Path(args.off).resolve(), Path(args.on).resolve(), Path(args.launcher).resolve(), args.output)
