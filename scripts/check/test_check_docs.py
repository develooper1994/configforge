"""Regression tests for the rendered documentation check (D-59)."""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

CHECK = Path(__file__).with_name("check_docs.py")


class CheckDocsTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.site = Path(tmp.name) / "site output"
        for name in (
            "index.html",
            "docs/Guide/index.html",
            "docs/API/index.html",
            "docs/Doctor/index.html",
            "CONTRIBUTING/index.html",
            "search.html",
            "docs/stylesheets/site.css",
            "LICENSE",
            "docs/playground/index.html",
            "docs/playground/play.js",
            "docs/playground/shim.js",
        ):
            path = self.site / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("fixture", encoding="utf-8")
        self.index = self.site / "search/search_index.json"
        self.index.parent.mkdir()
        self.entries = [
            {"location": "", "title": "Home", "text": ""},
            {"location": "docs/Guide/", "title": "Guide", "text": ""},
            {"location": "docs/Doctor/", "title": "Doctor", "text": ""},
            {"location": "docs/API/", "title": "API", "text": ""},
            {"location": "docs/API/#cf_emit", "title": "cf_emit()", "text": ""},
            {"location": "docs/API/#cf_report", "title": "Report", "text": "cf_report"},
            {"location": "docs/API/#cf_live", "title": "Live", "text": "cf_live"},
        ]

    def run_check(self):
        self.index.write_text(json.dumps({"docs": self.entries}), encoding="utf-8")
        return subprocess.run(
            [sys.executable, str(CHECK), str(self.site)],
            capture_output=True,
            text=True,
            check=False,
            timeout=10,
        )

    def assert_refused(self, diagnostic):
        result = self.run_check()
        self.assertNotEqual(result.returncode, 0, result.stdout)
        self.assertIn(diagnostic, result.stderr)

    def test_canonical_page_and_anchored_entries(self):
        result = self.run_check()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("7 search entries verified", result.stdout)

    def test_missing_rendered_file(self):
        (self.site / "docs/API/index.html").unlink()
        self.assert_refused("missing rendered file docs/API/index.html")

    def test_empty_index(self):
        self.entries = []
        self.assert_refused("page is not searchable: home")

    def test_longer_identifier_is_not_an_api_symbol(self):
        self.entries[-1]["text"] = "cf_live_open cf_live_status 123cf_live"
        self.assert_refused("API search is missing cf_live")

    def test_similarly_named_subpage_is_not_the_api_page(self):
        self.entries[-1]["location"] = "docs/API/example/#cf_live"
        self.assert_refused("API search is missing cf_live")

    def test_non_api_page_does_not_supply_missing_symbol(self):
        self.entries[-1]["location"] = "docs/Guide/#cf_live"
        self.assert_refused("API search is missing cf_live")


if __name__ == "__main__":
    unittest.main()
