"""The safety manual cites only what exists (L-27, D-235).

Usage:
  manual.py <root> --ctest <file> [--manual <file>]
                                   check; exit 1 and one line a fault

<file> of --ctest is the output of `ctest -N`; --manual defaults to
docs/compliance/safety-manual.md under <root>. Every inline backticked
token of the manual (text inside a fenced block is not read) is one of:

* a pattern (it holds `<` or `*`): skipped;
* a path (it holds `/`, or ends in .md, .cmake, .txt, .h or .c): it must
  exist under <root>;
* a test name (no space, no `/`, a `.`, and the text before the first `.`
  starts the name of some test in the ctest set, as `gate` starts
  gate.trace): it must be in the set;
* anything else (a macro, a preset, a version): not a citation.
"""

import argparse
import re
import sys
from pathlib import Path

TEST_RECORD = re.compile(r"^ *Test\s+#\d+:\s+(\S+)", re.MULTILINE)
TOKEN = re.compile(r"`([^`\n]+)`")
EXTENSIONS = (".md", ".cmake", ".txt", ".h", ".c")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("root", type=Path)
    parser.add_argument("--ctest", type=Path, required=True)
    parser.add_argument("--manual", type=Path)
    args = parser.parse_args()
    manual = args.manual or args.root / "docs/compliance/safety-manual.md"
    tests = set(TEST_RECORD.findall(args.ctest.read_text(encoding="utf-8")))
    if not tests:
        print(f"{args.ctest.name}: no tests in the CTest inventory", file=sys.stderr)
        return 1
    heads = {name.split(".", 1)[0] for name in tests if "." in name}
    faults = []
    fenced = False
    text = manual.read_text(encoding="utf-8")
    for number, line in enumerate(text.splitlines(), 1):
        if line.lstrip().startswith("```"):
            fenced = not fenced
            continue
        if fenced:
            continue
        for token in TOKEN.findall(line):
            if "<" in token or "*" in token:
                continue
            if "/" in token or token.endswith(EXTENSIONS):
                if not (args.root / token).exists():
                    faults.append(f"{manual.name}:{number}: missing path: {token}")
            elif (
                "." in token
                and " " not in token
                and token.split(".", 1)[0] in heads
                and token not in tests
            ):
                faults.append(
                    f"{manual.name}:{number}: CTest has no test named {token}"
                )
    for fault in faults:
        print(fault, file=sys.stderr)
    return 1 if faults else 0


if __name__ == "__main__":
    sys.exit(main())
