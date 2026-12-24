#!/usr/bin/env python3
"""Tests of `backlog.py` (D-251). Run by CI's `gates` job:

    python3 -m unittest scripts/check/test_backlog.py
"""

import contextlib
import io
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import backlog

BASE = """tool | cppcheck | 2.19
ignore | 8.7 | a whole program
10.4 | lib/a.c | 5 | backlog | not yet examined
12.1 | lib/a.c | 3 | backlog | not yet examined
15.5 | lib/a.c | 9 | deviation | house style
"""


def run(head):
    """main() on BASE and head; return (code, stdout)."""
    with tempfile.TemporaryDirectory() as tmp:
        b = os.path.join(tmp, "base.txt")
        h = os.path.join(tmp, "head.txt")
        with open(b, "w", encoding="utf-8") as f:
            f.write(BASE)
        with open(h, "w", encoding="utf-8") as f:
            f.write(head)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = backlog.main(["backlog.py", b, h])
    return code, out.getvalue()


class Backlog(unittest.TestCase):
    def test_same(self):
        self.assertEqual(run(BASE)[0], 0)

    def test_down_passes(self):
        self.assertEqual(run(BASE.replace("| 5 | backlog", "| 4 | backlog"))[0], 0)

    def test_up_fails(self):
        code, out = run(BASE.replace("| 5 | backlog", "| 6 | backlog"))
        self.assertEqual(code, 1)
        self.assertIn("rule 10.4 in lib/a.c grew from 5 to 6", out)

    def test_new_row_fails(self):
        code, out = run(BASE + "11.5 | lib/b.c | 1 | backlog | not yet examined\n")
        self.assertEqual(code, 1)
        self.assertIn("rule 11.5 in lib/b.c grew from 0 to 1", out)

    def test_deviation_growth_is_not_backlog(self):
        self.assertEqual(run(BASE.replace("| 9 | deviation", "| 12 | deviation"))[0], 0)

    def test_backlog_to_deviation_passes(self):
        self.assertEqual(run(BASE.replace("| 3 | backlog | not yet examined",
                                          "| 3 | deviation | D-1"))[0], 0)

    def test_missing_file(self):
        self.assertEqual(backlog.main(["backlog.py", "/nonexistent"]), 2)


if __name__ == "__main__":
    unittest.main()
