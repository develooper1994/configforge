#!/usr/bin/env python3
"""Mutation testing of lib/*/src with Mull (card L-11).

usage:
  mutation.py run --build <dir> --out <dir> [--shard I/N] [--tests <regex>]
                  [--workers <n>]
  mutation.py report [--floors <file>] <path>...
  mutation.py pieces
  mutation.py long --build <dir> --out <dir> --piece <n> [--workers <n>]
  mutation.py diff --build <dir> --out <dir> --base <ref> [--workers <n>]

`run` takes the unit tests of a build made with the `mutation` preset (Mull's
plugin, clang 21), runs each once without Mull to see that it passes, then
runs it under `mull-runner-21` into one SQLite report, `<out>/<test>.sqlite`.
It writes `<out>/costs.txt` (`<test> <seconds>`, longest first). A test
still running under Mull after TEST_LIMIT (60 minutes) is stopped with
everything it started, its report removed, and named in `<out>/stopped.txt`
(`<test> <seconds>`); it is not a failure. With `--shard I/N` the tests are
dealt out by cost, longest first, each to the shard with the least so far,
and only shard I's are run. Exit 2 when a test fails unmutated or a runner
fails.

`report` reads the `mutant` table of every report (a `.sqlite` file, or the
`*.sqlite` files at any depth of a directory), merges the reports by
`mutant_id` (a mutant is killed if any report kills it) and prints, per
component `<c>` of `lib/<c>/src`, how many mutants a unit test killed. With
`--floors`, a component below its floor in the file (`<component> <percent>`
a line, `#` comments, `all` for every component) prints a line and the exit is
1; a floor that names a component the reports lack, or a file that does not
read, is an error: exit 2. The tests named in a `stopped.txt` beside the
reports are listed, and a report of theirs is not read.

`pieces` prints the piece numbers of `mutation-long.txt` as a JSON array, for
the matrix of the `mutation-long` workflow (card L-11b). Each piece is one of
the unit tests in SKIPPED against the mutants of one component (or one file)
of lib/. `long` runs piece <n>: it builds the tree with a Mull configuration
narrowed to the piece's sources, runs the piece's test unmutated and under
`mull-runner-21`, and writes `<out>/piece.txt` (the piece's line, then
`finished sqlite` or `finished zero` after verified success),
`<out>/costs.txt`, the runner log and the report. Exit codes as
`run`'s.

`diff` builds with Mull's incremental mode (`gitDiffRef`, against the merge
base of HEAD and <base>), runs every unit test `run` would choose, and prints
the score of the mutants on the changed lines and each survivor. The tests
run cheapest first; one is stopped after DIFF_TEST_LIMIT (20 minutes) and
all of them after DIFF_LIMIT (80 minutes), and those that were stopped or
not reached are named, so a large change has a partial score, not none. Each
run stores evidence in a fresh `<out>/diff-*` directory. Exit 2 when the base
cannot be resolved, a test fails unmutated, or a runner fails; survivors
do not fail it.
"""

import argparse
import json
import os
import re
import signal
import sqlite3
import subprocess
import sys
import tempfile
import time

try:
    import resource
except ImportError:  # Windows: no limits, and Mull does not run there
    resource = None

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
COSTS = os.path.join(HERE, "mutation-costs.txt")
PIECES = os.path.join(HERE, "mutation-long.txt")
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
# test_stream_native is not through its unmutated run in UNMUTATED_LIMIT (run
# 51483294165); test_stream and test_stream_file read through the same windows.
SKIPPED = frozenset(
    {
        "unit.test_lanes_swar_all",
        "unit.test_fuzz",
        "unit.test_marker",
        "unit.test_live",
        "unit.test_reader_corpus",
        "unit.test_text_escape",
        "unit.test_starve",
        "unit.test_stream_native",
    }
)
DEFAULT_COST = 60
UNMUTATED_LIMIT = 300
# One test of the weekly run under Mull, at most (the maintainer,
# 2026-12-12): a test over it is stopped, left out of the score and named,
# so that a new slow test costs one hour of its shard, not a run of three
# hours and a hand edit to SKIPPED.
TEST_LIMIT = 60 * 60
# The tests of one shard together, below its step's 240 minutes: a shard that
# reaches them names the tests it did not come to and ends, so that the report
# still has the others (run 52229693610 lost all twelve shards to two).
SHARD_LIMIT = 225 * 60
# The same for a pull request's run, whose job ends after two hours: the
# release of 2.6.0 lost all it had found to one test that used an hour
# (run 51698546828).
DIFF_TEST_LIMIT = 20 * 60
DIFF_LIMIT = 80 * 60
STOPPED = "stopped.txt"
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


def list_tests(build, pattern, skipped=False):
    """Return the unit tests to mutate: dicts of name, command, cwd, env.

    With `skipped` true, only the tests in SKIPPED (the pieces of `long`)."""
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
        if not name.startswith("unit.") or (name in SKIPPED) != skipped:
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
    # A test that repeats itself for every byte of a document takes a sample
    # of them here: it runs once a mutant.
    env = dict(os.environ, CF_UNDER_MUTATION="1")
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


def run_limited(command, limit, **kwargs):
    """subprocess.run in a session of its own; at `limit` seconds it and
    everything it started (the runner's mutants) are killed. Return the exit
    code, or None when it was stopped."""
    proc = subprocess.Popen(command, start_new_session=True, **kwargs)
    try:
        return proc.wait(timeout=limit)
    except subprocess.TimeoutExpired:
        stop_group(proc)
        return None
    except BaseException:
        # A session of its own does not get the terminal's Ctrl-C: stop it
        # here, or the runner and its mutants outlive this script.
        stop_group(proc)
        raise


def stop_group(proc):
    """Kill `proc` and everything it started, and reap it."""
    if hasattr(os, "killpg"):
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
    else:
        # Windows has no process groups here; Mull runs only on Linux,
        # so only the runner itself is there to stop.
        proc.kill()
    proc.wait()


def run_mull(test, out, workers, config=CONFIG, name=None, transcript=None, limit=None):
    """Run one test under mull-runner-21; return (runner exit code, seconds).

    `config` is the MULL_CONFIG the runner reads, `name` the report's name.
    With `limit` (seconds) the runner is stopped there and the code is None."""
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
        name or test["name"],
        "--no-test-output",
        "--no-mutant-output",
    ] + test["command"]
    options = {
        "cwd": test["cwd"],
        "env": environment(test, {"MULL_CONFIG": config}),
        "stdout": transcript,
        "stderr": subprocess.STDOUT if transcript is not None else None,
        "preexec_fn": limit_resources if resource is not None else None,
    }
    start = time.monotonic()
    if limit is None:
        code = subprocess.run(command, check=False, **options).returncode
    else:
        code = run_limited(command, limit, **options)
    return code, time.monotonic() - start


def parse_shard(text):
    match = re.fullmatch(r"(\d+)/(\d+)", text or "1/1")
    if not match or not 1 <= int(match[1]) <= int(match[2]):
        raise SystemExit(f"mutation: --shard wants I/N with 1 <= I <= N, not {text!r}")
    return int(match[1]), int(match[2])


def run_tests(tests, out, workers, config=CONFIG, limit=TEST_LIMIT, total=None):
    """Run `tests` unmutated, then under Mull; return 0, or 2 on a failure.

    A test still running at `limit` seconds is stopped, its report removed
    and its name written to `<out>/stopped.txt`; that is not a failure. With
    `total` (seconds) the same holds for all of them together, and a test
    that is not reached is written there with 0 seconds."""
    until = None if total is None else time.monotonic() + total
    os.makedirs(out, exist_ok=True)
    status = 0
    ready = []
    for test in tests:
        if run_unmutated(test):
            ready.append(test)
        else:
            print(f"mutation: {test['name']} fails unmutated")
            status = 2
    spent = {}
    # A record left by an earlier run into the same directory names tests
    # that may finish this time: theirs go, the others stay.
    stopped_path = os.path.join(out, STOPPED)
    names = {test["name"] for test in tests}
    stopped = {k: v for k, v in read_costs(stopped_path).items() if k not in names}
    if stopped:
        write_costs(stopped_path, stopped)
    elif os.path.exists(stopped_path):
        os.remove(stopped_path)
    for test in ready:
        most = limit if until is None else min(limit, until - time.monotonic())
        if most <= 0:
            stopped[test["name"]] = 0
            write_costs(stopped_path, stopped)
            print(f"mutation: {test['name']} not reached", flush=True)
            continue
        # Named before it starts, and the costs rewritten after each test,
        # so that a shard stopped by its time limit still says what it ran.
        print(f"mutation: {test['name']} starts", flush=True)
        code, seconds = run_mull(test, out, workers, config, limit=most)
        spent[test["name"]] = seconds
        print(f"mutation: {test['name']} {seconds:.0f} s", flush=True)
        if code is None:
            # Whatever the stopped runner wrote is not a score.
            for suffix in (".sqlite", ".sqlite-journal"):
                path = os.path.join(out, test["name"] + suffix)
                if os.path.exists(path):
                    os.remove(path)
            stopped[test["name"]] = seconds
            write_costs(stopped_path, stopped)
            print(
                f"mutation: {test['name']} stopped at the limit"
                f" ({most / 60:.0f} min); left out of the score",
                flush=True,
            )
        elif code != 0:
            print(f"mutation: {test['name']}: mull-runner exit {code}")
            status = 2
        write_costs(os.path.join(out, "costs.txt"), spent)
    write_costs(os.path.join(out, "costs.txt"), spent)
    return status


def command_run(args):
    index, count = parse_shard(args.shard)
    workers = args.workers or os.cpu_count() or 1
    tests = list_tests(args.build, args.tests)
    if not tests:
        print("mutation: no unit test selected", file=sys.stderr)
        return 2
    mine = deal(tests, read_costs(COSTS), count)[index - 1]
    return run_tests(mine, args.out, workers, total=SHARD_LIMIT)


def write_costs(path, spent):
    with open(path, "w", encoding="utf-8") as handle:
        handle.writelines(
            f"{name} {seconds:.0f}\n"
            for name, seconds in sorted(spent.items(), key=lambda kv: (-kv[1], kv[0]))
        )


def read_pieces(path=PIECES):
    """Return the pieces of the file: (test, component, file or None)."""
    pieces = []
    with open(path, encoding="utf-8") as handle:
        for number, raw in enumerate(handle, 1):
            line = raw.rstrip("\n")
            if not line.strip() or line.startswith("#"):
                continue
            parts = line.split(" ")
            if len(parts) not in (2, 3) or not all(parts):
                raise SystemExit(
                    f"mutation: {path}:{number}: want '<test> <component> [<file>]'"
                )
            pieces.append((parts[0], parts[1], parts[2] if len(parts) == 3 else None))
    return pieces


def piece_line(piece):
    return " ".join(part for part in piece if part)


def piece_report_name(piece):
    test, component, source = piece
    name = f"{test}.{component}"
    if source:
        name += "." + source.replace("/", "_").replace(".", "_")
    return name


def piece_include(piece):
    """The includePaths regex of a piece's configuration."""
    _, component, source = piece
    regex = f".*/lib/{component}/src/"
    return regex + re.escape(source) + "$" if source else regex + ".*"


def quote(text):
    return "'" + text.replace("'", "''") + "'"


def config_text():
    with open(CONFIG, encoding="utf-8") as handle:
        return handle.read()


def piece_config(piece):
    """mull.yml's mutators, and the piece's one includePaths entry."""
    head = config_text().split("includePaths:", 1)[0]
    return head + f"includePaths:\n  - {quote(piece_include(piece))}\n"


def diff_config(ref, root):
    """mull.yml plus Mull's incremental mode (0.39.1: gitDiffRef,
    gitProjectRoot, gitDiffPaths; docs/IncrementalMutationTesting.rst)."""
    text = config_text()
    if not text.endswith("\n"):
        text += "\n"
    return (
        text
        + f"gitDiffRef: {quote(ref)}\n"
        + f"gitProjectRoot: {quote(root)}\n"
        + "gitDiffPaths:\n  - lib\n"
    )


def build_with(build, text, workers, config_name):
    """Configure the `mutation` preset into `build`, write the configuration
    there and build with it; return its path, or None when a step failed.

    The plugin reads MULL_CONFIG when it compiles, so the build gets it in its
    environment; the preset's own value only reaches the configure step."""
    build = os.path.abspath(build)
    done = subprocess.run(
        ["cmake", "--preset", "mutation", "-B", build], cwd=ROOT, check=False
    )
    if done.returncode != 0:
        print("mutation: configure failed")
        return None
    config = os.path.join(build, config_name)
    with open(config, "w", encoding="utf-8") as handle:
        handle.write(text)
    env = dict(os.environ, MULL_CONFIG=config)
    # Mull makes its mutants while it compiles, and neither the file nor
    # MULL_CONFIG is a dependency of the objects: a second piece (or a diff
    # against another base) in the same build would run the first one's
    # binaries. So every configuration builds from clean.
    done = subprocess.run(
        ["cmake", "--build", build, "--clean-first", "-j", str(workers)],
        cwd=ROOT,
        env=env,
        check=False,
    )
    if done.returncode != 0:
        print("mutation: NO BUILD")
        return None
    return config


def command_pieces(args):
    print(json.dumps(list(range(1, len(read_pieces()) + 1))))
    return 0


def command_long(args):
    pieces = read_pieces()
    if not 1 <= args.piece <= len(pieces):
        print(
            f"mutation: --piece {args.piece} is not in 1..{len(pieces)}",
            file=sys.stderr,
        )
        return 2
    piece = pieces[args.piece - 1]
    workers = args.workers or os.cpu_count() or 1
    os.makedirs(args.out, exist_ok=True)
    marker = os.path.join(args.out, "piece.txt")
    with open(marker, "w", encoding="utf-8") as handle:
        handle.write(piece_line(piece) + "\n")
    config = build_with(args.build, piece_config(piece), workers, "mull-piece.yml")
    if config is None:
        return 2
    tests = list_tests(args.build, "^" + re.escape(piece[0]) + "$", skipped=True)
    if len(tests) != 1:
        print(
            f"mutation: {piece[0]}: found {len(tests)} tests among the skipped, not 1",
            file=sys.stderr,
        )
        return 2
    test = tests[0]
    if not run_unmutated(test):
        print(f"mutation: {test['name']} fails unmutated")
        return 2
    print(f"mutation: {piece_line(piece)} starts", flush=True)
    name = piece_report_name(piece)
    report = os.path.join(args.out, name + ".sqlite")
    if os.path.exists(report):
        os.remove(report)
    log = os.path.join(args.out, "mull.log")
    with open(log, "w", encoding="utf-8") as transcript:
        code, seconds = run_mull(test, args.out, workers, config, name, transcript)
    print(f"mutation: {piece_line(piece)} {seconds:.0f} s", flush=True)
    write_costs(os.path.join(args.out, "costs.txt"), {test["name"]: seconds})
    if code != 0:
        print(f"mutation: {test['name']}: mull-runner exit {code}; see mull.log")
        return 2
    try:
        receipt, _ = piece_evidence(args.out, piece)
    except (OSError, ValueError, sqlite3.Error) as err:
        print(f"mutation: {piece_line(piece)}: {err}", file=sys.stderr)
        return 2
    with open(marker, "a", encoding="utf-8") as handle:
        handle.write(f"finished {receipt}\n")
    return 0


def piece_evidence(out, piece):
    """A current SQLite result or the pinned Mull runner's explicit zero result."""
    report = os.path.join(out, piece_report_name(piece) + ".sqlite")
    if os.path.isfile(report):
        rows = read_mutants([report])
        includes = re.compile(piece_include(piece))
        if not rows or any(
            not includes.search(str(row[2]).replace("\\", "/"))
            for row in rows.values()
        ):
            raise ValueError("empty or out-of-scope SQLite result")
        return "sqlite", report
    with open(os.path.join(out, "mull.log"), encoding="utf-8", errors="replace") as log:
        for line in log:
            if "No mutants found. Mutation score: infinitely high" in line:
                return "zero", None
    raise ValueError("missing SQLite result and no confirmed zero-mutant result")


def command_report_long(args):
    pieces = read_pieces()
    if not pieces:
        print("mutation: no expected pieces", file=sys.stderr)
        return 2
    reports, errors = [], []
    for n, piece in enumerate(pieces, 1):
        out = os.path.join(args.directory, f"mutation-long-{n}")
        try:
            with open(os.path.join(out, "piece.txt"), encoding="utf-8") as marker:
                lines = marker.read().splitlines()
            if lines not in (
                [piece_line(piece), "finished sqlite"],
                [piece_line(piece), "finished zero"],
            ):
                raise ValueError("missing or mismatched success receipt")
            receipt, report = piece_evidence(out, piece)
            if lines[1] != f"finished {receipt}":
                raise ValueError("result does not match its success receipt")
            if report is not None:
                reports.append(report)
        except (OSError, ValueError, sqlite3.Error) as err:
            errors.append(f"mutation: piece {n} ({piece_line(piece)}): {err}")
    if errors:
        for error in errors:
            print(error, file=sys.stderr)
        return 2
    if args.matrix_result != "success":
        return 2
    if not reports:
        print(f"All {len(pieces)} pieces verified: no eligible mutants.")
        return 0
    print(f"All {len(pieces)} pieces verified; {len(reports)} SQLite reports.")
    return command_report(argparse.Namespace(paths=reports, floors=None))


def merge_base(base):
    """The commit the change started from, or None if Git cannot identify it."""
    done = subprocess.run(
        ["git", "-C", ROOT, "merge-base", "--", "HEAD", base],
        check=False,
        capture_output=True,
        text=True,
    )
    found = done.stdout.strip()
    return found if done.returncode == 0 and found else None


def command_diff(args):
    workers = args.workers or os.cpu_count() or 1
    ref = merge_base(args.base)
    if ref is None:
        print(f"mutation: no merge base between HEAD and {args.base!r}", file=sys.stderr)
        return 2
    config = build_with(args.build, diff_config(ref, ROOT), workers, "mull-diff.yml")
    if config is None:
        return 2
    tests = list_tests(args.build, None)
    if not tests:
        print("mutation: no unit test selected", file=sys.stderr)
        return 2
    try:
        os.makedirs(args.out, exist_ok=True)
        out = tempfile.mkdtemp(prefix="diff-", dir=args.out)
    except OSError as err:
        print(f"mutation: cannot create run directory: {err}", file=sys.stderr)
        return 2
    print(f"Mutation diff evidence: {out}", flush=True)
    costs = read_costs(COSTS)
    tests.sort(key=lambda t: (costs.get(t["name"], DEFAULT_COST), t["name"]))
    if run_tests(tests, out, workers, config, DIFF_TEST_LIMIT, DIFF_LIMIT) != 0:
        print("mutation: incomplete diff run; no score", file=sys.stderr)
        return 2
    print(f"Mutants on the lines changed since {ref}:\n")
    reports = find_reports([out])
    try:
        merged = read_mutants(reports) if reports else {}
    except sqlite3.Error as err:
        print(f"mutation: cannot read a report: {err}", file=sys.stderr)
        return 2
    killed = sum(1 for e in merged.values() if e[1])
    print(f"{len(merged)} mutants, {killed} killed, {show(killed, len(merged))}%")
    alive = sorted((e[2], e[3], e[5]) for e in merged.values() if not e[1])
    if alive:
        print("\nSurvivors (a test that does not catch a wrong line):\n")
        for filename, line, mutator in alive:
            print(f"{filename}:{line} {mutator}")
    left = find_stopped([out])
    if left:
        print(
            f"\nStopped or not reached, so not scored ({len(left)}); a survivor"
            " above may be one that these catch:\n"
        )
        for name in sorted(left):
            print(name)
    return 0


def find_stopped(paths):
    """The tests named in the `stopped.txt` files at any depth of `paths`,
    and beside a report given by its own path."""
    names = set()
    for path in paths:
        if not os.path.isdir(path):
            beside = os.path.join(os.path.dirname(path) or ".", STOPPED)
            if os.path.isfile(beside):
                names.update(read_costs(beside))
            continue
        for top, _, files in os.walk(path):
            if STOPPED in files:
                names.update(read_costs(os.path.join(top, STOPPED)))
    return names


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


def print_stopped(stopped):
    print(
        f"\nStopped at the {TEST_LIMIT // 60}-minute limit, not scored"
        f" ({len(stopped)}):\n"
    )
    for name in sorted(stopped):
        print(name)


def command_report(args):
    stopped = find_stopped(args.paths)
    reports = [
        r for r in find_reports(args.paths)
        if os.path.basename(r)[: -len(".sqlite")] not in stopped
    ]
    if not reports and stopped:
        # Every test stopped at the limit: nothing to score, which is not a
        # failure, but the floors cannot be judged on nothing.
        print_stopped(stopped)
        if args.floors:
            print("mutation: no test finished, so no floor can be judged", file=sys.stderr)
            return 2
        return 0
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
    if stopped:
        print_stopped(stopped)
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
    pie = sub.add_parser("pieces")
    pie.set_defaults(func=command_pieces)
    lon = sub.add_parser("long")
    lon.add_argument("--build", required=True)
    lon.add_argument("--out", required=True)
    lon.add_argument("--piece", required=True, type=int)
    lon.add_argument("--workers", type=int)
    lon.set_defaults(func=command_long)
    lr = sub.add_parser("report-long")
    lr.add_argument("directory")
    lr.add_argument("--matrix-result", default="success")
    lr.set_defaults(func=command_report_long)
    dif = sub.add_parser("diff")
    dif.add_argument("--build", required=True)
    dif.add_argument("--out", required=True)
    dif.add_argument("--base", required=True)
    dif.add_argument("--workers", type=int)
    dif.set_defaults(func=command_diff)
    args = parser.parse_args(argv[1:])
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
