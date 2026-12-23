"""The CWE table cites only what exists (L-29, D-253).

Usage:
  cwe.py <root> --ctest <file> [--page <file>]
                                   check; exit 1 and one line a fault

<file> of --ctest is the output of `ctest -N`; --page defaults to
docs/compliance/Cwe.md under <root>. The page is written by hand and this
script generates nothing. Each row of its one table is
`| CWE | Listed in | Held by | Note |`, ids only, in ascending order.

Listed in is `top25`, `658`, `top25, 658`, or `library` for an id the
library prints that neither list holds.

Held by is one or more of, each in backticks and separated by "; ":

  design D-<n>       docs/decisions/D-<n>.md exists
  test <name>        a test `ctest -N` lists
  fuzz <reader>      tests/fuzz/libfuzzer.c holds feed_codec("<reader>"
  proof <file>       tests/proofs/<file> exists
  weakness KW-<nn>   a row of docs/compliance/known-weaknesses.md
  cert <rule>        a rule of docs/compliance/cert.txt
  misra <rule>       a rule docs/compliance/Matrix.md has as clean, which
                     gate.misra keeps so
  review             a person reads for it at a release (the note says what)
  n/a                no such facility (the note starts with the grep)

The script also fails when `Rows:` is not the number of rows, and when an id
of lib/base/src/error.c (cf_reason_weakness) has no row. It does not check
that a target holds the weakness: that is the reader's judgement.
"""

import argparse
import re
import sys
from pathlib import Path

TEST_RECORD = re.compile(r"^ *Test\s+#\d+:\s+(\S+)", re.MULTILINE)
ROWS_LINE = re.compile(r"^Rows: (\d+)\.$")
CWE_ID = re.compile(r"CWE-(\d+)")
PRINTED = re.compile(r'"CWE-(\d+)"')
HEADER = "| CWE | Listed in | Held by | Note |"
RULER = re.compile(r"^\|(\s*:?-+:?\s*\|)+$")
LISTED = ("top25", "658", "top25, 658", "library")
BARE = ("review", "n/a")


def holds_line(path: Path, start: str) -> bool:
    if not path.is_file():
        return False
    text = path.read_text(encoding="utf-8")
    return any(line.startswith(start) for line in text.splitlines())


def missing_target(root: Path, tests: set, kind: str, arg: str):
    """What is wrong with the target of one cell, or None."""
    if kind == "design":
        if not re.fullmatch(r"D-\d+", arg):
            return "not D-<n>"
        if not (root / "docs/decisions" / f"{arg}.md").is_file():
            return f"no docs/decisions/{arg}.md"
    elif kind == "test":
        if arg not in tests:
            return "ctest -N has no such test"
    elif kind == "fuzz":
        source = root / "tests/fuzz/libfuzzer.c"
        if f'feed_codec("{arg}"' not in source.read_text(encoding="utf-8"):
            return "tests/fuzz/libfuzzer.c feeds no such reader"
    elif kind == "proof":
        if "/" in arg or not (root / "tests/proofs" / arg).is_file():
            return f"no tests/proofs/{arg}"
    elif kind == "weakness":
        page = "docs/compliance/known-weaknesses.md"
        if not re.fullmatch(r"KW-\d+", arg) or not holds_line(
            root / page, f"| {arg} |"
        ):
            return f"no such row in {page}"
    elif kind == "cert":
        page = "docs/compliance/cert.txt"
        if not holds_line(root / page, f"{arg} |"):
            return f"no such rule in {page}"
    elif kind == "misra":
        page = "docs/compliance/Matrix.md"
        if not holds_line(root / page, f"| R.{arg} | clean |"):
            return f"not a clean rule in {page}"
    else:
        raise AssertionError(kind)
    return None


def held_faults(root: Path, tests: set, held: str, note: str):
    for item in held.split("; "):
        if len(item) < 3 or item[0] != "`" or item[-1] != "`" or "`" in item[1:-1]:
            yield f"not in backticks: {item}"
            continue
        words = item[1:-1].split()
        kind = words[0] if words else ""
        if kind in BARE:
            if len(words) != 1:
                yield f"{kind} takes no argument: {item[1:-1]}"
            elif kind == "n/a" and not note.startswith(("grep", "`grep")):
                yield "an n/a note starts with grep"
        elif kind not in (
            "design",
            "test",
            "fuzz",
            "proof",
            "weakness",
            "cert",
            "misra",
        ):
            yield f"unknown kind: {kind}"
        elif len(words) != 2:
            yield f"{kind} takes one argument: {item[1:-1]}"
        else:
            wrong = missing_target(root, tests, kind, words[1])
            if wrong:
                yield f"{kind} {words[1]}: {wrong}"


def check(root: Path, tests: set, page: Path) -> list:
    source = (root / "lib/base/src/error.c").read_text(encoding="utf-8")
    printed = sorted({int(number) for number in PRINTED.findall(source)})
    faults = []

    def fault(line: int, what: str) -> None:
        faults.append(f"{page.name}:{line}: {what}")

    ids = set()
    rows = 0
    last = 0
    count_line = 0
    count = None
    in_table = False
    for number, line in enumerate(page.read_text(encoding="utf-8").splitlines(), 1):
        match = ROWS_LINE.match(line)
        if match:
            count_line, count = number, int(match.group(1))
        if line == HEADER:
            in_table = True
            continue
        if not line.startswith("|"):
            in_table = False
            continue
        if not in_table or RULER.match(line):
            continue
        rows += 1
        cells = [cell.strip() for cell in line.strip("|").split("|")]
        if len(cells) != 4 or not all(cells):
            fault(
                number,
                "an empty cell"
                if len(cells) == 4
                else f"a row has four cells, this one {len(cells)}",
            )
            # Its id still has a row: one fault, not a second one below.
            named = CWE_ID.fullmatch(cells[0])
            if named:
                ids.add(int(named.group(1)))
            continue
        ident, listed, held, note = cells
        match = CWE_ID.fullmatch(ident)
        if not match:
            fault(number, f"not CWE- and digits: {ident}")
            continue
        value = int(match.group(1))
        if value in ids:
            fault(number, f"{ident} is repeated")
        elif value < last:
            fault(number, f"{ident} is not in ascending order")
        ids.add(value)
        last = max(last, value)
        if listed not in LISTED:
            fault(number, f"Listed in: {listed}")
        elif listed == "library" and value not in printed:
            fault(
                number,
                f"Listed in: library, and lib/base/src/error.c has no {ident}",
            )
        for what in held_faults(root, tests, held, note):
            fault(number, what)
    if count is None:
        fault(1, "no 'Rows: <n>.' line")
    elif count != rows:
        fault(count_line, f"Rows: says {count}, the table has {rows}")
    for value in printed:
        if value not in ids:
            fault(
                count_line or 1,
                f"CWE-{value} is in lib/base/src/error.c and has no row",
            )
    return faults


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("root", type=Path)
    parser.add_argument("--ctest", type=Path, required=True)
    parser.add_argument("--page", type=Path)
    args = parser.parse_args()
    page = args.page or args.root / "docs/compliance/Cwe.md"
    tests = set(TEST_RECORD.findall(args.ctest.read_text(encoding="utf-8")))
    if not tests:
        print(f"{args.ctest.name}: no tests in the CTest inventory", file=sys.stderr)
        return 1
    faults = check(args.root, tests, page)
    for fault in faults:
        print(fault, file=sys.stderr)
    return 1 if faults else 0


if __name__ == "__main__":
    sys.exit(main())
