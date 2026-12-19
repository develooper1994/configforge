"""The monthly count (M-31), against a fake `gh` named by CF_GH.

The fake prints canned JSON chosen by the API path it is given, so no test
reaches the network. A path the fake does not know fails it, and so does a
traffic path when the fake is told the token may not read traffic.
"""

import os
import subprocess
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

try:
    from . import counts
except ImportError:
    import counts

FAKE = textwrap.dedent(
    """\
    import json, os, sys
    args = sys.argv[1:]
    with open(os.environ["FAKE_GH_LOG"], "a", encoding="utf-8") as log:
        log.write(" ".join(args) + "\\n")
    path = args[1] if len(args) > 1 and args[0] == "api" else ""
    if path.startswith("repos/o/r/releases"):
        print(json.dumps([
            {"tag_name": "v2", "assets": [{"download_count": 3}, {"download_count": 4}]},
            {"tag_name": "v1", "assets": [{"download_count": 10}]},
            {"tag_name": "v0", "assets": []},
        ]))
    elif path.startswith("repos/o/r/traffic/"):
        if os.environ.get("FAKE_GH_TRAFFIC") not in ("yes", path.rsplit("/", 1)[-1]):
            sys.stderr.write("HTTP 403: Resource not accessible by integration\\n")
            sys.exit(1)
        key = "views" if path.endswith("views") else "clones"
        print(json.dumps({key: [
            {"timestamp": "2026-11-29T00:00:00Z", "count": 100},
            {"timestamp": "2026-12-01T00:00:00Z", "count": 5},
            {"timestamp": "2026-12-31T00:00:00Z", "count": 7},
            {"timestamp": "2027-01-01T00:00:00Z", "count": 1000},
        ]}))
    elif path.startswith("search/issues"):
        query = " ".join(args)
        if "created:2026-12-01..2026-12-31" in query:
            print(json.dumps({"total_count": 6, "incomplete_results": False}))
        elif "closed:2026-12-01..2026-12-31" in query:
            print(json.dumps({"total_count": 2, "incomplete_results": os.environ.get("FAKE_GH_INCOMPLETE") == "yes"}))
        else:
            sys.stderr.write("unexpected search: " + query + "\\n")
            sys.exit(1)
    else:
        sys.stderr.write("unexpected call: " + " ".join(args) + "\\n")
        sys.exit(1)
    """
)


class CountsTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.dir = Path(temp.name)
        # A .py file named by CF_GH is run with this interpreter, so the
        # fake needs no shell wrapper and runs on Windows as well.
        fake = self.dir / "gh.py"
        fake.write_text(FAKE, encoding="utf-8")
        self.log = self.dir / "calls.txt"
        self.env = {"CF_GH": str(fake), "FAKE_GH_LOG": str(self.log)}

    def run_counts(self, *args, traffic_allowed=False, incomplete=False):
        env = dict(os.environ, **self.env)
        if traffic_allowed:
            env["FAKE_GH_TRAFFIC"] = "yes" if traffic_allowed is True else traffic_allowed
        if incomplete:
            env["FAKE_GH_INCOMPLETE"] = "yes"
        return subprocess.run(
            [sys.executable, str(Path(counts.__file__)), "--repo", "o/r", "--month", "2026-12", *args],
            capture_output=True,
            text=True,
            env=env,
            check=False,
        )

    def test_downloads_are_the_sum_of_every_asset(self):
        done = self.run_counts()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(
            done.stdout,
            "| 2026-12 | 17 | not collected | not collected | 6 | 2 |\n",
        )

    def test_traffic_is_asked_for_only_with_the_flag(self):
        self.run_counts()
        self.assertNotIn("traffic", self.log.read_text(encoding="utf-8"))

    def test_traffic_counts_only_the_days_of_the_month(self):
        done = self.run_counts("--traffic", traffic_allowed=True)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(done.stdout, "| 2026-12 | 17 | 12 (2/31 days) | 12 (2/31 days) | 6 | 2 |\n")

    def test_traffic_refused_by_the_token_is_not_collected(self):
        done = self.run_counts("--traffic")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(
            done.stdout,
            "| 2026-12 | 17 | not collected | not collected | 6 | 2 |\n",
        )
        self.assertIn("traffic: not collected", done.stderr)

    def test_one_traffic_refusal_does_not_discard_the_other_metric(self):
        done = self.run_counts("--traffic", traffic_allowed="views")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(done.stdout, "| 2026-12 | 17 | 12 (2/31 days) | not collected | 6 | 2 |\n")

    def test_old_traffic_month_is_not_a_zero(self):
        from unittest.mock import patch

        data = {"views": [{"timestamp": "2026-12-01T00:00:00Z", "count": 0}]}
        with patch.object(counts, "gh_api", return_value=data):
            self.assertEqual(counts.traffic("o/r", "views", "2025-01"), "not collected")
            self.assertEqual(counts.traffic("o/r", "views", "2026-12"), "0 (1/31 days)")

    def test_incomplete_issue_search_leaves_document_untouched(self):
        doc = self.dir / "Maintaining.md"
        before = "## Counts\n\n| month |\n| ----- |\n"
        doc.write_text(before, encoding="utf-8")
        done = self.run_counts("--append", str(doc), incomplete=True)
        self.assertEqual(done.returncode, 1)
        self.assertEqual(done.stdout, "")
        self.assertIn("incomplete issue search (closed, 2026-12)", done.stderr)
        self.assertEqual(doc.read_text(encoding="utf-8"), before)

    def test_other_failures_stop_the_count(self):
        env = dict(self.env, CF_GH=str(self.dir / "missing.py"))
        done = subprocess.run(
            [sys.executable, str(Path(counts.__file__)), "--repo", "o/r", "--month", "2026-12"],
            capture_output=True,
            text=True,
            env=dict(os.environ, **env),
            check=False,
        )
        self.assertNotEqual(done.returncode, 0)
        self.assertEqual(done.stdout, "")

    def test_append_adds_the_row_under_counts_once(self):
        doc = self.dir / "Maintaining.md"
        doc.write_text(
            "# M\n\n## Counts\n\n"
            "| month | downloads to date | views | clones | issues opened | issues closed |\n"
            "| ----- | ----------------- | ----- | ------ | ------------- | ------------- |\n"
            "| 2026-11 | 9 | not collected | not collected | 1 | 0 |\n"
            "\n## Next\n\ntext\n",
            encoding="utf-8",
        )
        for _ in range(2):
            done = self.run_counts("--append", str(doc))
            self.assertEqual(done.returncode, 0, done.stderr)
        text = doc.read_text(encoding="utf-8")
        self.assertEqual(text.count("| 2026-12 |"), 1)
        self.assertIn(
            "| 2026-11 | 9 | not collected | not collected | 1 | 0 |\n"
            "| 2026-12 | 17 | not collected | not collected | 6 | 2 |\n\n## Next",
            text,
        )

    def test_append_refuses_a_document_without_the_section(self):
        doc = self.dir / "Maintaining.md"
        doc.write_text("# M\n\n## Other\n", encoding="utf-8")
        done = self.run_counts("--append", str(doc))
        self.assertNotEqual(done.returncode, 0)
        self.assertEqual(doc.read_text(encoding="utf-8"), "# M\n\n## Other\n")

    def test_previous_month_is_the_default(self):
        self.assertEqual(counts.previous_month(2027, 1), "2026-12")
        self.assertEqual(counts.previous_month(2026, 12), "2026-11")


if __name__ == "__main__":
    unittest.main()
