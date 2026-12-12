#!/usr/bin/env python3
"""Tests of json_to_libconfig.py (L-15b): the converter that lets libconfig
read the `mixed` document in the benchmark comparison.

    python3 -m unittest scripts/bench/test_json_to_libconfig.py
"""

import contextlib
import io
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import json_to_libconfig as conv
import run


class ConvertTest(unittest.TestCase):
    def test_small_document(self):
        doc = json.loads('{"a": 1, "g": {"s": "x\\"y", "n": null}, "l": [1, 2.5, true]}')
        text, dropped = conv.convert(doc)
        self.assertEqual(dropped, 1)
        self.assertEqual(
            text,
            "# dropped nulls: 1\n"
            "a = 1;\n"
            'g = {s = "x\\"y";};\n'
            "l = (1, 2.5, true);\n",
        )

    def test_no_null_no_count_zero(self):
        text, dropped = conv.convert({"a": []})
        self.assertEqual((text, dropped), ("# dropped nulls: 0\na = ();\n", 0))

    def test_integer_past_32_bits_has_suffix(self):
        text, _ = conv.convert({"a": 2147483647, "b": 2147483648, "c": -2147483649})
        self.assertIn("a = 2147483647;", text)
        self.assertIn("b = 2147483648L;", text)
        self.assertIn("c = -2147483649L;", text)

    def test_reals_keep_a_point(self):
        text, _ = conv.convert({"a": 3.0, "b": 1e22, "c": -0.5})
        self.assertIn("a = 3.0;", text)
        self.assertRegex(text, r"b = 1e\+22;|b = 1\.0e\+22;|b = 10000000000000000000000\.0;")
        self.assertIn("c = -0.5;", text)

    def test_string_escapes(self):
        text, _ = conv.convert({"a": 'q"\\\n\t\x01é'})
        self.assertIn('a = "q\\"\\\\\\n\\t\\x01é";', text)

    def test_bad_name_stops(self):
        for key in ("1a", "a b", "a.b", "", "-a"):
            with self.assertRaises(conv.BadKey) as cm:
                conv.convert({"ok": {key: 1}})
            self.assertIn(repr(key), str(cm.exception))

    def test_root_must_be_an_object(self):
        with self.assertRaises(conv.BadKey):
            conv.convert([1])

    def test_main_exit_one_names_the_key(self):
        with tempfile.TemporaryDirectory() as d:
            src, dst = os.path.join(d, "in.json"), os.path.join(d, "out.cfg")
            with open(src, "w", encoding="utf-8") as f:
                f.write('{"bad key": 1}')
            err = io.StringIO()
            with contextlib.redirect_stderr(err):
                rc = conv.main([src, dst])
            self.assertEqual(rc, 1)
            self.assertIn("bad key", err.getvalue())
            self.assertFalse(os.path.exists(dst))

    def test_main_writes_the_file(self):
        with tempfile.TemporaryDirectory() as d:
            src, dst = os.path.join(d, "in.json"), os.path.join(d, "out.cfg")
            with open(src, "w", encoding="utf-8") as f:
                f.write('{"a": 1}')
            self.assertEqual(conv.main([src, dst]), 0)
            with open(dst, encoding="utf-8", newline="") as f:
                self.assertEqual(f.read(), "# dropped nulls: 0\na = 1;\n")



LIBS = [{"lib": "configforge", "adapter": "configforge", "format": "json"},
        {"lib": "libconfig", "adapter": "libconfig", "format": "libconfig"}]


class Args:
    def __init__(self, scope, only="", skip=""):
        self.scope, self.only, self.skip = scope, only, skip


class LibconfigSizesTest(unittest.TestCase):
    """Only a run that will read libconfig's document converts it (#172)."""

    def test_quick_converts_nothing(self):
        self.assertEqual(run.libconfig_sizes(Args("quick"), LIBS, [1, 4]), [])

    def test_full_stops_at_the_cap(self):
        self.assertEqual(run.libconfig_sizes(Args("full"), LIBS, [1, 16, 256]), [1, 16])

    def test_skipped_or_not_chosen(self):
        self.assertEqual(run.libconfig_sizes(Args("full", skip="libconfig"), LIBS, [16]), [])
        self.assertEqual(run.libconfig_sizes(Args("full", only="configforge"), LIBS, [16]), [])
        self.assertEqual(run.libconfig_sizes(Args("full", only="libconfig"), LIBS, [1]), [1])

    def test_no_libconfig_adapter(self):
        self.assertEqual(run.libconfig_sizes(Args("full"), LIBS[:1], [1, 16]), [])

    def test_emit_docs_converts_only_what_it_is_given(self):
        called = []
        saved = run.convert_libconfig, run.sh
        run.convert_libconfig = lambda docs, sizes: called.append(list(sizes))

        class Done:
            returncode, stdout, stderr = 0, "", ""

        run.sh = lambda cmd: Done()
        try:
            with tempfile.TemporaryDirectory() as docs:
                run.emit_docs("cf_bench", docs, [1, 4])
                run.emit_docs("cf_bench", docs, [1, 16], libconfig=[1, 16])
        finally:
            run.convert_libconfig, run.sh = saved
        self.assertEqual(called, [[1, 16]])


class WriteComparisonTest(unittest.TestCase):
    def test_json_equality_does_not_decode_in_the_benchmark_process(self):
        # Decoding two large documents here raised this process's peak, which
        # later comparators inherited: their memory growth read as zero.
        with tempfile.TemporaryDirectory() as tmp:
            original, equal, changed, malformed, absent = (
                Path(tmp) / name for name in ("original", "equal", "changed", "malformed", "absent")
            )
            original.write_text('{"n": 1, "s": "café"}', encoding="utf-8")
            equal.write_text(r' {"s":"caf\u00e9","n":1.0}', encoding="utf-8")
            changed.write_text('{"n": 2, "s": "café"}', encoding="utf-8")
            malformed.write_text("{", encoding="utf-8")
            with mock.patch.object(run.json, "load", side_effect=AssertionError("parent decode")):
                self.assertTrue(run.same_json(original, equal))
                for other in (changed, malformed, absent):
                    self.assertFalse(run.same_json(original, other))


if __name__ == "__main__":
    unittest.main()
