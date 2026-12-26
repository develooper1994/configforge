#!/usr/bin/env python3
"""The documents that ConfigForge is worst at, kept in bench/hard.json.

    hard.py --add <full results>   add what the results show, rewrite bench/hard.json
    hard.py --list                 print the list, hardest first

A document is hard when another library reads it faster at 16 MiB; one that refuses
what ConfigForge reads has only given up sooner. Once in the list
it stays, faster or not: `ratio` is ConfigForge's speed over the best other's in the
last results, `worst` the lowest that any results had. So a change to a reader is
tried on what was hard for the one before it:

    run.py --scope full --hard --sizes 16 --build <dir> --cfbench <cf_bench>

The bytes are not kept: `cf_bench --emit-docs` makes the same ones from the name.

Python 3 standard library only.
"""

import argparse
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
HARD_JSON = os.path.normpath(os.path.join(HERE, "..", "..", "bench", "hard.json"))
OWN = "configforge"


def load(path=HARD_JSON):
    if not os.path.exists(path):
        return {"documents": []}
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def names(path=HARD_JSON):
    """The (format, document) pairs of the list."""
    return {(d["format"], d["doc"]) for d in load(path)["documents"]}


def add(kept, results):
    """The list after `results`: what was kept, with new ratios, and what is new."""
    speeds = {}
    for c in results["cells"]:
        if c["mode"] == "speed" and c["size_mib"] == 16 and c.get("mib_s"):
            speeds.setdefault((c["format"], c["doc"]), {})[c["lib"]] = (c["mib_s"], c.get("accepted"))
    by = {(d["format"], d["doc"]): d for d in kept["documents"]}
    for key, libs in speeds.items():
        ours, read = libs.get(OWN, (0, None))
        others = {lib: v for lib, (v, a) in libs.items() if lib != OWN and a == read}
        if not ours or not others:
            continue
        best = max(sorted(others), key=others.get)
        ratio = round(ours / others[best], 2)
        if key not in by and ratio >= 1:
            continue
        worst = min(ratio, by.get(key, {}).get("worst", ratio))
        by[key] = {
            "format": key[0],
            "doc": key[1],
            "best": best,
            "ratio": ratio,
            "worst": worst,
            "commit": results["commit"][:8],
        }
    return {"documents": sorted(by.values(), key=lambda d: (d["worst"], d["format"], d["doc"]))}


def main(argv):
    ap = argparse.ArgumentParser(description="The documents ConfigForge is worst at.")
    ap.add_argument("--add", metavar="RESULTS")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--file", default=HARD_JSON)
    args = ap.parse_args(argv)
    if args.add:
        with open(args.add, encoding="utf-8") as f:
            results = json.load(f)
        kept = add(load(args.file), results)
        with open(args.file, "w", encoding="utf-8", newline="\n") as f:
            json.dump(kept, f, indent=1)
            f.write("\n")
    if args.list or not args.add:
        for d in load(args.file)["documents"]:
            print("%-5s %-15s %5.2f of %-18s worst %.2f"
                  % (d["format"], d["doc"], d["ratio"], d["best"], d["worst"]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
