#!/usr/bin/env python3
"""Tests of `mutation.py report` and its shard dealing (card L-11).

The reports are built here with sqlite3 in the column layout of Mull 0.39.1's
`mutant` table; no Mull is needed. Run by the CTest test `check.mutation`:

    python3 -m unittest scripts/check/test_mutation.py
"""

import contextlib
import io
import os
import sqlite3
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import mutation

SCHEMA = (
    "CREATE TABLE mutant (mutant_id TEXT, mutator TEXT, filename TEXT,"
    " directory TEXT, line_number INT, column_number INT, end_line_number INT,"
    " end_column_number INT, execution_status INT, exit_status INT,"
    " duration INT, stdout TEXT, stderr TEXT, mutation_replacement TEXT,"
    " run_identity TEXT)"
)


def make_report(path, rows):
    """rows: (mutant_id, file, line, status); the mutator is a fixed name."""
    conn = sqlite3.connect(path)
    conn.execute(SCHEMA)
    for ident, name, line, status in rows:
        conn.execute(
            "INSERT INTO mutant VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
            (
                ident,
                "cxx_lt_to_le",
                name,
                "",
                line,
                3,
                line,
                9,
                status,
                0,
                1,
                "",
                "",
                "",
                None,
            ),
        )
    conn.commit()
    conn.close()


def running(pid):
    """Whether `pid` still runs: gone, or a zombie nobody reaped (a
    container whose first process does not reap orphans), is not."""
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    try:
        with open(f"/proc/{pid}/stat", encoding="utf-8") as handle:
            return handle.read().rsplit(")", 1)[1].split()[0] != "Z"
    except OSError:
        return True


class ShardTest(unittest.TestCase):
    def test_a_shard_ends_before_its_step(self):
        with open(
            os.path.join(mutation.ROOT, ".github", "workflows", "mutation.yml"),
            encoding="utf-8",
        ) as handle:
            step = handle.read().split("under mull-runner", 1)[1]
        minutes = int(step.split("timeout-minutes:", 1)[1].split()[0])
        self.assertLess(mutation.SHARD_LIMIT, (minutes - 5) * 60)


class ReportTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        # Two reports share mutant a1: the second report kills what the first lets live.
        make_report(
            os.path.join(self.dir.name, "one.sqlite"),
            [
                ("a1", "/x/lib/port/src/p.c", 10, mutation.PASSED),
                ("a2", "/x/lib/port/src/p.c", 11, mutation.FAILED),
                ("b1", "/x/lib/base/src/b.c", 5, mutation.NOT_COVERED),
                ("b2", "/x/lib/base/src/b.c", 6, mutation.TIMEDOUT),
                ("t1", "/x/tests/t.c", 1, mutation.PASSED),
            ],
        )
        os.mkdir(os.path.join(self.dir.name, "deep"))
        make_report(
            os.path.join(self.dir.name, "deep", "two.sqlite"),
            [("a1", "/x/lib/port/src/p.c", 10, mutation.FAILED)],
        )
        self.floors = os.path.join(self.dir.name, "floors.txt")

    def run_report(self, floors=None):
        args = ["report"]
        if floors is not None:
            with open(self.floors, "w", encoding="utf-8") as handle:
                handle.write(floors)
            args += ["--floors", self.floors]
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = mutation.main(["mutation.py", *args, self.dir.name])
        return code, out.getvalue(), err.getvalue()

    def test_merge_and_table(self):
        code, out, _ = self.run_report()
        self.assertEqual(code, 0)
        self.assertIn("| base | 2 | 1 | 1 | 50.0% |", out)
        self.assertIn("| port | 2 | 2 | 0 | 100.0% |", out)
        self.assertIn("| all | 4 | 3 | 1 | 75.0% |", out)
        self.assertNotIn("tests", out)
        self.assertIn("/x/lib/base/src/b.c:5:3 cxx_lt_to_le", out)

    def test_above_the_floor(self):
        self.assertEqual(self.run_report("port 100\nall 75\n# c\n")[0], 0)

    def test_below_the_floor(self):
        code, out, _ = self.run_report("port 101\n")
        self.assertEqual(code, 1)
        self.assertIn("mutation: port 100.0% is below its floor 101%", out)

    def test_floor_without_component(self):
        code, _, err = self.run_report("nosuch 50\n")
        self.assertEqual(code, 2)
        self.assertIn("nosuch", err)

    def test_no_report(self):
        with tempfile.TemporaryDirectory() as empty, contextlib.redirect_stderr(
            io.StringIO()
        ):
            self.assertEqual(mutation.main(["mutation.py", "report", empty]), 2)


class DealTest(unittest.TestCase):
    def test_longest_first_to_least_loaded(self):
        tests = [{"name": n} for n in ("a", "b", "c", "d")]
        costs = {"a": 100, "b": 60, "c": 50, "d": 40}
        shards = mutation.deal(tests, costs, 2)
        self.assertEqual(
            [[t["name"] for t in s] for s in shards], [["a", "d"], ["b", "c"]]
        )

    def test_unknown_test_counts_default(self):
        shards = mutation.deal([{"name": "x"}, {"name": "y"}], {}, 2)
        self.assertEqual([len(s) for s in shards], [1, 1])



class RunMullTest(unittest.TestCase):
    def test_report_dir_is_absolute(self):
        # Mull runs in the test's working directory, so a relative --out
        # must not reach it as a relative --report-dir (run 48708946136).
        seen = {}

        class Done:
            returncode = 0

        def fake_run(command, **kwargs):
            seen["dir"] = command[command.index("--report-dir") + 1]
            seen["cwd"] = kwargs.get("cwd")
            return Done()

        saved = mutation.subprocess.run
        mutation.subprocess.run = fake_run
        try:
            with tempfile.TemporaryDirectory() as elsewhere:
                test = {"name": "unit.x", "command": ["true"], "cwd": elsewhere, "env": {}}
                mutation.run_mull(test, "mutation-out", 1)
        finally:
            mutation.subprocess.run = saved
        self.assertTrue(os.path.isabs(seen["dir"]))
        self.assertEqual(seen["dir"], os.path.abspath("mutation-out"))


class PieceTest(unittest.TestCase):
    def test_file_of_pieces(self):
        pieces = mutation.read_pieces()
        self.assertEqual(len(set(pieces)), len(pieces))
        # Each test against each component, whole or by its files; a component that is
        # split has a line for every file that is there.
        by = {}
        for test, component, source in pieces:
            by.setdefault((test, component), []).append(source)
        self.assertEqual(len(by), 64)
        for (test, component), sources in by.items():
            if sources != [None]:
                src = os.path.join(mutation.ROOT, "lib", component, "src")
                there = [
                    os.path.relpath(os.path.join(at, name), src).replace(os.sep, "/")
                    for at, _, names in os.walk(src)
                    for name in names
                    if name.endswith(".c")
                ]
                self.assertEqual(sorted(sources), sorted(there), (test, component))
        self.assertEqual({p[0] for p in pieces}, set(mutation.SKIPPED))
        for test, component, source in pieces:
            self.assertTrue(
                os.path.isdir(os.path.join(mutation.ROOT, "lib", component, "src"))
            )
            if source:
                self.assertTrue(
                    os.path.isfile(
                        os.path.join(mutation.ROOT, "lib", component, "src", source)
                    )
                )

    def test_pieces_prints_the_numbers(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(mutation.main(["mutation.py", "pieces"]), 0)
        self.assertEqual(out.getvalue().strip(), str(list(range(1, len(mutation.read_pieces()) + 1))))

    def test_read_pieces_skips_comments_and_rejects_bad_lines(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "p.txt")
            with open(path, "w", encoding="utf-8") as handle:
                handle.write("# c\n\nunit.a port\nunit.b base diag/report.c\n")
            self.assertEqual(
                mutation.read_pieces(path),
                [("unit.a", "port", None), ("unit.b", "base", "diag/report.c")],
            )
            with open(path, "w", encoding="utf-8") as handle:
                handle.write("unit.a\n")
            with self.assertRaises(SystemExit):
                mutation.read_pieces(path)

    def test_configuration_is_narrowed(self):
        whole = mutation.piece_config(("unit.t", "port", None))
        self.assertIn("cxx_default", whole)
        self.assertIn("includePaths:\n  - '.*/lib/port/src/.*'\n", whole)
        self.assertEqual(whole.count("includePaths"), 1)
        one = mutation.piece_config(("unit.t", "base", "diag/report.c"))
        self.assertIn(r"  - '.*/lib/base/src/diag/report\.c$'", one)

    def test_include_matches_only_its_sources(self):
        import re

        regex = mutation.piece_include(("unit.t", "base", "diag/report.c"))
        self.assertTrue(re.fullmatch(regex, "/x/lib/base/src/diag/report.c"))
        self.assertFalse(re.fullmatch(regex, "/x/lib/base/src/diag/reportxc"))
        self.assertFalse(re.fullmatch(regex, "/x/lib/port/src/diag/report.c"))
        whole = mutation.piece_include(("unit.t", "port", None))
        self.assertTrue(re.fullmatch(whole, "/x/lib/port/src/a/b.c"))
        self.assertFalse(re.fullmatch(whole, "/x/lib/base/src/a.c"))

    def test_report_name(self):
        self.assertEqual(
            mutation.piece_report_name(("unit.t", "port", None)), "unit.t.port"
        )
        self.assertEqual(
            mutation.piece_report_name(("unit.t", "base", "diag/report.c")),
            "unit.t.base.diag_report_c",
        )

    def test_diff_configuration(self):
        text = mutation.diff_config("abc123", "/work/repo")
        self.assertIn("cxx_default", text)
        self.assertIn("gitDiffRef: 'abc123'\n", text)
        self.assertIn("gitProjectRoot: '/work/repo'\n", text)


class ListTestsTest(unittest.TestCase):
    def listed(self, skipped):
        names = ["unit.test_fuzz", "unit.test_roundtrip", "other.x"]
        tests = [
            {"name": n, "command": [os.path.realpath("/b/" + n)], "properties": []}
            for n in names
        ]

        class Done:
            stdout = __import__("json").dumps({"tests": tests})

        saved = mutation.subprocess.run
        mutation.subprocess.run = lambda *a, **k: Done()
        try:
            return [t["name"] for t in mutation.list_tests("/b", None, skipped=skipped)]
        finally:
            mutation.subprocess.run = saved

    def test_default_drops_the_skipped(self):
        self.assertEqual(self.listed(False), ["unit.test_roundtrip"])

    def test_skipped_keeps_only_them(self):
        self.assertEqual(self.listed(True), ["unit.test_fuzz"])


class LongTest(unittest.TestCase):
    def run_long(self, piece, found, unmutated=True, code=0, evidence=True):
        calls = {}
        saved = (
            mutation.build_with,
            mutation.list_tests,
            mutation.run_unmutated,
            mutation.run_mull,
        )
        test = {"name": "unit.test_starve", "command": ["t"], "cwd": ".", "env": []}

        def fake_build(build, text, workers, name):
            calls["config"] = text
            return os.path.join(build, name)

        def fake_list(build, pattern, skipped=False):
            calls["pattern"], calls["skipped"] = pattern, skipped
            return [test] if found else []

        def fake_mull(t, out, workers, config=None, name=None, transcript=None):
            calls["mull"] = (config, name)
            if evidence:
                transcript.write("No mutants found. Mutation score: infinitely high\n")
            return code, 3.0

        mutation.build_with = fake_build
        mutation.list_tests = fake_list
        mutation.run_unmutated = lambda t: unmutated
        mutation.run_mull = fake_mull
        try:
            with tempfile.TemporaryDirectory() as d, contextlib.redirect_stdout(
                io.StringIO()
            ), contextlib.redirect_stderr(io.StringIO()):
                status = mutation.main(
                    ["mutation.py", "long", "--build", d + "/b", "--out", d + "/o",
                     "--piece", str(piece), "--workers", "1"]
                )
                marker = None
                if os.path.exists(d + "/o/piece.txt"):
                    with open(d + "/o/piece.txt", encoding="utf-8") as handle:
                        marker = handle.read()
        finally:
            (
                mutation.build_with,
                mutation.list_tests,
                mutation.run_unmutated,
                mutation.run_mull,
            ) = saved
        return status, marker, calls

    def piece_of(self, test, component):
        pieces = mutation.read_pieces()
        return pieces.index((test, component, None)) + 1

    def test_a_finished_piece(self):
        n = self.piece_of("unit.test_starve", "port")
        status, marker, calls = self.run_long(n, True)
        self.assertEqual(status, 0)
        self.assertEqual(marker, "unit.test_starve port\nfinished zero\n")
        self.assertTrue(calls["skipped"])
        self.assertEqual(calls["pattern"], "^unit\\.test_starve$")
        self.assertTrue(calls["mull"][0].endswith("mull-piece.yml"))
        self.assertEqual(calls["mull"][1], "unit.test_starve.port")
        self.assertIn("/lib/port/src/", calls["config"])

    def test_a_piece_that_does_not_finish_has_no_marker(self):
        n = self.piece_of("unit.test_starve", "port")
        status, marker, _ = self.run_long(n, True, unmutated=False)
        self.assertEqual(status, 2)
        self.assertNotIn("finished", marker)

    def test_test_not_found(self):
        n = self.piece_of("unit.test_starve", "port")
        self.assertEqual(self.run_long(n, False)[0], 2)

    def test_runner_failure(self):
        n = self.piece_of("unit.test_starve", "port")
        status, marker, _ = self.run_long(n, True, code=1)
        self.assertEqual(status, 2)
        self.assertNotIn("finished", marker)

    def test_runner_zero_without_evidence_fails(self):
        n = self.piece_of("unit.test_starve", "port")
        status, marker, _ = self.run_long(n, True, evidence=False)
        self.assertEqual(status, 2)
        self.assertNotIn("finished", marker)

    def test_piece_out_of_range(self):
        self.assertEqual(self.run_long(len(mutation.read_pieces()) + 1, True)[0], 2)


class LongReportTest(unittest.TestCase):
    def test_valid_partial_and_failed_matrix(self):
        original = mutation.read_pieces
        piece = ("unit.example", "port", None)
        mutation.read_pieces = lambda: [piece]
        try:
            with tempfile.TemporaryDirectory() as root:
                out = os.path.join(root, "mutation-long-1")
                os.mkdir(out)
                cmd = ["mutation.py", "report-long", root]
                marker = os.path.join(out, "piece.txt")
                log = os.path.join(out, "mull.log")

                def run(extra=()):
                    stdout = io.StringIO()
                    with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(io.StringIO()):
                        return mutation.main(cmd + list(extra)), stdout.getvalue()

                self.assertEqual(run()[0], 2)
                with open(marker, "w", encoding="utf-8") as handle:
                    handle.write("unit.example port\nfinished zero\n")
                with open(log, "w", encoding="utf-8") as handle:
                    handle.write("runner stopped before producing a result\n")
                self.assertEqual(run()[0], 2)
                with open(log, "w", encoding="utf-8") as handle:
                    handle.write("No mutants found. Mutation score: infinitely high\n")
                self.assertIn("no eligible mutants", run()[1])
                self.assertEqual(run(("--matrix-result", "failure")), (2, ""))

                with open(marker, "w", encoding="utf-8") as handle:
                    handle.write("unit.example port\nfinished sqlite\n")
                make_report(
                    os.path.join(out, "unit.example.port.sqlite"),
                    [("m", "/x/lib/port/src/example.c", 1, mutation.FAILED)],
                )
                status, output = run()
                self.assertEqual(status, 0)
                self.assertIn("| port | 1 | 1 | 0 |", output)
        finally:
            mutation.read_pieces = original


class DiffTest(unittest.TestCase):
    def command(self, root, base="HEAD"):
        return ["mutation.py", "diff", "--build", root, "--out", root,
                "--base", base, "--workers", "1"]

    def test_unresolvable_base_does_not_build(self):
        with tempfile.TemporaryDirectory() as root:
            stderr = io.StringIO()
            with mock.patch.object(mutation, "build_with") as build, contextlib.redirect_stderr(stderr):
                status = mutation.main(self.command(root, "nonexistent-base-for-test"))
            self.assertEqual(status, 2)
            self.assertIn("no merge base", stderr.getvalue())
            build.assert_not_called()

    def test_each_diff_scores_only_its_own_reports(self):
        with tempfile.TemporaryDirectory() as root, mock.patch.object(
            mutation, "merge_base", return_value="a" * 40
        ):
            directories = []

            def run(tests, out, workers, config, limit, total):
                directories.append(out)
                if len(directories) == 1:
                    make_report(
                        os.path.join(out, "unit.example.sqlite"),
                        [("m", "/x/lib/port/src/example.c", 1, mutation.FAILED)],
                    )
                return 0

            with contextlib.ExitStack() as contexts:
                contexts.enter_context(mock.patch.object(mutation, "build_with", return_value="mull.yml"))
                contexts.enter_context(mock.patch.object(mutation, "list_tests", return_value=[{"name": "unit.example"}]))
                contexts.enter_context(mock.patch.object(mutation, "run_tests", side_effect=run))
                with contextlib.redirect_stdout(io.StringIO()) as first:
                    first_status = mutation.main(self.command(root))
                with contextlib.redirect_stdout(io.StringIO()) as second:
                    second_status = mutation.main(self.command(root))
            self.assertEqual((first_status, second_status), (0, 0))
            self.assertIn("1 mutants, 1 killed", first.getvalue())
            self.assertIn("0 mutants, 0 killed", second.getvalue())
            self.assertNotEqual(*directories)
            self.assertTrue(os.path.isfile(os.path.join(directories[0], "unit.example.sqlite")))

    def test_a_partial_diff_says_what_it_did_not_run(self):
        ran = []

        def run(tests, out, workers, config, limit, total):
            ran.extend(t["name"] for t in tests)
            make_report(
                os.path.join(out, "unit.a.sqlite"),
                [("m", "/x/lib/port/src/example.c", 1, mutation.PASSED)],
            )
            mutation.write_costs(os.path.join(out, "stopped.txt"), {"unit.slow": 0})
            return 0

        with tempfile.TemporaryDirectory() as root, contextlib.ExitStack() as contexts:
            for name, value in (
                ("merge_base", "a" * 40),
                ("build_with", "mull.yml"),
                ("list_tests", [{"name": "unit.slow"}, {"name": "unit.a"}]),
                ("read_costs", {"unit.slow": 900.0, "unit.a": 1.0}),
            ):
                contexts.enter_context(
                    mock.patch.object(mutation, name, return_value=value)
                )
            contexts.enter_context(
                mock.patch.object(mutation, "run_tests", side_effect=run)
            )
            stdout = contexts.enter_context(contextlib.redirect_stdout(io.StringIO()))
            self.assertEqual(mutation.main(self.command(root)), 0)
        self.assertEqual(ran, ["unit.a", "unit.slow"])
        self.assertIn("1 mutants, 0 killed", stdout.getvalue())
        self.assertIn("Stopped or not reached, so not scored", stdout.getvalue())
        self.assertIn("unit.slow", stdout.getvalue())

    def test_failed_diff_does_not_print_scores(self):
        with tempfile.TemporaryDirectory() as root, mock.patch.object(
            mutation, "merge_base", return_value="a" * 40
        ):
            with contextlib.ExitStack() as contexts:
                contexts.enter_context(mock.patch.object(mutation, "build_with", return_value="mull.yml"))
                contexts.enter_context(mock.patch.object(mutation, "list_tests", return_value=[{"name": "unit.example"}]))
                contexts.enter_context(mock.patch.object(mutation, "run_tests", return_value=2))
                stdout = contexts.enter_context(contextlib.redirect_stdout(io.StringIO()))
                stderr = contexts.enter_context(contextlib.redirect_stderr(io.StringIO()))
                status = mutation.main(self.command(root))
            self.assertEqual(status, 2)
            self.assertIn("incomplete diff run", stderr.getvalue())
            self.assertNotIn("killed", stdout.getvalue())


class TestLimitTest(unittest.TestCase):
    """A test over its limit is stopped, left out of the score and named
    (the maintainer, 2026-12-12: 60 minutes a test)."""

    def test_the_limit_is_an_hour(self):
        self.assertEqual(mutation.TEST_LIMIT, 60 * 60)

    @unittest.skipUnless(
        hasattr(os, "killpg"), "process groups are POSIX; Mull runs only on Linux"
    )
    def test_run_limited_kills_what_the_test_started(self):
        # A runner that leaves a child behind: at the limit both must go,
        # or a mutant would keep a shard busy after its test was stopped.
        with tempfile.TemporaryDirectory() as work:
            pidfile = os.path.join(work, "child")
            start = time.monotonic()
            code = mutation.run_limited(
                ["sh", "-c", f"sleep 60 & echo $! > {pidfile}; wait"],
                0.5,
                cwd=work,
            )
            self.assertIsNone(code)
            self.assertLess(time.monotonic() - start, 10)
            with open(pidfile, encoding="utf-8") as handle:
                child = int(handle.read())
            for _ in range(50):
                if not running(child):
                    break
                time.sleep(0.1)
            else:
                self.fail("the test's child outlived the limit")

    def test_run_limited_passes_the_exit_code(self):
        self.assertEqual(mutation.run_limited(["sh", "-c", "exit 3"], 30), 3)

    def test_run_limited_stops_the_group_when_interrupted(self):
        if not hasattr(os, "killpg"):
            self.skipTest("no process groups")
        with tempfile.TemporaryDirectory() as work:
            pidfile = os.path.join(work, "child")
            real_wait = subprocess.Popen.wait
            calls = []

            def interrupted(proc, timeout=None):
                if not calls:
                    calls.append(proc)
                    for _ in range(100):
                        if os.path.exists(pidfile) and os.path.getsize(pidfile) > 0:
                            break
                        time.sleep(0.05)
                    raise KeyboardInterrupt
                return real_wait(proc, timeout=timeout)

            with mock.patch.object(
                subprocess.Popen, "wait", interrupted
            ), self.assertRaises(KeyboardInterrupt):
                mutation.run_limited(
                    ["sh", "-c", f"sleep 60 & echo $! > {pidfile}; wait"], 30, cwd=work
                )
            with open(pidfile, encoding="utf-8") as handle:
                child = int(handle.read())
            for _ in range(50):
                if not running(child):
                    break
                time.sleep(0.1)
            else:
                self.fail("the test's child outlived the interrupt")

    def test_a_report_given_by_path_reads_the_stop_beside_it(self):
        with tempfile.TemporaryDirectory() as root:
            good = os.path.join(root, "unit.a.sqlite")
            slow = os.path.join(root, "unit.slow.sqlite")
            make_report(good, [("a1", "/x/lib/port/src/p.c", 10, mutation.FAILED)])
            make_report(slow, [("s1", "/x/lib/port/src/p.c", 11, mutation.PASSED)])
            with open(os.path.join(root, "stopped.txt"), "w", encoding="utf-8") as handle:
                handle.write("unit.slow 3600\n")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                code = mutation.main(["mutation.py", "report", good, slow])
        self.assertEqual(code, 0)
        self.assertIn("| all | 1 | 1 | 0 | 100.0% |", out.getvalue())
        self.assertIn("not scored (1):", out.getvalue())

    def test_a_report_of_only_stopped_tests_names_them(self):
        with tempfile.TemporaryDirectory() as root:
            with open(os.path.join(root, "stopped.txt"), "w", encoding="utf-8") as handle:
                handle.write("unit.slow 3600\n")
            out = io.StringIO()
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
                code = mutation.main(["mutation.py", "report", root])
        self.assertEqual(code, 0)
        self.assertIn("not scored (1):", out.getvalue())
        self.assertIn("unit.slow", out.getvalue())

    def test_a_rerun_forgets_its_tests_earlier_stop(self):
        tests = [{"name": "unit.quick", "command": ["true"], "cwd": ".", "env": {}}]
        with tempfile.TemporaryDirectory() as out, mock.patch.object(
            mutation, "run_unmutated", return_value=True
        ), mock.patch.object(
            mutation, "run_mull", lambda *a, **k: (0, 2.0)
        ), contextlib.redirect_stdout(io.StringIO()):
            with open(os.path.join(out, "stopped.txt"), "w", encoding="utf-8") as handle:
                handle.write("unit.quick 3600\nunit.other 3600\n")
            self.assertEqual(mutation.run_tests(tests, out, 1, limit=7), 0)
            self.assertEqual(
                mutation.read_costs(os.path.join(out, "stopped.txt")),
                {"unit.other": 3600.0},
            )

    def test_a_test_that_is_not_reached_in_the_total_is_named(self):
        names = ["unit.first", "unit.second", "unit.third"]
        tests = [{"name": n, "command": ["true"], "cwd": ".", "env": {}} for n in names]
        clock = [0.0]
        limits = []

        def fake_mull(test, out, workers, config=mutation.CONFIG, limit=None):
            limits.append(limit)
            clock[0] += min(8.0, limit)
            return (0, 8.0) if limit >= 8 else (None, limit)

        with tempfile.TemporaryDirectory() as out, mock.patch.object(
            mutation, "run_unmutated", return_value=True
        ), mock.patch.object(mutation, "run_mull", fake_mull), mock.patch.object(
            mutation.time, "monotonic", lambda: clock[0]
        ), contextlib.redirect_stdout(io.StringIO()) as printed:
            self.assertEqual(mutation.run_tests(tests, out, 1, limit=9, total=12), 0)
            self.assertEqual(limits, [9, 4.0])
            self.assertEqual(
                mutation.read_costs(os.path.join(out, "stopped.txt")),
                {"unit.second": 4.0, "unit.third": 0.0},
            )
        self.assertIn("mutation: unit.third not reached", printed.getvalue())

    def test_a_stopped_test_is_named_and_not_scored(self):
        tests = [
            {"name": "unit.slow", "command": ["true"], "cwd": ".", "env": {}},
            {"name": "unit.quick", "command": ["true"], "cwd": ".", "env": {}},
        ]

        def fake_mull(test, out, workers, config=mutation.CONFIG, limit=None):
            self.assertEqual(limit, 7)
            if test["name"] == "unit.slow":
                # Whatever a stopped runner left behind must not be scored.
                open(os.path.join(out, "unit.slow.sqlite"), "w").close()
                return None, 7.0
            return 0, 2.0

        with tempfile.TemporaryDirectory() as out, mock.patch.object(
            mutation, "run_unmutated", return_value=True
        ), mock.patch.object(mutation, "run_mull", fake_mull), contextlib.redirect_stdout(
            io.StringIO()
        ) as printed:
            status = mutation.run_tests(tests, out, 1, limit=7)
            self.assertEqual(status, 0)
            self.assertFalse(os.path.exists(os.path.join(out, "unit.slow.sqlite")))
            with open(os.path.join(out, "stopped.txt"), encoding="utf-8") as handle:
                self.assertEqual(handle.read(), "unit.slow 7\n")
            self.assertEqual(
                mutation.read_costs(os.path.join(out, "costs.txt")),
                {"unit.slow": 7.0, "unit.quick": 2.0},
            )
        self.assertIn("mutation: unit.slow stopped at the limit", printed.getvalue())

    def test_the_report_names_stopped_tests_and_skips_their_reports(self):
        with tempfile.TemporaryDirectory() as root:
            shard = os.path.join(root, "mutation-3")
            os.mkdir(shard)
            make_report(
                os.path.join(shard, "unit.a.sqlite"),
                [("a1", "/x/lib/port/src/p.c", 10, mutation.FAILED)],
            )
            make_report(
                os.path.join(shard, "unit.slow.sqlite"),
                [("s1", "/x/lib/port/src/p.c", 11, mutation.PASSED)],
            )
            with open(os.path.join(shard, "stopped.txt"), "w", encoding="utf-8") as handle:
                handle.write("unit.slow 3600\n")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                code = mutation.main(["mutation.py", "report", root])
        self.assertEqual(code, 0)
        self.assertIn("| all | 1 | 1 | 0 | 100.0% |", out.getvalue())
        self.assertIn("Stopped at the 60-minute limit, not scored (1):", out.getvalue())
        self.assertIn("unit.slow", out.getvalue())


if __name__ == "__main__":
    unittest.main()
