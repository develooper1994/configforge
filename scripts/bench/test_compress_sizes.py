#!/usr/bin/env python3
"""Tests of `compress_sizes.py` (Y-48): the corpus, the size classes, the
gzip column and the table, with no zstd and no codec needed. Run by the
`bench.compress_sizes` test:

    python3 -m unittest scripts/bench/test_compress_sizes.py
"""

import contextlib
import io
import os
import sys
import tempfile
import unittest
import zlib
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import compress_sizes

WORDS = (b"port", b"host", b"name", b"level", b"debug", b"true", b"false", b"8080",
         b"timeout", b"retries", b"cache", b"limit", b"server", b"a.b.c", b"[x]")


def made_up(size, seed):
    """Configuration-like text in which gzip's levels 6 and 9 differ at
    3,000 bytes, so that the gzip case can fail (Y-48 step 4)."""
    x, out = seed, b""
    while len(out) < size:
        x = (x * 1103515245 + 12345) & 0x7FFFFFFF
        out += WORDS[(x >> 3) % len(WORDS)] + (b"%d" % (x % 97) if x & 8 else b"")
        out += b" = " if x & 4 else b"\n"
    return out[:size]


def gzip9(data):
    c = zlib.compressobj(9, zlib.DEFLATED, 31)
    return len(c.compress(data) + c.flush())


class CompressSizesTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        self.files = {}
        for name, size in (("a.json", 20), ("b/c.yaml", 300), ("d.toml", 3000)):
            data = made_up(size, 1)
            path = os.path.join(self.dir.name, name)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as handle:
                handle.write(data)
            self.files[name] = data
        # Tracked but not configuration, and an empty file: both left out.
        with open(os.path.join(self.dir.name, "notes.txt"), "wb") as handle:
            handle.write(b"not a configuration file")
        open(os.path.join(self.dir.name, "empty.json"), "wb").close()
        self.listing = ["notes.txt", "empty.json", "d.toml", "b/c.yaml", "a.json"]

    def run_main(self, *extra):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = compress_sizes.main(
                ["compress_sizes.py", "--root", self.dir.name, *extra],
                listing=self.listing,
            )
        return code, out.getvalue()

    def test_corpus_is_the_configuration_files_in_path_order(self):
        got = compress_sizes.corpus(self.dir.name, self.listing)
        self.assertEqual([p for p, _ in got], ["a.json", "b/c.yaml", "d.toml"])
        self.assertEqual([len(d) for _, d in got], [20, 300, 3000])

    def test_size_classes(self):
        self.assertEqual(compress_sizes.size_class(1), 0)
        self.assertEqual(compress_sizes.size_class(127), 0)
        self.assertEqual(compress_sizes.size_class(128), 1)
        self.assertEqual(compress_sizes.size_class(1023), 1)
        self.assertEqual(compress_sizes.size_class(1024), 2)
        self.assertEqual(compress_sizes.size_class(8191), 2)
        self.assertEqual(compress_sizes.size_class(8192), 3)

    def test_gzip_is_zlib_level_9_with_the_gzip_wrapper(self):
        for data in self.files.values():
            self.assertEqual(compress_sizes.gzip_size(data), gzip9(data))

    def test_table_without_zstd_or_codec(self):
        missing = os.path.join(self.dir.name, "no-such-zstd")
        code, out = self.run_main("--zstd", missing, "--codec", missing)
        self.assertEqual(code, 0)
        self.assertIn("3 files, 3,320 bytes", out)
        self.assertIn("not measured: no zstd", out)
        self.assertIn("not measured: no codec", out)
        # One row a class that has files, and the row of all files.
        self.assertIn("| under 128 | 1 | 20 (100.0%) |", out)
        self.assertIn("| 128 to 1,023 | 1 | 300 (100.0%) |", out)
        self.assertIn("| 1,024 to 8,191 | 1 | 3,000 (100.0%) |", out)
        self.assertIn("| all | 3 | 3,320 (100.0%) |", out)
        total = sum(gzip9(d) for d in self.files.values())
        self.assertIn(
            f"| all | 3 | 3,320 (100.0%) | {total:,} ({compress_sizes.percent(total, 3320)}%) |",
            out,
        )

    def test_dictionary_does_not_train_on_held_out_bytes_under_another_name(self):
        files = [("a.json", b"same"), ("b.json", b"same"), ("c.json", b"other")]
        train, held_out = compress_sizes.fold_files(files, 0)
        self.assertEqual(held_out, ["a.json"])
        self.assertEqual(train, ["c.json"])

    def test_absent_results_are_not_zero_byte_wins(self):
        rows = [{"path": "a", "text": 20, "gzip": 25, "z3": None,
                 "z19": None, "dict": None, "cbor": None, "cborz": None}]
        output = "\n".join(compress_sizes.table(rows, True, True))
        self.assertIn("not measured, 0 of 1 files", output)
        self.assertNotIn("0 (-%)", output)

    def test_partial_zstd_coverage_is_printed_in_cbor_subset(self):
        sample = {"text": 100, "gzip": 60, "z3": 55, "z19": 50,
                  "dict": 40, "cbor": 30, "cborz": 20}
        rows = [dict(sample, path="a"), dict(sample, path="b", dict=None, cborz=None),
                dict(sample, path="c", cbor=None, cborz=None)]
        output = "\n".join(compress_sizes.table(rows, True, True))
        self.assertIn("(CBOR: the same 2 files)", output)
        self.assertIn("40 (40.0%), 1 of 2 files", output)
        self.assertIn("(CBOR + zstd 3: the same 1 files)", output)

    def test_git_listing_uses_nul_and_decodes_the_real_filename(self):
        name = "ölçüm örneği.json"
        with open(os.path.join(self.dir.name, name), "wb") as handle:
            handle.write(b"{}")
        with mock.patch.object(compress_sizes.subprocess, "run") as run:
            run.return_value.stdout = os.fsencode(name) + b"\0"
            self.assertEqual(compress_sizes.corpus(self.dir.name), [(name, b"{}")])
            self.assertIn("-z", run.call_args.args[0])

    def test_percent(self):
        self.assertEqual(compress_sizes.percent(1, 3), "33.3")
        self.assertEqual(compress_sizes.percent(3, 3), "100.0")
        self.assertEqual(compress_sizes.percent(0, 0), "-")


if __name__ == "__main__":
    unittest.main()
