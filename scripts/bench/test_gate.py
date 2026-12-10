"""Tests of scripts/bench/gate.py (D-111): the gate on instructions.

Run by CI's bench-gate job and by ordinary CTest as bench.gate:

    python3 -m unittest scripts/bench/test_gate.py
"""

import contextlib
import io
import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import gate

CELL = "json/mixed/4"
BASE = 4100000000
COMPILER = "gcc (Ubuntu 15.2.0-16ubuntu1) 15.2.0"
LIBC = "ldd (Ubuntu GLIBC 2.43-0ubuntu1) 2.43"


def results(instructions, compiler=COMPILER, libc=LIBC):
    return {
        "schema": 1,
        "kind": "quick",
        "compiler": {"id": "gcc", "version": compiler, "flags": "shipped"},
        "machine": {"libc": libc},
        "cells": [
            {
                "lib": "configforge",
                "format": "json",
                "doc": "mixed",
                "size_mib": 4,
                "mode": "count",
                "accepted": True,
                "instructions": instructions,
            },
            {
                "lib": "configforge",
                "format": "json",
                "doc": "mixed",
                "size_mib": 1,
                "mode": "speed",
                "mib_s": 100.0,
            },
        ],
    }


def baseline(instructions=BASE, compiler=COMPILER, libc=LIBC):
    return {
        "schema": 1,
        "commit": "0" * 40,
        "toolchain": {"compiler": compiler, "libc": libc},
        "cells": {CELL: instructions},
    }


class GateTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)

    def write(self, name, obj):
        path = os.path.join(self.dir.name, name)
        with open(path, "w", encoding="utf-8") as f:
            json.dump(obj, f)
        return path

    def run_gate(self, args):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = gate.main(args)
        return rc, out.getvalue()

    def test_111_percent_fails_with_the_message(self):
        r = self.write("r.json", results(5123456789))
        b = self.write("b.json", baseline())
        rc, out = self.run_gate([r, b])
        self.assertEqual(rc, 1)
        self.assertEqual(
            out.strip(),
            "bench gate: json/mixed/4: 5123456789 instructions, baseline "
            "4100000000 (+25.0%, limit +10%)",
        )

    def test_exactly_the_limit_and_109_percent_pass(self):
        b = self.write("b.json", baseline(1000))
        for n in (1090, 1100):
            r = self.write("r.json", results(n))
            rc, out = self.run_gate([r, b])
            self.assertEqual(rc, 0, out)
            self.assertEqual(out.strip(), "")

    def test_94_percent_passes_with_a_warning(self):
        r = self.write("r.json", results(940))
        b = self.write("b.json", baseline(1000))
        rc, out = self.run_gate([r, b])
        self.assertEqual(rc, 0)
        self.assertEqual(
            out.strip(),
            "bench gate: json/mixed/4: 6.0% fewer instructions than the "
            "baseline: run scripts/bench/gate.py --write and commit it",
        )

    def test_another_compiler_is_exit_3_and_compares_nothing(self):
        other = "clang version 21.1.0"
        r = self.write("r.json", results(9999999999, compiler=other))
        b = self.write("b.json", baseline())
        rc, out = self.run_gate([r, b])
        self.assertEqual(rc, 3)
        self.assertEqual(
            out.strip(),
            f"bench gate: the baseline is for {COMPILER}, {LIBC}; this runner has {other}, {LIBC}: "
            "regenerate it with scripts/bench/gate.py --write and commit it",
        )

    def test_another_libc_is_exit_3(self):
        r = self.write("r.json", results(1000, libc="musl libc (x86_64) Version 1.2.5"))
        b = self.write("b.json", baseline(1000))
        rc, _ = self.run_gate([r, b])
        self.assertEqual(rc, 3)

    def test_a_new_version_of_the_same_tools_compares_the_counts(self):
        # tools are named, not pinned: GCC is GCC, glibc is glibc
        r = self.write(
            "r.json",
            results(
                1000,
                compiler="c++ (Ubuntu 16.1.0-1ubuntu1) 16.1.0",
                libc="ldd (Ubuntu GLIBC 2.43-2ubuntu2.8) 2.43",
            ),
        )
        b = self.write("b.json", baseline(1000))
        rc, _ = self.run_gate([r, b])
        self.assertEqual(rc, 0)
        r = self.write("r.json", results(2000, compiler="gcc (GCC) 16.1.0"))
        rc, _ = self.run_gate([r, b])
        self.assertEqual(rc, 1)

    def test_no_baseline_file_is_exit_0_with_its_message(self):
        r = self.write("r.json", results(1000))
        rc, out = self.run_gate([r, os.path.join(self.dir.name, "none.json")])
        self.assertEqual(rc, 0)
        self.assertEqual(
            out.strip(),
            "bench gate: no baseline yet; the results are the artifact "
            "bench-quick: run scripts/bench/gate.py --write on it and commit "
            "the file",
        )

    def test_write_makes_a_baseline_that_then_passes(self):
        r = self.write("r.json", results(1234567))
        out_path = os.path.join(self.dir.name, "base.json")
        rc, _ = self.run_gate(["--write", r, out_path])
        self.assertEqual(rc, 0)
        with open(out_path, encoding="utf-8") as f:
            b = json.load(f)
        self.assertEqual(b["cells"], {CELL: 1234567})
        self.assertEqual(b["toolchain"], {"compiler": COMPILER, "libc": LIBC})
        rc, out = self.run_gate([r, out_path])
        self.assertEqual(rc, 0)
        self.assertEqual(out.strip(), "")

    def test_missing_baseline_cell_does_not_pass(self):
        res = results(1000)
        res["cells"].pop(0)
        r = self.write("r.json", res)
        b = self.write("b.json", baseline(1000))
        rc, out = self.run_gate([r, b])
        self.assertEqual(rc, 1, out)
        self.assertIn(f"{CELL}: not in the results", out)

    def test_unaccepted_and_invalid_counts_fail_the_gate(self):
        b = self.write("b.json", baseline(1000))
        for edits in ({"accepted": False}, {"accepted": None},
                      {"instructions": None}, {"instructions": True},
                      {"instructions": 0}, {"instructions": -1},
                      {"instructions": 1000.5}, {"instructions": "1000"}):
            with self.subTest(edits=edits):
                res = results(1000)
                res["cells"][0].update(edits)
                r = self.write("r.json", res)
                rc, out = self.run_gate([r, b])
                self.assertEqual(rc, 2, out)
                self.assertIn(CELL, out)

    def test_duplicate_count_cannot_replace_a_regression(self):
        res = results(1200)
        res["cells"].append({**res["cells"][0], "instructions": 1000})
        r = self.write("r.json", res)
        b = self.write("b.json", baseline(1000))
        rc, out = self.run_gate([r, b])
        self.assertEqual(rc, 2, out)
        self.assertIn("duplicate", out)

    def test_write_refuses_unaccepted_results_without_touching_the_baseline(self):
        res = results(1000)
        res["cells"][0]["accepted"] = False
        r = self.write("r.json", res)
        path = self.write("b.json", baseline())
        rc, out = self.run_gate(["--write", r, path])
        self.assertEqual(rc, 2, out)
        self.assertIn(CELL, out)
        with open(path, encoding="utf-8") as stream:
            self.assertEqual(json.load(stream), baseline())

    def test_bad_baseline_counts_are_not_comparisons(self):
        r = self.write("r.json", results(1000))
        for bad in ({}, {CELL: 0}, {CELL: True}):
            with self.subTest(cells=bad):
                b = self.write("b.json", {**baseline(), "cells": bad})
                rc, out = self.run_gate([r, b])
                self.assertEqual(rc, 2, out)
                self.assertIn("baseline", out)

    def test_only_the_4_mib_count_cells_are_gated(self):
        # a speed cell, and a count cell of another size, are never compared
        res = results(1000)
        res["cells"].append(
            {"lib": "configforge", "format": "yaml", "doc": "mixed",
             "size_mib": 1, "mode": "count", "instructions": 10**12}
        )
        r = self.write("r.json", res)
        b = self.write("b.json", baseline(1000))
        rc, out = self.run_gate([r, b])
        self.assertEqual(rc, 0, out)


if __name__ == "__main__":
    unittest.main()
