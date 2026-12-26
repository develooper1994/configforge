#!/usr/bin/env python3
"""The rivals' own test documents: who reads each, and who refuses it.

    python3 scripts/bench/accepts.py --exe build-cfb/cfb_compare --libs build-prof/libs
        [--format toml]... [--all]

Every .json, .toml, .yaml, .yml and .xml file in the libraries' trees
(scripts/bench/fetch.cmake) goes through each reader that cfb_compare has for
its format. One line for a document on which this library and a rival differ,
or, with --all, for every document; then the counts. The files are read where
they are and nothing is kept of them.

A difference is a question, not a fault: a configuration is an object at the
top, a DOCTYPE with an internal subset is refused, and a rival may check less.
Where several rivals agree against this library, find out why. Exit code 0;
1 when a reader crashed or did not end; 2 for unusable input.
"""

import argparse
import collections
import concurrent.futures
import json
import os
import shutil
import subprocess
import sys
import tempfile

FORMATS = {
    ".json": "json",
    ".toml": "toml",
    ".yaml": "yaml",
    ".yml": "yaml",
    ".xml": "xml",
}
OURS = "configforge"
LARGEST = 4 << 20
SECONDS = 20


def readers(exe):
    """The adapters of each format, this library's first."""
    out = subprocess.run(
        [exe, "--list"], capture_output=True, text=True, check=True
    ).stdout
    names = collections.defaultdict(list)
    for line in out.splitlines():
        try:
            row = json.loads(line)
        except ValueError:
            continue
        names[row["format"]].append(row["adapter"])
    return {
        f: sorted(n, key=lambda x: x != OURS) for f, n in names.items() if OURS in n
    }


def documents(root, wanted):
    """(format, path) of each document below `root`, sorted."""
    found = []
    for folder, _, files in os.walk(root):
        for name in files:
            kind = FORMATS.get(os.path.splitext(name)[1])
            path = os.path.join(folder, name)
            if (
                kind in wanted
                and os.path.isfile(path)
                and os.path.getsize(path) <= LARGEST
            ):
                found.append((kind, path))
    return sorted(found)


def verdict(code, out):
    """What one run of cfb_compare says: "yes", "no", or how it ended."""
    try:
        return "yes" if json.loads(out.strip().splitlines()[-1])["accepted"] else "no"
    except (IndexError, KeyError, ValueError):
        return f"exit {code}"


def ask(exe, lib, path):
    try:
        run = subprocess.run(
            [exe, "--lib", lib, "--doc", path, "--mode", "count"],
            capture_output=True,
            text=True,
            errors="replace",
            timeout=SECONDS,
            check=False,
        )
    except subprocess.TimeoutExpired:
        return "no end"
    return verdict(run.returncode, run.stdout)


def differs(answers):
    """Whether a reader says something else than the first, or did not say."""
    return any(a != answers[0] or a not in ("yes", "no") for a in answers)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--exe", required=True)
    parser.add_argument("--libs", required=True)
    parser.add_argument(
        "--format", action="append", choices=sorted(set(FORMATS.values()))
    )
    parser.add_argument("--all", action="store_true")
    parser.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 1))
    args = parser.parse_args()
    exe = os.path.abspath(args.exe)
    if not os.path.isfile(exe) or not os.path.isdir(args.libs):
        print("accepts: no such program or folder", file=sys.stderr)
        return 2
    libs = readers(exe)
    docs = documents(args.libs, set(args.format or FORMATS.values()) & set(libs))
    counts = collections.Counter()
    broken = 0
    with tempfile.TemporaryDirectory() as folder:
        pool = concurrent.futures.ThreadPoolExecutor(args.jobs)
        jobs = []
        for i, (kind, path) in enumerate(docs):
            # cfb_compare takes the format from the name, and knows no .yml
            given = path
            if path.endswith(".yml"):
                given = os.path.join(folder, f"{i}.yaml")
                shutil.copyfile(path, given)
            jobs.append([pool.submit(ask, exe, lib, given) for lib in libs[kind]])
        for (kind, path), asked in zip(docs, jobs, strict=True):
            answers = [a.result() for a in asked]
            counts[kind, "documents"] += 1
            broken += sum(a not in ("yes", "no") for a in answers)
            if differs(answers):
                counts[kind, "differ"] += 1
            if args.all or differs(answers):
                said = " ".join(
                    f"{n}={a}" for n, a in zip(libs[kind], answers, strict=True)
                )
                print(f"{kind} {os.path.relpath(path, args.libs)} | {said}")
        pool.shutdown()
    for kind in sorted({k for k, _ in counts}):
        print(
            f"{kind}: {counts[kind, 'documents']} documents, {counts[kind, 'differ']} differ"
        )
    if broken:
        print(f"{broken} answers are missing: a reader crashed or did not end")
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
