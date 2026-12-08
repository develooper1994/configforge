"""Offline fixtures for benchmark scaling diagnostics."""

import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scaling


def speed(fmt, size, mib_s, lib="configforge"):
    return {
        "lib": lib,
        "format": fmt,
        "doc": "mixed",
        "mode": "speed",
        "size_mib": size,
        "mib_s": mib_s,
    }


def count(fmt, instructions, size=1):
    return {
        "lib": "configforge",
        "format": fmt,
        "doc": "mixed",
        "mode": "count",
        "size_mib": size,
        "instructions": instructions,
        "bytes": 100,
    }


class ScalingTest(unittest.TestCase):
    def run_report(self, cells, expected="", schema=1):
        with tempfile.TemporaryDirectory() as temp:
            result, known = (Path(temp) / name for name in ("result", "known"))
            result.write_text(
                json.dumps({"schema": schema, "cells": cells}), encoding="utf-8"
            )
            known.write_text(expected, encoding="utf-8")
            out, err = io.StringIO(), io.StringIO()
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                code = scaling.main([str(result), "--expected", str(known)])
        return code, out.getvalue(), err.getvalue()

    def test_size_threshold(self):
        c = [
            speed("json", 1, 100),
            speed("json", 256, 60),
            speed("yaml", 1, 100),
            speed("yaml", 256, 70),
            speed("ini", 256, 45),
            speed("json", 256, 1, "other"),
        ]
        code, out, err = self.run_report(c)
        self.assertEqual((code, err), (1, ""))
        self.assertEqual(len(out.splitlines()), 1)
        self.assertIn("json/mixed: size", out)

    def test_count_threshold_and_same_size(self):
        c = [
            count("json", 500),
            count("toml", 490),
            count("yaml", 100),
            count("ini", 100),
            count("cbor", 100),
            count("xml", 900, 4),
            count("json5", None),
        ]
        code, out, err = self.run_report(c)
        self.assertEqual((code, err), (1, ""))
        self.assertEqual(len(out.splitlines()), 1)
        self.assertIn("json/mixed: per-byte", out)

    def test_expected_and_bad_input(self):
        c = [speed("json", 1, 100), speed("json", 256, 60)]
        self.assertEqual(self.run_report(c)[0], 1)
        self.assertEqual(
            self.run_report(c, "# note\n\njson/mixed size real cost\n")[0], 0
        )
        self.assertEqual(self.run_report(c, "json/mixed size\n")[0], 2)
        self.assertEqual(self.run_report([], schema=2)[0], 2)
        self.assertEqual(self.run_report([None])[0], 2)
