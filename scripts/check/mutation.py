#!/usr/bin/env python3
"""Mutation testing of lib/*/src with Mull (card L-11).

usage:
  mutation.py run --build <dir> --out <dir> [--shard I/N] [--tests <regex>]
                  [--workers <n>]
  mutation.py report [--floors <file>] <path>...

`run` takes the unit tests of a build made with the `mutation` preset (Mull's
plugin, clang 21), runs each once without Mull to see that it passes, then
runs it under `mull-runner-21` into one SQLite report, `<out>/<test>.sqlite`.
It writes `<out>/costs.txt` (`<test> <seconds>`, longest first). With
`--shard I/N` the tests are dealt out by cost, longest first, each to the
shard with the least so far, and only shard I's are run. Exit 2 when a test
fails unmutated or a runner fails.

`report` reads the `mutant` table of every report (a `.sqlite` file, or the
`*.sqlite` files at any depth of a directory), merges the reports by
`mutant_id` (a mutant is killed if any report kills it) and prints, per
component `<c>` of `lib/<c>/src`, how many mutants a unit test killed. With
`--floors`, a component below its floor in the file (`<component> <percent>`
a line, `#` comments, `all` for every component) prints a line and the exit is
1; a floor that names a component the reports lack, or a file that does not
read, is an error: exit 2.
"""

import argparse
import json
import os
import re
import sqlite3
import subprocess
import sys
import time

try:
    import resource
except ImportError:  # Windows: no limits, and Mull does not run there
    resource = None

HERE = os.path.dirname(os.path.abspath(__file__))
COSTS = os.path.join(HERE, "mutation-costs.txt")
CONFIG = os.path.join(HERE, "mull.yml")
RUNNER = "mull-runner-21"

# Mull 0.39.1's `ExecutionStatus`, the integer in the report's
# `execution_status` column: rust/mull-state/src/execution_status.rs:5-15
# (the column is written by rust/mull-state/src/sqlite.rs:84).
INVALID, FAILED, PASSED, TIMEDOUT, CRASHED, ABNORMAL_EXIT = 0, 1, 2, 3, 4, 5
DRY_RUN, FAIL_FAST, NOT_COVERED = 6, 7, 8
# Mull's own score counts everything but Passed and NotCovered as killed
# (rust/mull-tools/reporting.rs:17); a mutant a test never reaches counts as
# survived here, as there, and so does any other status.
KILLED = frozenset({FAILED, TIMEDOUT, CRASHED, ABNORMAL_EXIT, FAIL_FAST})

# test_lanes_swar_all fails Mull's warm-up run (34 s instrumented, every word
# body of the table kept); test_lanes and fuzz_lanes cover the same code.
# test_fuzz, test_marker and test_live each need more than one CI shard alone
# (run 48635529227: about 540, 187 and 161 minutes; a mutant that hangs waits
# ten times the warm-up), and other unit tests reach the same sources.
# test_reader_corpus likewise (run 48725490186: unfinished after 135
# minutes alone), and test_text_escape (run 48796918357: unfinished
# after 158 minutes alone); the reader and text tests reach their sources.
SKIPPED = frozenset(
    {
        "unit.test_lanes_swar_all",
        "unit.test_fuzz",
        "unit.test_marker",
        "unit.test_live",
        "unit.test_reader_corpus",
        "unit.test_text_escape",
        "unit.test_starve",
    }
)
DEFAULT_COST = 60
UNMUTATED_LIMIT = 300
# Each process under mull-runner (the runner and every mutant it starts)
# is held to these, so that a mutant that allocates or writes without end
# fails alone instead of taking the CI runner down with it.
MEMORY_LIMIT = 3 << 30
FILE_LIMIT = 256 << 20


def limit_resources():
    if resource is None:
        return
    resource.setrlimit(resource.RLIMIT_AS, (MEMORY_LIMIT, MEMORY_LIMIT))
    resource.setrlimit(resource.RLIMIT_FSIZE, (FILE_LIMIT, FILE_LIMIT))
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))


COMPONENT = re.compile(r"(?:^|/)lib/([^/]+)/src/")


def read_costs(path):
    """Return {test: seconds} from a `<test> <seconds>` file."""
    costs = {}
    if not os.path.exists(path):
        return costs
    with open(path, encoding="utf-8") as handle:
        for raw in handle:
            parts = raw.split()
            if len(parts) == 2:
                costs[parts[0]] = float(parts[1])
    return costs


def list_tests(build, pattern):
    """Return the unit tests to mutate: dicts of name, command, cwd, env."""
    done = subprocess.run(
        ["ctest", "--test-dir", build, "--show-only=json-v1"],
        check=True,
        capture_output=True,
        text=True,
    )
    root = os.path.realpath(build) + os.sep
    found = []
    for test in json.loads(done.stdout).get("tests", []):
        name = test["name"]
        props = {p["name"]: p["value"] for p in test.get("properties", [])}
        command = test.get("command") or []
        if not name.startswith("unit.") or name in SKIPPED:
            continue
        if props.get("DISABLED") or props.get("WILL_FAIL"):
            continue
        # A must-not-compile test runs CMake, not a file of the build.
        if not command or not os.path.realpath(command[0]).startswith(root):
            continue
        if pattern and not re.search(pattern, name):
            continue
        found.append(
            {
                "name": name,
                "command": command,
                "cwd": props.get("WORKING_DIRECTORY") or build,
                "env": [e for e in props.get("ENVIRONMENT", []) if "=" in e],
            }
        )
    return found


def deal(tests, costs, count):
    """Return `count` lists of tests, longest first, each to the least loaded."""
    shards = [[] for _ in range(count)]
    load = [0.0] * count
    for test in sorted(
        tests, key=lambda t: (-costs.get(t["name"], DEFAULT_COST), t["name"])
    ):
        i = min(range(count), key=lambda k: (load[k], k))
        shards[i].append(test)
        load[i] += costs.get(test["name"], DEFAULT_COST)
    return shards


def environment(test, extra):
    env = dict(os.environ)
    for item in test["env"]:
        key, _, value = item.partition("=")
        env[key] = value
    env.update(extra)
    return env


def run_unmutated(test):
    """Whether the test passes without Mull (profile output discarded)."""
    try:
        done = subprocess.run(
            test["command"],
            cwd=test["cwd"],
            env=environment(test, {"LLVM_PROFILE_FILE": "/dev/null"}),
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            timeout=UNMUTATED_LIMIT,
            check=False,
        )
    except subprocess.TimeoutExpired:
        return False
    return done.returncode == 0


def run_mull(test, out, workers):
    """Run one test under mull-runner-21; return (runner exit code, seconds)."""
    command = [
        RUNNER,
        "--allow-surviving",
        # The warm-up run is held to --timeout (Mull's default 3 s, which
        # unit.test_roundtrip and others exceed on CI); a mutant's limit is
        # then max(10 x the warm-up, Mull's minimum).
        "--timeout",
        str(UNMUTATED_LIMIT * 1000),
        "--workers",
        str(workers),
        "--reporters",
        "SQLite",
        "--report-dir",
        # Mull runs in the test's own directory (cwd below): a relative
        # --out would put the report there, outside the artifact.
        os.path.abspath(out),
        "--report-name",
        test["name"],
        "--no-test-output",
        "--no-mutant-output",
    ] + test["command"]
    start = time.monotonic()
    done = subprocess.run(
        command,
        cwd=test["cwd"],
        env=environment(test, {"MULL_CONFIG": CONFIG}),
        check=False,
        preexec_fn=limit_resources if resource is not None else None,
    )
    return done.returncode, time.monotonic() - start


def parse_shard(text):
    match = re.fullmatch(r"(\d+)/(\d+)", text or "1/1")
    if not match or not 1 <= int(match[1]) <= int(match[2]):
        raise SystemExit(f"mutation: --shard wants I/N with 1 <= I <= N, not {text!r}")
    return int(match[1]), int(match[2])


def command_run(args):
    index, count = parse_shard(args.shard)
    workers = args.workers or os.cpu_count() or 1
    tests = list_tests(args.build, args.tests)
    if not tests:
        print("mutation: no unit test selected", file=sys.stderr)
        return 2
    mine = deal(tests, read_costs(COSTS), count)[index - 1]
    os.makedirs(args.out, exist_ok=True)
    status = 0
    ready = []
    for test in mine:
        if run_unmutated(test):
            ready.append(test)
        else:
            print(f"mutation: {test['name']} fails unmutated")
            status = 2
    spent = {}
    for test in ready:
        # Named before it starts, and the costs rewritten after each test,
        # so that a shard stopped by its time limit still says what it ran.
        print(f"mutation: {test['name']} starts", flush=True)
        code, seconds = run_mull(test, args.out, workers)
        spent[test["name"]] = seconds
        print(f"mutation: {test['name']} {seconds:.0f} s", flush=True)
        if code != 0:
            print(f"mutation: {test['name']}: mull-runner exit {code}")
            status = 2
        write_costs(os.path.join(args.out, "costs.txt"), spent)
    write_costs(os.path.join(args.out, "costs.txt"), spent)
    return status


def write_costs(path, spent):
    with open(path, "w", encoding="utf-8") as handle:
        handle.writelines(
            f"{name} {seconds:.0f}\n"
            for name, seconds in sorted(spent.items(), key=lambda kv: (-kv[1], kv[0]))
        )


def find_reports(paths):
    found = []
    for path in paths:
        if os.path.isdir(path):
            for top, _, names in os.walk(path):
                found += [
                    os.path.join(top, n) for n in sorted(names) if n.endswith(".sqlite")
                ]
        else:
            found.append(path)
    return found


def read_mutants(reports):
    """Return {mutant_id: [component, killed, file, line, column, mutator]}."""
    merged = {}
    for report in reports:
        conn = sqlite3.connect(f"file:{report}?mode=ro", uri=True)
        try:
            rows = conn.execute(
                "SELECT mutant_id, filename, execution_status, line_number,"
                " column_number, mutator FROM mutant"
            ).fetchall()
        finally:
            conn.close()
        for ident, filename, status, line, column, mutator in rows:
            match = COMPONENT.search(str(filename).replace("\\", "/"))
            if not match:
                continue
            killed = status in KILLED
            entry = merged.get(ident)
            if entry is None:
                merged[ident] = [match[1], killed, filename, line, column, mutator]
            elif killed:
                entry[1] = True
    return merged


def read_floors(path):
    """Return ({component: percent}, errors)."""
    floors, errors = {}, []
    with open(path, encoding="utf-8") as handle:
        for number, raw in enumerate(handle, 1):
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            parts = line.split()
            if len(parts) != 2 or not parts[1].isdigit():
                errors.append(f"{path}:{number}: want '<component> <percent>'")
            else:
                floors[parts[0]] = int(parts[1])
    return floors, errors


def tenths(killed, total):
    """The score in tenths of a percent, cut not rounded."""
    return killed * 1000 // total if total else 0


def show(killed, total):
    t = tenths(killed, total)
    return f"{t // 10}.{t % 10}"


def command_report(args):
    reports = find_reports(args.paths)
    if not reports:
        print("mutation: no report found", file=sys.stderr)
        return 2
    try:
        merged = read_mutants(reports)
    except sqlite3.Error as err:
        print(f"mutation: cannot read a report: {err}", file=sys.stderr)
        return 2
    totals = {}
    for entry in merged.values():
        count = totals.setdefault(entry[0], [0, 0])
        count[0] += 1
        count[1] += entry[1]
    names = sorted(totals)
    allc = [sum(totals[n][0] for n in names), sum(totals[n][1] for n in names)]
    rows = [(n, *totals[n]) for n in names] + [("all", *allc)]
    print("| Component | Mutants | Killed | Survived | Score |")
    print("|---|---:|---:|---:|---:|")
    for name, total, killed in rows:
        print(
            f"| {name} | {total} | {killed} | {total - killed} | {show(killed, total)}% |"
        )
    if names:
        worst = min(names, key=lambda n: (tenths(totals[n][1], totals[n][0]), n))
        alive = sorted(
            (e[2], e[3], e[4], e[5])
            for e in merged.values()
            if e[0] == worst and not e[1]
        )
        if alive:
            print(f"\nSurviving mutants of {worst} (first 20 of {len(alive)}):\n")
            for filename, line, column, mutator in alive[:20]:
                print(f"{filename}:{line}:{column} {mutator}")
    if not args.floors:
        return 0
    try:
        floors, errors = read_floors(args.floors)
    except OSError as err:
        print(f"mutation: cannot read the floors: {err}", file=sys.stderr)
        return 2
    scores = {n: (t, k) for n, t, k in rows}
    below = False
    for name, floor in floors.items():
        if name not in scores:
            errors.append(f"{args.floors}: floor for {name}, which no report has")
            continue
        total, killed = scores[name]
        # killed/total < floor/100, without rounding
        if killed * 100 < floor * total:
            print(
                f"mutation: {name} {show(killed, total)}% is below its floor {floor}%"
            )
            below = True
    for message in errors:
        print(f"mutation: {message}", file=sys.stderr)
    return 2 if errors else 1 if below else 0


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    sub = parser.add_subparsers(dest="command", required=True)
    run = sub.add_parser("run")
    run.add_argument("--build", required=True)
    run.add_argument("--out", required=True)
    run.add_argument("--shard")
    run.add_argument("--tests")
    run.add_argument("--workers", type=int)
    run.set_defaults(func=command_run)
    rep = sub.add_parser("report")
    rep.add_argument("--floors")
    rep.add_argument("paths", nargs="+")
    rep.set_defaults(func=command_report)
    args = parser.parse_args(argv[1:])
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
