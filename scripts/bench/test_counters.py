"""Offline tests for the counters' page: what is read, and what is called proven."""

import argparse
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import counters


class Counters(unittest.TestCase):
    def test_stat(self):
        text = (
            "# started\n"
            "120,,cycles:u,100,100.00,,\n"
            "<not supported>,,branch-misses:u,0,100.00,,\n"
            "7,,cpu_core/instructions/u,1,50.00,,\n"
            "<not counted>,,cpu_atom/instructions/u,0,0.00,,\n"
        )
        want = {"cycles": 120, "branch-misses": None, "instructions": 7}
        self.assertEqual(counters.parse_stat(text), want)

    def test_report(self):
        text = "# x\n    61.50%  [.] cf_text_utf8_valid     -      -\n"
        text += "     3.00%  [.] int (anonymous namespace)::a::b<c<1>>(int, d*) const\n"
        want = [(61.5, "cf_text_utf8_valid"), (3.0, "b")]
        self.assertEqual(counters.parse_report(text), want)

    def test_annotate(self):
        text = (
            "Events shown:     Ir Bc Bcm\n"
            "100 (100.0%) 10 (100.0%) 4 (100.0%)  PROGRAM TOTALS\n"
            "60 (60.00%)  2 (20.00%) 1 (25.00%)  ???:space_words [/a/b]\n"
            "30 (30.00%)  6 (60.00%) 2 (50.00%)  x.c:js_object\n"
            "10 (10.00%)  2 (20.00%) 1 (25.00%)  y.h:js_object\n"
            " 1 ( 1.00%)  .          .           x.c:none\n"
        )
        self.assertEqual(
            counters.parse_annotate(text, "Bcm"),
            [(75.0, "js_object"), (25.0, "space_words")],
        )
        self.assertEqual(counters.parse_annotate(text, "Bim"), [])

    def test_verdict(self):
        old = [100.0] * 10
        self.assertEqual(counters.verdict(old, [110.0] * 10, 0.01)[2], "faster")
        self.assertEqual(counters.verdict(old, [90.0] * 10, 0.01)[2], "slower")
        # under the least change, and rounds that do not agree
        self.assertEqual(counters.verdict(old, [100.5] * 10, 0.01)[2], "not proven")
        mixed = [110.0] * 7 + [90.0] * 3
        self.assertEqual(counters.verdict(old, mixed, 0.01)[2], "not proven")

    def test_page_without_counters(self):
        a, b = ("old", "configforge"), ("new", "configforge")
        args = argparse.Namespace(
            exe=["old", "new"], lib=["configforge"], least=0.01, penalty=15.0, top=6
        )
        data = {
            a: {"speed": [10.0, 10.0], "per": {}, "reads": True},
            b: {"speed": [20.0, 20.0], "per": {}, "reads": True},
        }
        text = counters.page(
            "x/d.json", [a, b], data, {a: [("time", [(50.0, "f"), (0.1, "g")])]}, args
        )
        self.assertIn("| configforge, first | 10 | 0% | - | - | - | - | - | - |", text)
        self.assertIn("the second is **faster**, +100.0%", text)
        self.assertIn("by time: `f` 50%\n", text)

    def test_page_with_counters(self):
        c = ("e", "configforge")
        args = argparse.Namespace(
            exe=["e"], lib=["configforge"], least=0.01, penalty=15.0, top=6
        )
        per = {"cycles": 2.0, "instructions": 5.0, "branch-misses": 0.04}
        text = counters.page(
            "d.json", [c], {c: {"speed": [10.0], "per": per, "reads": False}}, {}, args
        )
        self.assertIn("| 2.00 | 5.00 | 2.50 | 40.00 | 30% | - |", text)
        self.assertIn("Every case refuses", text)


if __name__ == "__main__":
    unittest.main()
