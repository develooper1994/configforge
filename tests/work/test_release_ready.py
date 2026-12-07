"""Promotion readiness: ordinary plans, incomplete CI, and pinned main."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts" / "work"))
from release_ready import (  # noqa: E402
    BEGIN,
    END,
    HEADER,
    REQUIRED_JOBS,
    cards,
    changelog_version,
    readiness,
    version,
)


def plan(*entries):
    rows = ["# Plan", BEGIN, HEADER, "| ----: | ---- | ------- | ----- | ----- | ------ |"]
    for order, (card, planned, status) in enumerate(entries, 1):
        rows.append(
            rf"| {order} | [{card}](plan/test.md#test) alpha\|beta | {planned} | "
            f"small | nothing | {status} |"
        )
    return "\n".join([*rows, END])


DONE = "done (abcdef1)"
OPEN = ("Y-7", "2.1.0", "open")
READY = ("Y-7", "2.1.0", DONE)


def eligible(entries, main_entries=(OPEN,), jobs=None, published="2.0.0", target="2.1.0"):
    if jobs is None:
        jobs = [{"name": name, "conclusion": "success"} for name in REQUIRED_JOBS]
    return readiness(
        version(target),
        cards(plan(*entries)),
        version("2.1.0"),
        cards(plan(*main_entries)),
        version(published),
        [{"jobs": jobs}],
    )[0]


class ReadinessTest(unittest.TestCase):
    def test_complete_version_can_advance_despite_future_work(self):
        self.assertTrue(eligible((READY, ("C-3b", "2.2.0", "open"))))

    def test_each_incomplete_card_status_blocks(self):
        for status in ("open", "waits: Y-7", "parked: not now"):
            with self.subTest(status=status):
                self.assertFalse(eligible((READY, ("C-3b", "2.1.0", status))))

    def test_missing_or_reassigned_cards_block(self):
        self.assertFalse(eligible((("C-3b", "2.2.0", DONE),)))
        self.assertFalse(eligible((("C-3b", "2.1.0", DONE),)))
        self.assertFalse(eligible((READY, ("C-3b", "2.2.0", DONE)), (OPEN, ("C-3b", "2.1.0", "open"))))

    def test_cannot_skip_an_earlier_unpublished_version(self):
        self.assertFalse(eligible((READY, ("C-3b", "2.2.0", DONE)), target="2.2.0"))

    def test_main_stays_on_candidate_while_it_is_being_published(self):
        self.assertFalse(eligible((READY,), (READY,)))
        self.assertFalse(eligible((READY,), published="2.1.0"))

    def test_failed_job_or_skipped_required_job_blocks(self):
        jobs = [{"name": name, "conclusion": "success"} for name in REQUIRED_JOBS]
        self.assertFalse(eligible((READY,), jobs=[*jobs, {"name": "yaml", "conclusion": "failure"}]))
        self.assertFalse(eligible((READY,), jobs=jobs[1:]))
        jobs[0]["conclusion"] = "skipped"
        self.assertFalse(eligible((READY,), jobs=jobs))

    def test_plan_parse_fails_closed(self):
        for text in (plan(OPEN, READY), plan(READY).replace(END, ""),
                     plan(READY).replace(DONE, "done")):
            with self.subTest(text=text), self.assertRaises(ValueError):
                cards(text)

    def test_first_release_heading_is_canonical(self):
        self.assertEqual(
            changelog_version("# Audit\n## 2.1.0 — unreleased\n## 2.0.0 — 2026-11-28"),
            (2, 1, 0),
        )
        with self.assertRaises(ValueError):
            changelog_version("## unknown\n## 2.1.0 — unreleased")


if __name__ == "__main__":
    unittest.main()
