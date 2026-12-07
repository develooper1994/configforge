"""Decide whether an already-tested ConfigForge dev snapshot may become main."""

import argparse
import json
import os
from pathlib import Path
import re

VERSION = r"(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)"
BEGIN = "<!-- index begin (scripts/work/index.py) -->"
END = "<!-- index end -->"
HEADER = "| Order | Card | Version | Size | Needs | Status |"
CARD = re.compile(r"^\[([A-Z]-\d+[a-z]?(?:-m)?)\]\(")
DONE = re.compile(r"done \([0-9a-f]{7,40}\)")
REQUIRED_JOBS = {
    "gates",
    "matrix (ubuntu-26.04)",
    "matrix (macos-latest)",
    "matrix (windows-latest)",
    "sanitize",
    "clang",
}


def version(text):
    if re.fullmatch(VERSION, text) is None:
        raise ValueError("invalid stable version")
    return tuple(map(int, text.split(".")))


def changelog_version(text):
    heading = next((line for line in text.splitlines() if line.startswith("## ")), "")
    match = re.fullmatch(rf"## ({VERSION}) — (?:unreleased|\d{{4}}-\d{{2}}-\d{{2}})", heading)
    if match is None:
        raise ValueError("missing canonical changelog heading")
    return version(match[1])


def cards(text):
    lines = text.splitlines()
    if lines.count(BEGIN) != 1 or lines.count(END) != 1:
        raise ValueError("missing or duplicated plan index markers")
    start, end = lines.index(BEGIN), lines.index(END)
    if end < start + 4 or lines[start + 1] != HEADER:
        raise ValueError("malformed plan index")
    result = {}
    for order, line in enumerate(lines[start + 3 : end], 1):
        columns = [part.strip() for part in re.split(r"(?<!\\)\|", line)]
        if len(columns) != 8 or columns[0] or columns[-1] or columns[1] != str(order):
            raise ValueError("malformed plan card row")
        card = CARD.match(columns[2])
        if card is None or card[1] in result:
            raise ValueError("missing or duplicated card ID")
        planned = None if columns[3] == "not now" else version(columns[3])
        status = columns[6]
        if status not in ("open", "parked") and not status.startswith(
            ("waits: ", "parked: ")
        ) and not DONE.fullmatch(status):
            raise ValueError("invalid plan card status")
        result[card[1]] = planned, bool(DONE.fullmatch(status))
    return result


def readiness(target, plan, current, main_plan, published, job_pages):
    if target <= published:
        return False, "No unpublished candidate version."
    if current > target:
        return False, "Main already contains a newer version."
    target_cards = [done for planned, done in plan.values() if planned == target]
    if not target_cards:
        return False, "The candidate has no indexed cards; keep its cards until release."
    if any(
        planned is not None and published < planned < target
        for planned, _ in plan.values()
    ):
        return False, "An earlier planned version is still unpublished."
    for card, (planned, _) in main_plan.items():
        if planned == target and plan.get(card, (None, False))[0] != target:
            return False, "A card already assigned to this version is absent or moved."
    waiting = sum(not done for done in target_cards)
    if waiting:
        return False, f"{waiting} of {len(target_cards)} candidate cards are not done."
    main_cards = [done for planned, done in main_plan.values() if planned == current]
    if current > published and main_cards and all(main_cards):
        return False, "The release-ready snapshot already on main has not been published."
    jobs = [job for page in job_pages for job in page["jobs"]]
    passed = {job["name"] for job in jobs if job["conclusion"] == "success"}
    if not REQUIRED_JOBS <= passed or any(
        job["conclusion"] not in ("success", "skipped") for job in jobs
    ):
        return False, "Required jobs are missing or an executed full CI job did not pass."
    return True, f"All {len(target_cards)} candidate cards and full CI are ready."


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("changelog", "plan", "main_changelog", "main_plan", "jobs"):
        parser.add_argument(name, type=Path)
    parser.add_argument("published")
    args = parser.parse_args()
    ready, reason = readiness(
        changelog_version(args.changelog.read_text(encoding="utf-8")),
        cards(args.plan.read_text(encoding="utf-8")),
        changelog_version(args.main_changelog.read_text(encoding="utf-8")),
        cards(args.main_plan.read_text(encoding="utf-8")),
        version(args.published.removeprefix("v")),
        json.loads(args.jobs.read_text(encoding="utf-8")),
    )
    print(reason)
    if output := os.environ.get("GITHUB_OUTPUT"):
        with Path(output).open("a", encoding="utf-8") as stream:
            stream.write(f"ready={str(ready).lower()}\n")


if __name__ == "__main__":
    main()
