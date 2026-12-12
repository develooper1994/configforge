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
import sys
import tempfile
import unittest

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

if __name__ == "__main__":
    unittest.main()
