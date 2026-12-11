"""Check the form of docs/Performance.md's "What the fastest libraries do" table.

    check_survey.py <docs/Performance.md> <bench/baseline/instructions.json>

Every row has eight cells; the cell column is "-" or a key of the baseline's
"cells"; the verdict is one of D-166's phrases, or "not taken: <reason>" with a
reason. It cannot check that the reading of the source was right: a reader
does that. Exit 0, or 1 with "check_survey: row <n>: <what>" on stderr.
"""

import json
import sys
from pathlib import Path

HEADING = "### What the fastest libraries do"
COLUMNS = 8
CELL_COLUMN = 4
VERDICT_COLUMN = 7
VERDICTS = (
    "take as a lanes operation",
    "take as a layer operation",
    "JSON only",
    "already here",
)
NOT_TAKEN = "not taken:"


def table_rows(lines):
    """The data rows of the first table after the heading, or None."""
    for at, line in enumerate(lines):
        if line.strip() == HEADING:
            break
    else:
        return None
    rows, started = [], False
    for line in lines[at + 1 :]:
        text = line.strip()
        if text.startswith("|"):
            started = True
            rows.append(text)
        elif started or text.startswith("#"):
            break
    return rows[2:] if len(rows) >= 2 else []


def cells_of(row):
    return [c.strip() for c in row.strip().strip("|").split("|")]


def verdict_problem(text):
    verdict = text.strip("`").strip()
    if verdict in VERDICTS:
        return None
    if verdict.startswith(NOT_TAKEN) and verdict[len(NOT_TAKEN) :].strip():
        return None
    return "verdict %r is not one of the list, or 'not taken: <reason>'" % text


def check(text, known):
    """The problems, each as (row number or None, what)."""
    rows = table_rows(text.splitlines())
    if rows is None:
        return [(None, "no heading %r" % HEADING)]
    if not rows:
        return [(None, "no rows under %r" % HEADING)]
    problems = []
    for n, row in enumerate(rows, 1):
        cells = cells_of(row)
        if len(cells) != COLUMNS:
            problems.append((n, "%d cells, not %d cells" % (len(cells), COLUMNS)))
            continue
        for i, c in enumerate(cells, 1):
            if not c:
                problems.append((n, "cell %d is empty" % i))
        cell = cells[CELL_COLUMN]
        if cell and cell != "-" and cell not in known:
            problems.append((n, "cell %r is not in the baseline" % cell))
        bad = verdict_problem(cells[VERDICT_COLUMN])
        if bad:
            problems.append((n, bad))
    return problems


def main(argv):
    if len(argv) != 2:
        print("usage: check_survey.py <Performance.md> <instructions.json>", file=sys.stderr)
        return 1
    try:
        text = Path(argv[0]).read_text(encoding="utf-8")
        data = json.loads(Path(argv[1]).read_text(encoding="utf-8"))
        known = data["cells"]
        if not isinstance(known, dict):
            raise TypeError("cells is not an object")
    except (OSError, ValueError, KeyError, TypeError) as e:
        print("check_survey: %s" % e, file=sys.stderr)
        return 1
    problems = check(text, known)
    for n, what in problems:
        where = "row %d: " % n if n else ""
        print("check_survey: %s%s" % (where, what), file=sys.stderr)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
