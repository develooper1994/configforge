"""Exercise the Scorecard CLI without using the network."""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).with_name("scorecard.py")


class ScorecardTest(unittest.TestCase):
    def call(self, path):
        return subprocess.run(
            [sys.executable, str(SCRIPT), "--file", str(path)],
            capture_output=True,
            text=True,
            check=False,
        )

    def test_sorted_checks_and_overall(self):
        result = {
            "score": 6.2,
            "checks": [
                {"name": "Token-Permissions", "score": 10, "reason": "least rights"},
                {"name": "Packaging", "score": -1, "reason": "not applicable"},
                {"name": "Maintained", "score": 0, "reason": "new repo\nmore detail"},
            ],
        }
        with tempfile.TemporaryDirectory() as work:
            path = Path(work) / "result.json"
            path.write_text(json.dumps(result), encoding="utf-8")
            run = self.call(path)
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(
            run.stdout.splitlines(),
            [
                "-1/10  Packaging  not applicable",
                "0/10  Maintained  new repo",
                "10/10  Token-Permissions  least rights",
                "overall: 6.2",
            ],
        )

    def test_missing_or_empty_result(self):
        with tempfile.TemporaryDirectory() as work:
            path = Path(work) / "missing.json"
            for contents in (None, '{"score": 0, "checks": []}', "bad JSON"):
                with self.subTest(contents=contents):
                    if contents is not None:
                        path.write_text(contents, encoding="utf-8")
                    run = self.call(path)
                    self.assertEqual(run.returncode, 1)
                    self.assertEqual(run.stdout, "")
                    self.assertTrue(run.stderr.startswith("scorecard: "), run.stderr)


if __name__ == "__main__":
    unittest.main()
