"""Offline fixtures for the survey table's form check (P-10, D-166)."""

import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_survey

ROOT = Path(__file__).resolve().parents[2]

HEAD = (
    "| # | idea | library, file:line at <commit> | ConfigForge, file:line "
    "| cell | the library's figure | ConfigForge's figure | verdict |\n"
    "|---|---|---|---|---|---|---|---|\n"
)


def row(n=1, cell="json/mixed/4", verdict="`already here`"):
    return (
        "| %d | an idea | a.c:1-9 at abc | b.c:2 | %s | 1 MiB/s | 2 | %s |\n"
        % (n, cell, verdict)
    )


def page(rows, heading="### What the fastest libraries do"):
    return "# Performance\n\n%s\n\nprose\n\n%s%s\nafter\n" % (heading, HEAD, rows)


class SurveyTest(unittest.TestCase):
    def run_check(self, text, cells=None):
        cells = {"json/mixed/4": 1} if cells is None else cells
        with tempfile.TemporaryDirectory() as temp:
            doc, base = Path(temp) / "doc.md", Path(temp) / "base.json"
            doc.write_text(text, encoding="utf-8")
            base.write_text(json.dumps({"schema": 1, "cells": cells}), encoding="utf-8")
            out, err = io.StringIO(), io.StringIO()
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                code = check_survey.main([str(doc), str(base)])
        return code, err.getvalue()

    def test_good_table(self):
        rows = (
            row(1)
            + row(2, "-", "`take as a lanes operation`")
            + row(3, verdict="`take as a layer operation`")
            + row(4, verdict="`JSON only`")
            + row(5, verdict="`not taken: needs 4 bytes of index per byte`")
        )
        self.assertEqual(self.run_check(page(rows)), (0, ""))

    def test_bad_verdict(self):
        code, err = self.run_check(page(row(1) + row(2, verdict="`maybe later`")))
        self.assertEqual(code, 1)
        self.assertEqual(err.count("\n"), 1)
        self.assertIn("check_survey: row 2: ", err)
        self.assertIn("verdict", err)

    def test_not_taken_needs_a_reason(self):
        for v in ("`not taken`", "`not taken: `", "`not taken:`"):
            code, err = self.run_check(page(row(1, verdict=v)))
            self.assertEqual(code, 1, v)
            self.assertIn("check_survey: row 1: ", err)

    def test_unknown_cell(self):
        code, err = self.run_check(page(row(1, cell="json/nope/4")))
        self.assertEqual(code, 1)
        self.assertIn("check_survey: row 1: ", err)
        self.assertIn("json/nope/4", err)

    def test_missing_heading(self):
        code, err = self.run_check(page(row(1), heading="### Something else"))
        self.assertEqual(code, 1)
        self.assertIn("check_survey: ", err)
        self.assertIn("What the fastest libraries do", err)

    def test_wrong_cell_count(self):
        code, err = self.run_check(page("| 1 | idea | a | b | json/mixed/4 | x | y |\n"))
        self.assertEqual(code, 1)
        self.assertIn("check_survey: row 1: ", err)
        self.assertIn("8 cells", err)

    def test_empty_cell(self):
        text = page("| 1 | idea |  | b | - | x | y | `already here` |\n")
        code, err = self.run_check(text)
        self.assertEqual(code, 1)
        self.assertIn("check_survey: row 1: ", err)

    def test_no_rows(self):
        code, err = self.run_check(page(""))
        self.assertEqual(code, 1)
        self.assertIn("no rows", err)

    def test_usage(self):
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            self.assertEqual(check_survey.main(["only-one"]), 1)
        self.assertIn("usage", err.getvalue())

    def test_the_committed_table(self):
        doc = ROOT / "docs" / "Performance.md"
        base = ROOT / "bench" / "baseline" / "instructions.json"
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            code = check_survey.main([str(doc), str(base)])
        self.assertEqual((code, err.getvalue()), (0, ""))


if __name__ == "__main__":
    unittest.main()
