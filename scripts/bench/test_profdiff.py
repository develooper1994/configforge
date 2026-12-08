"""Offline tests for the profile comparison (P-5)."""

import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import profdiff


def table(rows, section="linux: json", title="callgrind, instructions, self"):
    return {
        "section": section,
        "title": title,
        "columns": ["Function", "Share"],
        "rows": rows,
    }


class ProfileDiffTests(unittest.TestCase):
    def compare(self, before, after):
        with tempfile.TemporaryDirectory() as folder:
            old, new = (Path(folder) / name for name in ("old.json", "new.json"))
            for path, data in ((old, before), (new, after)):
                if data is not None:
                    path.write_text(json.dumps(data), encoding="utf-8")
            output, error = io.StringIO(), io.StringIO()
            with contextlib.redirect_stdout(output), contextlib.redirect_stderr(error):
                status = profdiff.main([str(old), str(new)])
        return status, output.getvalue(), error.getvalue()

    def test_threshold_and_table_identity(self):
        a = [["threshold", 34.4], ["small", 15.0], ["gone_fn", 4.0]]
        b = [["threshold", 29.4], ["small", 19.9], ["new_fn", 2.0]]
        prior = [table(a), table([["same", 1]], "linux: yaml")]
        later = [
            table(b),
            table([["same", 1]], "linux: yaml"),
            table([["ignored", 90]], title="cachegrind, cache misses"),
        ]
        code, out, err = self.compare(
            {"schema": 1, "tables": prior}, {"schema": 1, "tables": later}
        )
        self.assertEqual((code, err), (0, ""))
        self.assertEqual(
            out.splitlines(),
            [
                "linux: json: gone_fn 4% -> gone",
                "linux: json: new_fn appeared -> 2%",
                "linux: json: threshold 34.4% -> 29.4% (-5 points)",
            ],
        )

    def test_identical_is_quiet(self):
        data = {"schema": 1, "tables": [table([["parse", 15]])]}
        self.assertEqual(self.compare(data, data), (0, "", ""))

    def test_bad_inputs_name_the_file(self):
        good = {"schema": 1, "tables": []}
        for bad, reason in [
            ({"schema": 2, "tables": []}, "expected schema 1"),
            (None, "No such file"),
            ({"schema": 1, "tables": [table([["f", "large"]])]}, "share"),
            ({"schema": 1, "tables": [table([["f", 1], ["f", 2]])]}, "duplicate"),
        ]:
            with self.subTest(reason=reason):
                code, out, err = self.compare(good, bad)
                self.assertEqual((code, out), (2, ""))
                self.assertIn("profdiff: ", err)
                self.assertIn("new.json:", err)
                self.assertIn(reason, err)
