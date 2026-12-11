#!/usr/bin/env python3
"""Tests of `lead.py` (P-12, D-168): the README's speed lines are computed from
bench/lead.json, wins first. Run by the `bench.lead` test:

    python3 -m unittest scripts/bench/test_lead.py
"""

import contextlib
import io
import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import lead


def speed(lib, fmt, mib_s):
    return {
        "lib": lib,
        "format": fmt,
        "doc": "mixed",
        "size_mib": 16,
        "mode": "speed",
        "accepted": True,
        "mib_s": mib_s,
    }


def memory(lib, fmt, kib):
    return {
        "lib": lib,
        "format": fmt,
        "doc": "mixed",
        "size_mib": 16,
        "mode": "memory",
        "accepted": True,
        "peak_growth_kib": kib,
    }


FIXTURE = {
    "schema": 1,
    "kind": "full",
    "cells": [
        speed("configforge", "json", 120.0),
        speed("yyjson", "json", 100.0),
        speed("rapidjson", "json", 60.0),
        speed("configforge", "yaml", 80.0),
        speed("libyaml", "yaml", 100.0),
    ],
}

README = "# T\n\n## How fast\n\n<!-- bench:lead:begin -->\nold\n<!-- bench:lead:end -->\n\n## Design\n"


def run(argv):
    out = io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
        rc = lead.main(argv)
    return rc, out.getvalue()


class LeadTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        self.json = os.path.join(self.dir.name, "lead.json")
        self.readme = os.path.join(self.dir.name, "README.md")
        self.put(FIXTURE)
        with open(self.readme, "w", encoding="utf-8") as f:
            f.write(README)

    def put(self, doc):
        with open(self.json, "w", encoding="utf-8") as f:
            json.dump(doc, f)

    def block(self):
        with open(self.readme, encoding="utf-8") as f:
            text = f.read()
        return text.split("<!-- bench:lead:begin -->\n")[1].split(
            "<!-- bench:lead:end -->"
        )[0]

    def test_lines_wins_first(self):
        lines = lead.lines(FIXTURE["cells"])
        self.assertEqual(lines[0], "- **JSON parse:** 1.2x yyjson")
        self.assertEqual(lines[1], "- YAML parse: behind libyaml by 1.3x")
        self.assertEqual(len(lines), 2)

    def test_memory_smaller_is_better_and_print_absent(self):
        cells = FIXTURE["cells"] + [
            memory("configforge", "json", 1000),
            memory("yyjson", "json", 2500),
        ]
        lines = lead.lines(cells)
        self.assertEqual(lines[0], "- **JSON memory:** 2.5x yyjson")
        self.assertFalse([x for x in lines if "print" in x])

    def test_zero_memory_growth_is_a_measurement(self):
        def mem(ours, other):
            return lead.lines(
                [
                    memory("configforge", "cbor", ours),
                    memory("tinycbor", "cbor", other),
                ]
            )

        self.assertEqual(
            mem(1000, 0),
            ["- CBOR memory: tinycbor grew by 0 KiB; ConfigForge by 1000 KiB"],
        )
        self.assertEqual(
            mem(0, 1000),
            ["- **CBOR memory:** ConfigForge grew by 0 KiB; tinycbor by 1000 KiB"],
        )
        self.assertEqual(mem(0, 0), [])
        gone = memory("tinycbor", "cbor", 0)
        del gone["peak_growth_kib"]
        self.assertEqual(lead.lines([memory("configforge", "cbor", 1000), gone]), [])

    def test_losses_by_ratio_ascending(self):
        cells = [
            speed("configforge", "toml", 50.0),
            speed("tomlc17", "toml", 100.0),
            speed("configforge", "ini", 90.0),
            speed("inih", "ini", 100.0),
        ]
        lines = lead.lines(cells)
        self.assertEqual(
            lines,
            [
                "- INI parse: behind inih by 1.1x",
                "- TOML parse: behind tomlc17 by 2.0x",
            ],
        )

    def test_empty_cells(self):
        self.put({"schema": 1, "kind": "full", "cells": []})
        self.assertEqual(run(["--write", self.readme, "--lead", self.json])[0], 0)
        self.assertEqual(
            self.block().strip(),
            "No weekly run has finished yet; the lines appear here after the first.",
        )

    def test_write_then_check(self):
        self.assertEqual(run(["--check", self.readme, "--lead", self.json])[0], 1)
        self.assertEqual(run(["--write", self.readme, "--lead", self.json])[0], 0)
        self.assertIn(
            "- **JSON parse:** 1.2x yyjson\n- YAML parse: behind libyaml by 1.3x\n",
            self.block(),
        )
        self.assertIn("[the benchmark page](docs/Performance.md).", self.block())
        self.assertEqual(run(["--check", self.readme, "--lead", self.json])[0], 0)
        changed = json.loads(json.dumps(FIXTURE))
        changed["cells"][0]["mib_s"] = 300.0
        self.put(changed)
        rc, out = run(["--check", self.readme, "--lead", self.json])
        self.assertEqual(rc, 1)
        self.assertIn("lead: README.md differs from bench/lead.json", out)

    def test_no_markers(self):
        with open(self.readme, "w", encoding="utf-8") as f:
            f.write("# T\n")
        rc, out = run(["--write", self.readme, "--lead", self.json])
        self.assertEqual(rc, 2)
        self.assertIn("lead: no markers in README.md", out)

    def test_cut_keeps_only_what_is_read(self):
        src = os.path.join(self.dir.name, "full.json")
        extra = dict(speed("yyjson", "json", 1.0), doc="strings-plain")
        big = {
            "schema": 1,
            "kind": "full",
            "commit": "x" * 40,
            "sizes": [1],
            "cells": FIXTURE["cells"]
            + [extra, dict(speed("a", "json", 2.0), size_mib=1)],
        }
        with open(src, "w", encoding="utf-8") as f:
            json.dump(big, f)
        rc, out = run(["--cut", src])
        self.assertEqual(rc, 0)
        cut = json.loads(out)
        self.assertEqual(sorted(cut), ["cells", "kind", "schema"])
        self.assertEqual(len(cut["cells"]), 5)

    def test_cut_refuses_a_run_without_the_workload(self):
        # A run started with other sizes (bench.yml's `sizes` input) is still
        # published as bench-full-gcc; its cut would be empty and --write would
        # erase the README's lines. It is refused instead.
        src = os.path.join(self.dir.name, "full.json")
        small = {
            "schema": 1,
            "kind": "full",
            "cells": [dict(c, size_mib=1) for c in FIXTURE["cells"]],
        }
        with open(src, "w", encoding="utf-8") as f:
            json.dump(small, f)
        rc, out = run(["--cut", src])
        self.assertEqual(rc, 2)
        self.assertIn("no ConfigForge cell of mixed at 16 MiB", out)
        self.assertNotIn('"cells"', out)

    def test_cut_refuses_a_cell_without_its_measure(self):
        # A memory cell without peak_growth_kib would drop the README's
        # memory line in silence (P-12's "stop if"); zero is a measure.
        src = os.path.join(self.dir.name, "full.json")
        cell = memory("configforge", "json", 0)
        cells = [dict(c) for c in FIXTURE["cells"]] + [cell]
        with open(src, "w", encoding="utf-8") as f:
            json.dump({"schema": 1, "kind": "full", "cells": cells}, f)
        rc, out = run(["--cut", src])
        self.assertEqual(rc, 0, out)
        del cell["peak_growth_kib"]
        with open(src, "w", encoding="utf-8") as f:
            json.dump({"schema": 1, "kind": "full", "cells": cells}, f)
        rc, out = run(["--cut", src])
        self.assertEqual(rc, 2)
        self.assertIn("configforge json memory at mixed 16 MiB has no peak_growth_kib", out)
        self.assertNotIn('"cells"', out)


if __name__ == "__main__":
    unittest.main()
