#!/usr/bin/env python3
"""Tests of `page.py --validate` (L-9): a results file is untrusted data.

.github/workflows/bench.yml reads CI's artifact bench-quick with a token that
writes, and scripts/bench/publish.sh makes a path and a commit message from
its fields, so `--validate` must refuse every field that is not exactly what
run.py writes. Run by CI's bench-gate job:

    python3 -m unittest scripts/bench/test_page.py
"""

import contextlib
import copy
import io
import json
import os
import sys
import tempfile
import unittest
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import page
import run

GOOD = {
    "schema": 1,
    "kind": "quick",
    "commit": "0123456789abcdef0123456789abcdef01234567",
    "committed_at": "2026-11-24T10:20:30Z",
    "run_id": "1234567890",
    "machine": {},
    "compiler": {"id": "gcc", "version": "gcc 15", "flags": "shipped"},
    "libraries": [],
    "cells": [{"lib": "configforge", "format": "json", "doc": "mixed", "size_mib": 4, "mode": "parse"}],
}

WHOLE = [
    {"lib": "configforge", "load_us": 23.0, "lookup_ns": 22.3, "peak_kib": 480, "bytes_added": 696320},
    {"lib": "libconfig", "load_us": 15.0, "lookup_ns": 65.5, "peak_kib": 584, "bytes_added": 45056},
]


def validate(results):
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "results.json")
        with open(path, "w", encoding="utf-8") as handle:
            json.dump(results, handle)
        with contextlib.redirect_stdout(io.StringIO()):
            return page.validate(path)


def changed(**fields):
    r = copy.deepcopy(GOOD)
    r.update(fields)
    return r


class ValidateTest(unittest.TestCase):
    def test_what_run_py_writes_passes(self):
        self.assertEqual(validate(GOOD), 0)
        full = changed(kind="full", compiler={"id": "clang", "version": "x", "flags": "native"})
        self.assertEqual(validate(full), 0)

    def test_an_accepted_lookup_counts_every_requested_key(self):
        cell = dict(GOOD["cells"][0], mode="lookup", accepted=True,
                    lookups=3, found=3, ns_per_lookup=12.5, parse_ms=40.0)
        self.assertEqual(validate(changed(kind="full", cells=[cell])), 0)
        for counts in ({"found": 2}, {"found": 3.0}, {"found": None},
                       {"lookups": True, "found": True},
                       {"lookups": 0, "found": 0}):
            with self.subTest(counts=counts):
                self.assertEqual(validate(changed(kind="full", cells=[dict(cell, **counts)])), 1)

    def test_accepted_lookup_requires_measured_fields(self):
        cell = dict(GOOD["cells"][0], mode="lookup", accepted=True, lookups=3, found=3,
                    ns_per_lookup=12.5, parse_ms=40.0)
        for fields in ({"parse_ms": None}, {"ns_per_lookup": -1},
                       {"ns_per_lookup": float("nan")},
                       {"ns_per_lookup": float("inf")}):
            with self.subTest(fields=fields):
                self.assertEqual(validate(changed(kind="full", cells=[dict(cell, **fields)])), 1)

    def test_lookup_table_does_not_print_noise_or_refusal_as_fast(self):
        cell = dict(GOOD["cells"][0], mode="lookup", size_mib=16, accepted=True,
                    lookups=3, found=3, ns_per_lookup=0, parse_ms=10.0, noise=True)
        rejected = dict(cell, lib="another", accepted=False, found=2)
        table = "\n".join(page.lookup_table({"cells": [cell, rejected]}))
        self.assertIn("| 3/3 | - (noise) | 10.00 |", table)
        self.assertIn("| 2/3 | - | - |", table)
        self.assertEqual(page.lookup_table(GOOD), [])

    def test_a_refused_lookup_can_report_partial_counts(self):
        cell = dict(GOOD["cells"][0], mode="lookup", accepted=False,
                    lookups=3, found=2)
        self.assertEqual(validate(changed(kind="full", cells=[cell])), 0)

    def test_a_whole_row_has_its_five_members_and_numbers(self):
        self.assertEqual(validate(changed(kind="full", whole=WHOLE)), 0)
        self.assertEqual(validate(changed(kind="full", whole=[])), 0)
        for fields in ({"load_us": None}, {"lookup_ns": float("nan")}, {"peak_kib": -1},
                       {"bytes_added": "1"}, {"lib": "another"}, {"lib": 1}):
            with self.subTest(fields=fields):
                self.assertEqual(validate(changed(kind="full", whole=[dict(WHOLE[0], **fields)])), 1)
        short = {k: v for k, v in WHOLE[0].items() if k != "load_us"}
        for whole in ([short], {}, [1]):
            self.assertEqual(validate(changed(kind="full", whole=whole)), 1)

    def test_the_whole_table_says_where_configforge_is_behind(self):
        table = "\n".join(page.whole_table({"whole": WHOLE}))
        self.assertIn("behind the best other one in the load (libconfig), the code (libconfig).", table)
        self.assertLess(table.index("| **ConfigForge** | 23.0 | 22.3 | 480 | 680.0 |"),
                        table.index("| libconfig | 15.0 | 65.5 | 584 | 44.0 |"))
        ahead = [dict(WHOLE[0], load_us=1, bytes_added=1), WHOLE[1]]
        self.assertNotIn("behind", "\n".join(page.whole_table({"whole": ahead})))
        self.assertEqual(page.whole_table(GOOD), [])

    def test_a_time_that_is_a_path_is_refused(self):
        self.assertEqual(validate(changed(committed_at="../../../etc/x")), 1)
        self.assertEqual(validate(changed(committed_at="2026-11-24T10:20:30Z/../x")), 1)
        self.assertEqual(validate(changed(committed_at="")), 1)

    def test_a_compiler_that_is_a_path_or_a_command_is_refused(self):
        for bad in ("../x", "gcc; id", "gcc\n", "$(id)"):
            self.assertEqual(validate(changed(compiler={"id": bad, "flags": "shipped"})), 1, bad)
            self.assertEqual(validate(changed(compiler={"id": "gcc", "flags": bad})), 1, bad)
        self.assertEqual(validate(changed(compiler="gcc")), 1)

    def test_a_run_id_that_is_not_a_number_is_refused(self):
        self.assertEqual(validate(changed(run_id="1; id")), 1)

    def test_a_commit_that_is_not_forty_hex_digits_is_refused(self):
        self.assertEqual(validate(changed(commit="$(id)" + "0" * 36)), 1)

    def test_a_cell_must_be_an_object(self):
        self.assertEqual(validate(changed(cells=[3])), 1)

    def test_cells_that_are_not_a_list_are_refused(self):
        self.assertEqual(validate(changed(cells={"lib": "x"})), 1)


class CapTest(unittest.TestCase):
    """settings.json `max_mib` (L-15b): libconfig's parse is quadratic, so no
    cell of it above 16 MiB is run, and a results file with one is refused."""

    def test_the_settings_cap_libconfig_only(self):
        self.assertEqual(page.max_mib("libconfig"), 16)
        self.assertIsNone(page.max_mib("yyjson"))

    def test_a_cell_above_the_cap_is_refused_for_a_capped_library_only(self):
        cell = dict(GOOD["cells"][0], lib="libconfig", format="libconfig", mode="speed")
        self.assertEqual(validate(changed(kind="full", cells=[dict(cell, size_mib=16)])), 0)
        self.assertEqual(validate(changed(kind="full", cells=[dict(cell, size_mib=256)])), 1)
        other = dict(cell, lib="yyjson", format="json", size_mib=256)
        self.assertEqual(validate(changed(kind="full", cells=[other])), 0)

    @mock.patch.object(run, "taskset", return_value=[])
    @mock.patch.object(run, "run_json", return_value={})
    def test_run_skips_every_cell_above_the_cap(self, _call, _taskset):
        args = SimpleNamespace(sizes="16,256", mixed_only=False, only="", cold=True, reps=1)
        adapters = [{"adapter": "libconfig", "lib": "libconfig", "format": "libconfig"}]
        with tempfile.TemporaryDirectory() as docs:
            for name in ("libconfig-mixed-16.cfg", "libconfig-mixed-256.cfg"):
                open(os.path.join(docs, name), "wb").close()
            err = io.StringIO()
            with contextlib.redirect_stderr(err):
                cells = run.run_cells(args, "compare", docs, adapters, "full", ())
            self.assertEqual({c["size_mib"] for c in cells}, {16})
            self.assertIn("max_mib", err.getvalue())


class LookupRunTest(unittest.TestCase):
    @mock.patch.object(run, "sh", return_value=SimpleNamespace(
        returncode=0, stdout="json-mixed-16.json 16777216 deadbeef\n", stderr=""))
    def test_lookup_only_generates_no_other_documents(self, call):
        with tempfile.TemporaryDirectory() as docs:
            run.emit_docs("bench", docs, [16], lookup=True, lookup_only=True)
            call.assert_called_once_with(
                ["bench", "--emit-docs", docs, "--size", "16",
                 "--lookup-keys", "--only-doc", "mixed"])
            call.reset_mock()
            run.emit_docs("bench", docs, [4])
            call.assert_called_once_with(["bench", "--emit-docs", docs, "--size", "4"])

    @mock.patch.object(run, "taskset", return_value=[])
    @mock.patch.object(run, "run_json", return_value={})
    def test_lookup_runs_only_for_full_mixed16_and_supported_adapters(self, call, _taskset):
        args = SimpleNamespace(sizes="4,16", mixed_only=True, only="", cold=False, reps=1)
        adapters = [{"adapter": lib, "lib": lib, "format": "json"}
                    for lib in ("configforge", "yyjson")]
        listed = {("yyjson", "json")}
        with tempfile.TemporaryDirectory() as docs:
            for name in ("json-mixed-4.json", "json-mixed-16.json",
                         "json-mixed-16.json.keys"):
                open(os.path.join(docs, name), "wb").close()
            quick = run.run_cells(args, "compare", docs, adapters, "quick", listed)
            self.assertEqual([(c["lib"], c["mode"]) for c in quick],
                             [("configforge", "speed")])
            full = run.run_cells(args, "compare", docs, adapters, "full", listed)
            cells = [c for c in full if c["mode"] == "lookup"]
            self.assertEqual([(c["lib"], c["size_mib"]) for c in cells], [("yyjson", 16)])
            lookup_commands = [c.args[0] for c in call.call_args_list if "--keys" in c.args[0]]
            self.assertEqual(len(lookup_commands), 1)
            self.assertIn(os.path.join(docs, "json-mixed-16.json.keys"), lookup_commands[0])
            call.reset_mock()
            just_lookup = run.run_cells(args, "compare", docs, adapters, "full",
                                        listed, lookup_only=True)
            self.assertEqual([c["mode"] for c in just_lookup], ["lookup"])
            call.assert_called_once()


class PrintSpeedTest(unittest.TestCase):
    """The print-speed table (P-11, D-167): `write` cells, 16 MiB, JSON."""

    @staticmethod
    def full(*cells):
        run_ = copy.deepcopy(GOOD)
        run_.update(kind="full")
        run_["cells"] = [
            dict({"format": "json", "doc": "mixed", "size_mib": 16, "mode": "write",
                  "accepted": True, "bytes": 1000, "exact": True}, **cell)
            for cell in cells]
        return run_

    def block(self, *cells):
        with tempfile.TemporaryDirectory() as out:
            return page.history_block([self.full(*cells)], "", out)

    def test_a_write_cell_has_its_own_table(self):
        text = self.block({"lib": "configforge", "mib_s": 900.0},
                          {"lib": "yyjson", "mib_s": 600.0})
        self.assertIn("#### Print speed (MiB/s of output)", text)
        self.assertIn("| JSON | `mixed` | 16 | 900.0 | yyjson | 600.0 |", text)

    def test_a_write_cell_is_not_a_parse_cell(self):
        text = self.block({"lib": "configforge", "mib_s": 900.0},
                          {"lib": "yyjson", "mib_s": 600.0})
        for title in ("Where ConfigForge is behind", "Level", "Ahead"):
            section = text.split("#### " + title)[1].split("####")[0]
            self.assertNotIn("`mixed`", section)

    def test_a_cell_that_changes_values_is_marked_and_out_of_the_ratios(self):
        text = self.block({"lib": "configforge", "mib_s": 900.0},
                          {"lib": "yyjson", "mib_s": 600.0},
                          {"lib": "cjson", "mib_s": 5000.0, "exact": False})
        table = text.split("#### Print speed (MiB/s of output)")[1].split("####")[0]
        self.assertIn("| yyjson | 600.0 |", table)
        self.assertNotIn("| cjson |", table)
        self.assertIn("\u2260", table)
        self.assertIn("cJSON stores numbers as double", table)

    def test_without_a_configforge_cell_each_writer_shows_its_own_speed(self):
        cells = []
        for doc in ("mixed", "numbers-edge"):
            cells += [{"lib": "yyjson", "doc": doc, "mib_s": 700.0},
                      {"lib": "rapidjson", "doc": doc, "mib_s": 500.0, "exact": True},
                      {"lib": "cjson", "doc": doc, "mib_s": 300.0,
                       "exact": doc != "numbers-edge"}]
        text = self.block(*cells)
        table = text.split("#### Print speed (MiB/s of output)")[1].split("####")[0]
        self.assertNotIn("None in the latest runs.", table)
        self.assertIn("| JSON | `mixed` | 16 | yyjson | 700.0 |", table)
        self.assertIn("| JSON | `numbers-edge` | 16 | rapidjson | 500.0 |", table)
        self.assertIn("| JSON | `mixed` | 16 | cjson | 300.0 |", table)
        self.assertNotIn("| JSON | `numbers-edge` | 16 | cjson |", table)
        self.assertIn("\u2260", table)
        self.assertIn("cJSON stores numbers as double", table)
        self.assertNotIn("| ConfigForge", table)
        self.assertNotIn("%", table)


if __name__ == "__main__":
    unittest.main()
