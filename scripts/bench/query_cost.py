"""configforge query against a staged import, measured (Y-46, D-246).

usage: python3 scripts/bench/query_cost.py --bin <directory> [--sizes 1000,10000,33000]
           [--runs 5] [--json <file>] [--page <file>]

--bin holds configforge-query and configforge-codec of a release build. The
baseline is what one does without the first: each document converted to JSON
by `configforge codec convert`, imported into a SQLite file by the sqlite3
shell, and the same statement run there. Every run's rows are compared with
the expected ones before its figures are kept; a difference is exit 1 and
nothing is written. Needs the sqlite3 shell and GNU time.
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from statistics import median

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import query_fixtures
import run

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
SQL = (
    "SELECT s.name, s.port AS configured_port, r.port AS registered_port "
    "FROM docs.services AS s LEFT JOIN inventory.registrations AS r ON r.name = s.name "
    "WHERE r.name IS NULL OR r.port IS NULL OR r.port <> s.port ORDER BY s.name;"
)
IMPORT = (
    "CREATE TABLE services(name TEXT, port INTEGER); "
    "INSERT INTO services SELECT value ->> 'name', value ->> 'port'"
)
PHASE = re.compile(
    r"^query: stats: (\w+): (\d+) ms, peak (\d+) KiB( so far)?", re.MULTILINE
)
BEGIN = "<!-- query-cost -->"
END = "<!-- /query-cost -->"


def difference(got, want):
    """The first row that is not the expected one, or None."""
    for i in range(max(len(got), len(want))):
        a = got[i] if i < len(got) else "no row"
        b = want[i] if i < len(want) else "no row"
        if a != b:
            return f"row {i}: {a}, expected {b}"
    return None


def timed(cmd, work):
    """(output, standard error, seconds, peak KiB) of a command that succeeds."""
    note = os.path.join(work, "time.txt")
    begin = time.perf_counter()
    r = subprocess.run(
        ["time", "-f", "%M", "-o", note, *cmd],
        capture_output=True,
        text=True,
        check=False,
    )
    took = time.perf_counter() - begin
    if r.returncode != 0:
        sys.exit(f"query_cost: exit {r.returncode}: {' '.join(cmd)[:200]}\n{r.stderr}")
    with open(note, encoding="utf-8") as f:
        return r.stdout, r.stderr, took, int(f.read().split()[-1])


def checked(what, text, want):
    diff = difference(json.loads(text or "[]"), want)
    if diff:
        sys.exit(f"query_cost: {what}: {diff}; nothing is written")


def native(tools, doc, work, want):
    src = f"docs.services={doc}#services,inventory.registrations=sqlite:{work}/inventory.db/registrations"
    out, err, took, _ = timed(
        [
            os.path.join(tools, "configforge-query"),
            SQL,
            "--source",
            src,
            "--format",
            "json",
            "--stats",
        ],
        work,
    )
    checked(f"native, {doc}", out, want)
    phases = PHASE.findall(err)
    if [p[0] for p in phases] != ["decode", "staging", "operators"]:
        sys.exit(f"query_cost: --stats gave other phases:\n{err}")
    # --stats takes the process's peak back at each phase: the largest is the run's.
    staged = int(re.search(r"(\d+) bytes", err).group(1))
    return {
        "seconds": took,
        "peak_kib": max(int(p[2]) for p in phases),
        "staged_bytes": staged,
        "peaks_apart": not any(p[3] for p in phases),
        "phases": {
            p[0]: {"seconds": int(p[1]) / 1000, "peak_kib": int(p[2])} for p in phases
        },
    }


def baseline(tools, doc, work, want):
    staged = os.path.join(work, "staged.json")
    db = os.path.join(work, "staged.db")
    for f in (staged, db):
        if os.path.exists(f):
            os.remove(f)
    codec = os.path.join(tools, "configforge-codec")
    phases = {}
    steps = {
        "convert": [
            codec,
            "convert",
            doc,
            "--to",
            "json",
            "--compact",
            "--out",
            staged,
        ],
        "import": [
            "sqlite3",
            db,
            f"{IMPORT} FROM json_each(readfile('{staged}'), '$.services');",
        ],
        "query": [
            "sqlite3",
            "-json",
            ":memory:",
            f"ATTACH '{db}' AS docs; ATTACH '{work}/inventory.db' AS inventory; {SQL}",
        ],
    }
    out = ""
    for step, cmd in steps.items():
        out, _, took, peak = timed(cmd, work)
        phases[step] = {"seconds": took, "peak_kib": peak}
    checked(f"staged import, {doc}", out, want)
    return {
        "seconds": sum(p["seconds"] for p in phases.values()),
        "peak_kib": max(p["peak_kib"] for p in phases.values()),
        "staged_bytes": os.path.getsize(staged) + os.path.getsize(db),
        "phases": phases,
    }


def middle(runs):
    """The median of each figure over the runs."""
    first = runs[0]
    if isinstance(first, dict):
        return {k: middle([r[k] for r in runs]) for k in first}
    if isinstance(first, bool):
        return all(runs)
    m = median(runs)
    return round(m, 4) if isinstance(m, float) else m


def measure(tools, sizes, count):
    cells = []
    with tempfile.TemporaryDirectory(prefix="cf-query-cost-") as work:
        for size in sizes:
            query_fixtures.write(os.path.join(tools, "configforge-codec"), work, size)
            want = query_fixtures.expected(size)
            for fmt in ("yaml", "toml", "cbor"):
                doc = os.path.join(work, f"services.{fmt}")
                # In turn, so that a busy moment of the machine is both's.
                pairs = [
                    (native(tools, doc, work, want), baseline(tools, doc, work, want))
                    for _ in range(count)
                ]
                cells.append(
                    {
                        "services": size,
                        "format": fmt,
                        "rows": len(want),
                        "document_bytes": os.path.getsize(doc),
                        "inventory_bytes": os.path.getsize(
                            os.path.join(work, "inventory.db")
                        ),
                        "native": middle([p[0] for p in pairs]),
                        "baseline": middle([p[1] for p in pairs]),
                    }
                )
                print(f"{size} {fmt}: done", file=sys.stderr)
    return cells


def mib(kib):
    return f"{kib / 1024:.1f}"


def ms(seconds):
    return f"{seconds * 1000:.0f}"


def table(doc):
    machine = doc["machine"]
    how = f"{doc['runs']} runs each, medians. {machine['cpu']}, {machine['uname']}, sqlite3 shell {doc['sqlite3']}. "
    out = [
        how
        + "Every reader buffers its whole input: no figure here is a claim about streaming.",
        "",
        "| Services | Format | Document | Pipeline | Elapsed ms | Phases, ms | Peak MiB | Phases, MiB | Staged bytes |",
        "| ---: | --- | ---: | --- | ---: | --- | ---: | --- | ---: |",
    ]
    for c in doc["cells"]:
        for key, label in (
            ("native", "`configforge query`"),
            ("baseline", "staged import"),
        ):
            p = c[key]
            times = " + ".join(
                f"{ms(v['seconds'])} {k}" for k, v in p["phases"].items()
            )
            peaks = ", ".join(
                f"{mib(v['peak_kib'])} {k}" for k, v in p["phases"].items()
            )
            out.append(
                f"| {c['services']:,} | {c['format']} | {c['document_bytes']:,} | {label} | {ms(p['seconds'])} "
                f"| {times} | {mib(p['peak_kib'])} | {peaks} | {p['staged_bytes']:,} |"
            )
    return "\n".join(out)


def placed(text, body):
    """The page with the block between its two marks replaced."""
    head, rest = text.split(BEGIN, 1)
    tail = rest.split(END, 1)[1]
    return f"{head}{BEGIN}\n\n{body}\n\n{END}{tail}"


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True)
    ap.add_argument("--sizes", default="1000,10000,33000")
    ap.add_argument("--runs", type=int, default=5)
    ap.add_argument("--json", default=os.path.join(HERE, "query_cost.json"))
    ap.add_argument(
        "--page", default=os.path.join(ROOT, "docs", "research", "query-cost.md")
    )
    a = ap.parse_args(argv)
    for need in ("sqlite3", "time"):
        if shutil.which(need) is None:
            sys.exit(f"query_cost: {need} is not on this machine")
    doc = {
        "schema": 1,
        "machine": run.machine(),
        "commit": run.git("rev-parse", "HEAD"),
        "sqlite3": run.first_line(["sqlite3", "--version"]).split()[0],
        "runs": a.runs,
        "cells": measure(
            os.path.abspath(a.bin), [int(s) for s in a.sizes.split(",")], a.runs
        ),
    }
    with open(a.page, encoding="utf-8") as f:
        page = placed(f.read(), table(doc))
    with open(a.json, "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)
        f.write("\n")
    with open(a.page, "w", encoding="utf-8") as f:
        f.write(page)
    return 0


if __name__ == "__main__":
    sys.exit(main())
