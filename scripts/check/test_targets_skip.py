#!/usr/bin/env python3
"""Tests of `targets_skip.py` (L-17, D-156).

CI's `targets` job runs the suite under qemu-user and leaves out, by name, the
tests that emulation cannot run. The list must stay honest: an entry that
matches no test fails, and the byte-order and image tests are never on it.
Run by CI's `targets` job:

    python3 -m unittest scripts/check/test_targets_skip.py
"""

import contextlib
import io
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import targets_skip

LISTING = """Test project /x/build
  Test  #1: unit.cbor.read
  Test  #2: unit.tlv.write
  Test  #3: unit.image.header
  Test  #4: unit.watch.inotify
  Test  #5: unit.lock.file

Total Tests: 5
"""


def run(skip_text, listing=LISTING):
    """Run main() on a skip list and a listing; return (code, stdout, stderr)."""
    with tempfile.TemporaryDirectory() as tmp:
        skip = os.path.join(tmp, "skip.txt")
        tests = os.path.join(tmp, "tests.txt")
        with open(skip, "w", encoding="utf-8") as f:
            f.write(skip_text)
        with open(tests, "w", encoding="utf-8") as f:
            f.write(listing)
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = targets_skip.main([tests, skip])
        return code, out.getvalue(), err.getvalue()


class TargetsSkip(unittest.TestCase):
    def test_empty_list_matches_nothing(self):
        code, out, _ = run("# nothing yet\n")
        self.assertEqual(code, 0)
        self.assertEqual(out.strip(), "^$")

    def test_good_file_prints_joined_regex(self):
        code, out, _ = run(
            "# comment\nunit\\.watch\\. | inotify is not emulated\n"
            "unit\\.lock\\. | file locking\n"
        )
        self.assertEqual(code, 0)
        self.assertEqual(out.strip(), "unit\\.watch\\.|unit\\.lock\\.")

    def test_entry_matching_no_test_fails(self):
        code, _, err = run("unit\\.gone\\. | removed long ago\n")
        self.assertEqual(code, 1)
        self.assertIn("unit\\.gone\\.", err)

    def test_protected_names_are_refused(self):
        for name in ("cbor", "tlv", "image", "unit.CBOR.read", "unit\\.image\\."):
            code, _, err = run(name + " | no\n")
            self.assertEqual(code, 1, name)
            self.assertIn(name, err)

    def test_entry_without_reason_fails(self):
        code, _, err = run("unit\\.lock\\.\n")
        self.assertEqual(code, 1)
        self.assertIn("reason", err)

    def test_the_real_list_is_good_against_its_own_header(self):
        here = os.path.dirname(os.path.abspath(__file__))
        entries = targets_skip.read_entries(os.path.join(here, "targets-skip.txt"))
        for regex, reason in entries:
            self.assertTrue(reason.strip())
            self.assertIsNone(targets_skip.protected(regex), regex)


if __name__ == "__main__":
    unittest.main()
