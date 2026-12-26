"""accepts.py without the libraries: what an answer is, and which documents are listed."""

import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import accepts


class Accepts(unittest.TestCase):
    def test_verdict(self):
        self.assertEqual(accepts.verdict(0, 'x\n{"accepted":true}\n'), "yes")
        self.assertEqual(accepts.verdict(0, '{"accepted":false}'), "no")
        self.assertEqual(accepts.verdict(-11, ""), "exit -11")
        self.assertEqual(accepts.verdict(3, "no adapter"), "exit 3")

    def test_differs(self):
        self.assertFalse(accepts.differs(["yes", "yes"]))
        self.assertFalse(accepts.differs(["no", "no"]))
        self.assertTrue(accepts.differs(["no", "yes"]))
        self.assertTrue(
            accepts.differs(["exit -11", "exit -11"]), "a crash is never agreement"
        )

    def test_documents(self):
        with tempfile.TemporaryDirectory() as root:
            for name in ("b.toml", "a.yml", "c.txt", "d.json"):
                with open(os.path.join(root, name), "w", encoding="utf-8") as f:
                    f.write("x")
            found = accepts.documents(root, {"toml", "yaml"})
        self.assertEqual(
            [(k, os.path.basename(p)) for k, p in found],
            [("toml", "b.toml"), ("yaml", "a.yml")],
        )


if __name__ == "__main__":
    unittest.main()
