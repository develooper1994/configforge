"""Every code block of a "Start here" page is its example's text (G-3, D-160).

A page in docs/start/ ties a block to a file with a marker line followed at
once by a fenced block:

    <!-- from examples/c/start.c start:2 -->     the region start:2 to end:2
    <!-- output examples/c/start.c -->           examples/c/start.expected

A region is the lines between a "start:<n>" and an "end:<n>" comment
(/* */, // or #) in the example, its common indentation removed. A block
must equal its region, or the whole expected output, line for line,
trailing blanks ignored. A page with no marker fails; no docs/start/, or
an empty one, passes. README.md, docs/Guide.md (G-7) and docs/AI.md may use
the markers too: there a block without one is not looked at, except that in
docs/AI.md every C, C++ and Python block is tied.

Usage: start.py [source root]
"""

import re
import sys
import textwrap
from pathlib import Path

MARKER = re.compile(r"^<!-- (from (\S+) start:(\d+)|output (\S+)) -->\s*$")
FENCE = re.compile(r"^ {0,3}(```+|~~~+)")


def comment(kind, n):
    """A line that is only the comment `kind:n`, in any of the three styles."""
    return re.compile(
        rf"^\s*(?:/\*\s*{kind}:{n}\s*\*/|//\s*{kind}:{n}|#\s*{kind}:{n})\s*$"
    )


def region(lines, n):
    begin, end = comment("start", n), comment("end", n)
    for i, line in enumerate(lines):
        if begin.match(line):
            for j in range(i + 1, len(lines)):
                if end.match(lines[j]):
                    return textwrap.dedent("\n".join(lines[i + 1 : j])).split("\n")
            return None
    return None


def strip(lines):
    return [line.rstrip() for line in lines]


def fenced(lines, at):
    """The block that opens at `at`: its lines, and the index past it."""
    m = FENCE.match(lines[at]) if at < len(lines) else None
    if not m:
        return None, at
    close = m.group(1)
    for j in range(at + 1, len(lines)):
        if lines[j].strip() == close:
            return lines[at + 1 : j], j + 1
    return None, at


def check(root, page, every=True, code=()):
    name = page.relative_to(root).as_posix()
    lines = page.read_text(encoding="utf-8").splitlines()
    tied = 0
    i = 0
    while i < len(lines):
        m = MARKER.match(lines[i])
        if not m:
            fence = FENCE.match(lines[i])
            if fence and (every or lines[i][fence.end() :].strip() in code):
                return f"{name}:{i + 1}: fenced block without a source marker"
            i += 1
            continue
        tied += 1
        block, past = fenced(lines, i + 1)
        if block is None:
            return f"{name}:{i + 1}: a marker not followed by a fenced block"
        if m.group(2):
            target, n = m.group(2), m.group(3)
            path = root / target
            if not path.is_file():
                return f"{name}:{i + 1}: {target} does not exist"
            want = region(path.read_text(encoding="utf-8").splitlines(), n)
            if want is None:
                return f"{name}:{i + 1}: {target} has no region start:{n}"
            if strip(block) != strip(want):
                return f"{name}:{i + 2}: block differs from {target} start:{n}"
        else:
            target = m.group(4)
            expected = Path(target).with_suffix(".expected").as_posix()
            path = root / expected
            if not path.is_file():
                return f"{name}:{i + 1}: {expected} does not exist"
            want = path.read_text(encoding="utf-8").splitlines()
            if strip(block) != strip(want):
                return f"{name}:{i + 2}: output differs from {expected}"
        i = past
    if every and tied == 0:
        return f"{name}: no code is tied to a file"
    return None


def main():
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).parents[2]
    pages = [(page, True, ()) for page in sorted((root / "docs" / "start").glob("*.md"))]
    tied = [
        ("README.md", ()),
        ("docs/Guide.md", ()),
        ("docs/AI.md", ("c", "cpp", "python")),
    ]
    pages += [(root / name, False, code) for name, code in tied if (root / name).is_file()]
    for page, every, code in pages:
        reason = check(root, page, every=every, code=code)
        if reason:
            print(f"start: {reason}")
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
