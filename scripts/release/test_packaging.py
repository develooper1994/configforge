"""Exercise scripts/release/packaging.py on a copy of the recipes (M-27, M-28)."""

import hashlib
import json
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import packaging as p


class Recipes(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name) / "tree"
        shutil.copytree(p.ROOT / "packaging", self.root / "packaging")
        shutil.copytree(p.ROOT / "zephyr", self.root / "zephyr")

    def test_the_tree_agrees(self):
        self.assertEqual(p.check(p.ROOT), [])

    def test_a_release_is_written_everywhere(self):
        p.release(self.root, "9.8.7", b"archive", b"source")
        self.assertEqual(p.check(self.root), [])
        for name, pattern in p.VERSIONS.items():
            with self.subTest(name=name):
                self.assertEqual(re.findall(pattern, p.read(self.root, name)), ["9.8.7"])
        wrap = p.read(self.root, p.WRAP)
        self.assertIn(hashlib.sha256(b"archive").hexdigest(), wrap)
        self.assertIn("/v9.8.7/configforge-9.8.7-amalgamation.tar.gz\n", wrap)
        for name in (p.CONDA, p.BREW):
            self.assertIn(hashlib.sha256(b"source").hexdigest(), p.read(self.root, name))
        self.assertEqual(json.loads(p.read(self.root, p.METADATA))["versions"][-1], "9.8.7")

    def test_what_disagrees_is_said(self):
        def after(name, a, b):
            text = p.read(p.ROOT, name)
            self.assertIn(a, text)
            p.write(self.root, name, text.replace(a, b, 1))
            wrong = p.check(self.root)
            p.write(self.root, name, text)
            return " ".join(wrong)

        self.assertIn("different releases", after(p.PIO, '"version": "', '"version": "9'))
        self.assertIn("different archives", after(p.WRAP, "source_hash = ", "source_hash = 0"))
        self.assertIn("different archives", after(p.BREW, 'sha256 "', 'sha256 "0'))
        self.assertIn("is stale", after("packaging/bazel/BUILD.bazel", "cc_library(", "cc_library( "))

    def test_a_recipe_that_changed_its_form_is_refused(self):
        text = p.read(self.root, p.PIO)
        p.write(self.root, p.PIO, text.replace('"version"', '"release"'))
        with self.assertRaises(p.RecipeError):
            p.release(self.root, "9.8.7", b"a", b"s")
        with self.assertRaises(p.RecipeError):
            p.release(self.root, "9.8", b"a", b"s")
        self.assertNotIn("9.8.7", p.read(self.root, p.WRAP))

    def test_a_device_gets_two_files_that_compile_and_run(self):
        out = Path(self.tmp.name) / "device"
        p.device(p.ROOT, out)
        header = (out / "configforge/configforge.h").read_text(encoding="utf-8")
        for option in ("CF_PLATFORM_NONE 1", "CF_WITH_JSON 1", "CF_WITH_CBOR 1", "CF_WITH_TOML 0"):
            self.assertIn(f"#define {option}\n", header)
        cc = shutil.which("cc")
        if cc is None or sys.platform == "win32":
            self.skipTest("no cc")
        program = p.ROOT / "packaging/conan/test_package/package_test.c"
        exe = out / "package_test"
        build = [cc, "-std=c89", "-Wall", "-Wextra", "-Werror", "-I", str(out)]
        subprocess.run([*build, "-o", str(exe), str(program), str(out / "configforge.c")], check=True)
        said = subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout
        self.assertIn("server.port = 9443", said)


if __name__ == "__main__":
    unittest.main()
