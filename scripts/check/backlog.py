#!/usr/bin/env python3
"""The MISRA backlog never grows (docs/Compliance.md, D-251).

`docs/compliance/deviations.txt` counts each rule's reports in each file
exactly, and a `backlog` row is "a real report no one has decided on:
counted, never growing". gate.misra holds the counts to what cppcheck
finds, so a change that adds reports passes as long as it raises the
count beside them. This check holds the other half: no `backlog` row may
be larger than it was on the base, and no new `backlog` row may appear.
A row that goes down, or moves to `deviation` or `tool` with a reason of
its own, passes.

    python3 scripts/check/backlog.py BASE_FILE [HEAD_FILE]

BASE_FILE is the base's deviations.txt (CI writes it with `git show`);
HEAD_FILE defaults to docs/compliance/deviations.txt. Exit 0 when nothing
grew, 1 with one line a grown row otherwise, 2 on a file it cannot read.
"""

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT = os.path.join(HERE, "..", "..", "docs", "compliance", "deviations.txt")


def backlog(text):
    """{(rule, file): count} of the backlog rows of one deviations.txt."""
    rows = {}
    for line in text.splitlines():
        parts = [p.strip() for p in line.split("|")]
        if len(parts) < 5 or parts[3] != "backlog":
            continue
        try:
            rows[(parts[0], parts[1])] = int(parts[2])
        except ValueError:
            continue
    return rows


def grown(base, head):
    """The rows of head larger than in base, as (rule, file, before, after)."""
    out = []
    for key in sorted(head):
        before = base.get(key, 0)
        if head[key] > before:
            out.append((key[0], key[1], before, head[key]))
    return out


def main(argv):
    if len(argv) < 2 or len(argv) > 3:
        sys.stderr.write(__doc__)
        return 2
    try:
        with open(argv[1], encoding="utf-8") as f:
            base = backlog(f.read())
        with open(argv[2] if len(argv) == 3 else DEFAULT, encoding="utf-8") as f:
            head = backlog(f.read())
    except OSError as e:
        sys.stderr.write(f"backlog: {e}\n")
        return 2
    rows = grown(base, head)
    for rule, path, before, after in rows:
        print(f"backlog: rule {rule} in {path} grew from {before} to {after}: fix the "
              "new reports, or record them as a deviation with a reason of their own")
    if not rows:
        print(f"backlog: {len(head)} rows, {sum(head.values())} reports, none grew")
    return 1 if rows else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
