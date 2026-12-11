"""A documented YAML difference is not an unrestricted exception."""
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from scripts.check import conformance


class DesignedYamlTest(unittest.TestCase):
    def verdict(self, got):
        with tempfile.TemporaryDirectory() as folder:
            fixture = Path(folder, "L24T", "01")
            fixture.mkdir(parents=True)
            (fixture / "in.json").write_text(json.dumps({"foo": "x\n \n"}), encoding="utf-8")
            cases = []
            with patch.object(conformance, "keys_of", return_value=got):
                conformance.yaml_values(
                    None, [str(fixture / "in.yaml")], [], conformance.YAML_DESIGNED, cases
                )
            return [outcome for _, _, outcome in cases]

    def test_documented_result_only(self):
        self.assertEqual(self.verdict({"foo": ("text", "x\n ")}), ["documented"])
        self.assertEqual(self.verdict({"foo": ("text", "x\n \n")}), ["agrees"])
        self.assertEqual(self.verdict({"foo": ("text", "wrong")}), ["unexpected"])
        self.assertEqual(self.verdict({}), ["unexpected"])
        self.assertEqual(self.verdict({"foo": ("text", "x\n "), "bar": ("text", "y")}),
                         ["unexpected"])
        self.assertEqual(self.verdict(None), ["unexpected"])
