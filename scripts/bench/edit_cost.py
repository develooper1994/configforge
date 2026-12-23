"""`configforge combine` and `split`, measured against `codec convert` (C-43).

usage: python3 scripts/bench/edit_cost.py --bin <directory> [--runs 15] [--seed 43]
           [--json <file>]

--bin holds configforge-codec of a release build. The documents are made from the
seed. Each command's output is read back as JSON and held to the document it must
be before any figure is taken; a difference is exit 1. Then every command runs once
a round, in an order shuffled for each: what a noisy machine does falls on all of
them. `convert` is there twice, as the control: how far the two are apart is what
the machine says of itself. Needs GNU time. The table is on standard output,
and --json keeps every sample.
"""

import argparse
import json
import os
import random
import shutil
import subprocess
import sys
import tempfile
import time
from statistics import median

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import run


def table(rng, members):
    """One table of a document: texts, numbers, booleans and an array."""
    out = {}
    for i in range(members):
        kind = rng.randrange(4)
        out[f"key_{i}"] = (
            [rng.randrange(1000) for _ in range(4)]
            if kind == 0
            else rng.randrange(1 << 40)
            if kind == 1
            else bool(rng.randrange(2))
            if kind == 2
            else "".join(rng.choices("abcdefghij klmnop", k=rng.randrange(5, 40)))
        )
    return out


def document(rng, tables):
    return {f"table_{i}": table(rng, 20) for i in range(tables)}


def parts(doc, n):
    """`doc` in `n` documents that share one table of equal values."""
    names = list(doc)
    shared = names[0]
    out = [{shared: doc[shared]} for _ in range(n)]
    for i, name in enumerate(names[1:]):
        out[i % n][name] = doc[name]
    return out


def write(path, doc):
    with open(path, "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)
        f.write("\n")


def once(cmd, out):
    """(wall seconds, processor seconds) of a run that succeeds, its outputs'
    directory made anew."""
    shutil.rmtree(out, ignore_errors=True)
    os.mkdir(out)
    begin = time.perf_counter()
    with subprocess.Popen(
        cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
    ) as p:
        _, status, use = os.wait4(p.pid, 0)
        wall = time.perf_counter() - begin
        p.returncode = os.waitstatus_to_exitcode(status)
    if p.returncode != 0:
        sys.exit(f"edit_cost: exit {p.returncode}: {' '.join(cmd)[:200]}")
    return wall, use.ru_utime + use.ru_stime


def peak(cmd, work):
    """Peak KiB, by GNU time: a child of this program starts with its own peak."""
    note = os.path.join(work, "time.txt")
    once(["time", "-f", "%M", "-o", note, *cmd], os.path.join(work, "out"))
    with open(note, encoding="utf-8") as f:
        return int(f.read())


def read_all(paths):
    out = {}
    for p in paths:
        with open(p, encoding="utf-8") as f:
            for name, value in json.load(f).items():
                out.setdefault(name, value)
    return out


def cases(codec, work, seed):
    """(size, name, command, outputs, the document they make) for each."""
    rng = random.Random(seed)
    out = os.path.join(work, "out")
    one = os.path.join(out, "one.json")
    for size, tables, files in (("1 KiB", 2, 2), ("1 MiB", 1700, 64), ("8 MiB", 13500, 4)):
        doc = document(rng, tables)
        base = os.path.join(work, size.replace(" ", ""))
        os.mkdir(base)
        whole = os.path.join(base, "whole.json")
        write(whole, doc)
        given = []
        for i, part in enumerate(parts(doc, files)):
            given.append(os.path.join(base, f"part{i}.json"))
            write(given[-1], part)
        convert = [codec, "convert", whole, "--to", "json", "--out", one]
        cut = list(doc)[1]
        first = os.path.join(out, "part.json")
        split = [codec, "split", whole, "--part", f"/{cut}={first}", "--rest", one]
        yield size, "convert", convert, [one], doc
        yield size, "convert, again", convert, [one], doc
        yield size, f"combine, {files} files", [codec, "combine", *given, "--out", one], [
            one
        ], doc
        yield size, "split, 2 files", split, [one, first], doc


def main():
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("--bin", required=True)
    ap.add_argument("--runs", type=int, default=15)
    ap.add_argument("--seed", type=int, default=43)
    ap.add_argument("--json")
    a = ap.parse_args()
    codec = os.path.join(os.path.abspath(a.bin), "configforge-codec")
    rng = random.Random(a.seed)
    with tempfile.TemporaryDirectory(prefix="edit_cost.") as work:
        out = os.path.join(work, "out")
        rows = []
        for size, name, cmd, outputs, doc in cases(codec, work, a.seed):
            peak_kib = peak(cmd, work)
            if read_all(outputs) != doc:
                print(f"edit_cost: {size}, {name}: another document", file=sys.stderr)
                return 1
            rows.append(
                {
                    "size": size,
                    "name": name,
                    "cmd": cmd,
                    "written": sum(os.path.getsize(p) for p in outputs),
                    "peak_kib": peak_kib,
                    "samples": [],
                }
            )
        for _ in range(a.runs):
            for row in rng.sample(rows, len(rows)):
                row["samples"].append(once(row["cmd"], out))
    print("| Document | Command | Wall, ms | Processor, ms | Peak, KiB | Written |")
    print("|---|---|---|---|---|---|")
    for row in rows:
        wall, cpu = (median(s[i] for s in row["samples"]) for i in range(2))
        print(
            f"| {row['size']} | {row['name']} | {wall * 1000:.1f} | {cpu * 1000:.1f} "
            f"| {row['peak_kib']:,} | {row['written']:,} |"
        )
        del row["cmd"]
    if a.json:
        with open(a.json, "w", encoding="utf-8") as f:
            json.dump(
                {"schema": 1, "machine": run.machine(), "seed": a.seed, "rows": rows},
                f,
                indent=1,
            )
            f.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
