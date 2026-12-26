#!/usr/bin/env python3
"""Tests of `hard.py`: what is hard stays in the list. Run by the `bench.hard` test:

    python3 -m unittest scripts/bench/test_hard.py
"""

import json
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import hard


def results(commit, **speeds):
    cells = [{"lib": lib, "format": "json", "doc": doc, "size_mib": 16, "mode": "speed",
              "mib_s": v} for doc, libs in speeds.items() for lib, v in libs.items()]
    cells.append({"lib": "other", "format": "json", "doc": "refused", "size_mib": 16,
                  "mode": "speed", "accepted": False})
    return {"commit": commit * 40, "cells": cells}


class Hard(unittest.TestCase):
    def test_slower_is_kept(self):
        first = hard.add({"documents": []}, results(
            "a", slow={"configforge": 50, "other": 100, "third": 200},
            fast={"configforge": 300, "other": 100}, alone={"configforge": 1}))
        self.assertEqual([(d["doc"], d["best"], d["ratio"]) for d in first["documents"]],
                         [("slow", "third", 0.25)])
        then = hard.add(first, results("b", slow={"configforge": 400, "third": 200}))
        self.assertEqual(then["documents"][0]["ratio"], 2.0)
        self.assertEqual(then["documents"][0]["worst"], 0.25)
        self.assertEqual(then["documents"][0]["commit"], "b" * 8)

    def test_a_refusal_is_no_speed(self):
        told = results("a", big={"configforge": 100, "quits": 900, "reads": 50},
                       bad={"configforge": 100, "quits": 900})
        for c in told["cells"]:
            c["accepted"] = c["lib"] != "quits" and c["doc"] != "bad"
        # "bad" is refused by both, which is the work that is measured there.
        self.assertEqual([(d["doc"], d["best"]) for d in
                          hard.add({"documents": []}, told)["documents"]], [("bad", "quits")])

    def test_every_name_is_a_document(self):
        with open(os.path.join(HERE, "..", "..", "bench", "compare", "documents.json"),
                  encoding="utf-8") as f:
            told = json.load(f)
        there = {(told["formats"][x], d["name"])
                 for d in told["documents"] for x in d["formats"]}
        self.assertTrue(hard.names())
        self.assertLessEqual(hard.names(), there)


if __name__ == "__main__":
    unittest.main()
