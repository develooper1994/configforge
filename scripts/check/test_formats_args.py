#!/usr/bin/env python3
"""scripts/check/formats_args.py against small trees with a known fault.

The compiler is $CC, or `cc`; what needs one is skipped when $CC_ID, its CMake
id, is not GCC's or Clang's, and on Windows, whose printf is another.
"""

import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).with_name("formats_args.py")
SOURCE = """#include <stddef.h>
#include <stdint.h>
typedef int64_t       cf_i64;
typedef uint64_t      cf_u64;
void put(int kind, const char* fmt, ...);
static const char kept[] = "%U of %I";
void calls(const char* s, size_t n, cf_i64 i, cf_u64 u);
void calls(const char* s, size_t n, cf_i64 i, cf_u64 u) {
    put(1, "'%S' is %zu", s, n, n);
    put(1, n != 0 ? "%I" : "no %I", i);
    put(1, kept, u, i);
    put(1, "%s: %u%%", s, 5u);
}
"""


NEEDS_COMPILER = unittest.skipUnless(
    os.environ.get("CC_ID", "GNU") in ("GNU", "Clang", "AppleClang")
    and os.name == "posix",
    "not GCC or Clang",
)


class Formats(unittest.TestCase):
    def run_on(self, source, types=True):
        with tempfile.TemporaryDirectory() as scratch:
            root = Path(scratch)
            (root / "lib/x/src").mkdir(parents=True)
            (root / "doctor").mkdir()
            (root / "tools").mkdir()
            (root / "build").mkdir()
            path = root / "lib/x/src/x.c"
            path.write_text(source, encoding="utf-8")
            command = [
                os.environ.get("CC", "cc"),
                "-Wall",
                "-o",
                "x.o",
                "-c",
                str(path),
            ]
            entry = {"directory": str(root), "file": str(path), "arguments": command}
            (root / "build/compile_commands.json").write_text(json.dumps([entry]))
            more = ["--types", "build"] if types else []
            done = subprocess.run(
                [sys.executable, str(SCRIPT), str(root), *more],
                capture_output=True,
                text=True,
                check=False,
                cwd=root,
            )
            left = sorted(p.name for p in (root / "build").iterdir())
            self.assertEqual(left, ["compile_commands.json"])
            return done.returncode, done.stdout + done.stderr

    def refused(self, old, new, said, types=True):
        self.assertIn(old, SOURCE)
        rc, out = self.run_on(SOURCE.replace(old, new), types)
        self.assertEqual(rc, 1, out)
        self.assertIn(said, out)

    @NEEDS_COMPILER
    def test_sound(self):
        rc, out = self.run_on(SOURCE)
        self.assertEqual(rc, 0, out)
        self.assertIn("in 1 sources read", out)

    def test_count(self):
        self.refused("s, n, n);", "s, n);", "takes 3 arguments", types=False)

    @NEEDS_COMPILER
    def test_types(self):
        self.refused("s, n, n);", "s, i, n);", "lib/x/src/x.c:9:")
        self.refused('"no %I", i)', '"no %u", i)', "lib/x/src/x.c:10:")
        self.refused("kept, u, i", "kept, u, n != 0", "lib/x/src/x.c:11:")
        self.refused("s, 5u", "s, i", "lib/x/src/x.c:12:")

    @NEEDS_COMPILER
    def test_does_not_compile(self):
        self.refused("5u);", "5u;", "error:")


if __name__ == "__main__":
    unittest.main()
