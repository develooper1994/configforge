"""Offline tests of the query comparison's own checks (Y-46)."""

import contextlib
import io
import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import query_cost
import query_fixtures


class QueryCostTest(unittest.TestCase):
    def test_expected_rows_follow_the_pilot(self):
        rows = query_fixtures.expected(100)
        self.assertEqual([r["registered_port"] for r in rows], [444, None, None])
        self.assertEqual([r["name"][-1] for r in rows], ["1", "2", "3"])
        self.assertIsNone(query_fixtures.registration(2))

    def test_a_different_row_refuses_the_figures(self):
        want = query_fixtures.expected(100)
        query_cost.checked("same", json.dumps(want), want)
        for bad in (
            want[1:],
            [],
            [dict(want[0], registered_port=443), *want[1:]],
            want + want[:1],
        ):
            with self.assertRaises(SystemExit) as stop, contextlib.redirect_stderr(
                io.StringIO()
            ):
                query_cost.checked("spoiled", json.dumps(bad), want)
            self.assertIn("nothing is written", str(stop.exception))

    def test_medians_go_through_the_phases(self):
        runs = [
            {"seconds": s, "apart": True, "phases": {"a": {"peak": p}}}
            for s, p in ((3.0, 1), (1.0, 9), (2.0, 5))
        ]
        self.assertEqual(
            query_cost.middle(runs),
            {"seconds": 2.0, "apart": True, "phases": {"a": {"peak": 5}}},
        )

    def test_the_table_keeps_the_text_around_it(self):
        page = f"before\n{query_cost.BEGIN}\nold\n{query_cost.END}\nafter\n"
        got = query_cost.placed(page, "new")
        self.assertTrue(got.startswith("before\n") and got.endswith("\nafter\n"))
        self.assertNotIn("old", got)


if __name__ == "__main__":
    unittest.main()
