"""Split docs/Decisions.md into one file a decision (G-1b, D-159).

Usage:
  split_decisions.py <Decisions.md> <decisions dir>
      writes <dir>/D-<n>.md for each "## D-<n>" section outside a code fence,
      links each row of the index to its file and rewrites the file in place.
  split_decisions.py --check <Decisions.md> <decisions dir> <bytes of the old file>
      the preface, the foot and the files add up to the old file's size,
      within what the rewritten links change.

A decision runs to the next "## " heading. The last one ends at the last "---"
line before the first "## " heading that is not a decision; from that line to
the end is the foot, and stays in the index with the preface.
"""

import importlib.util
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("brief", ROOT / "scripts/work/brief.py")
brief = importlib.util.module_from_spec(spec)
spec.loader.exec_module(brief)

DECISION = re.compile(r"^## (D-\d+)\b")
ROW = re.compile(r"^\| (D-\d+) \|")
LINK = re.compile(r"\]\(([^)\s]+)\)")
FENCE = re.compile(r"^ {0,3}(`{3,}|~{3,})")
PER_FILE = 80  # bytes the links, the row and a dropped rule may change per decision


def slug(title):
    """The anchor MkDocs makes of a heading."""
    text = re.sub(r"[^\w\s-]", "", title).strip().lower()
    return re.sub(r"[-\s]+", "-", text)


def split(lines):
    """Return the preface, the foot and [(number, lines)] of each decision."""
    top = [
        (start, end, title)
        for title, start, end in brief.sections(lines)
        if lines[start].startswith("## ")
    ]
    first = next(start for start, _, title in top if DECISION.match(lines[start]))
    other = next(
        (start for start, _, _ in top if start > first and not DECISION.match(lines[start])),
        len(lines),
    )
    foot_at = max(
        (row for row in range(first, other) if lines[row] == "---"), default=other
    )
    decisions = []
    for start, end, _ in top:
        if start < first or start >= foot_at or not DECISION.match(lines[start]):
            continue
        decisions.append((DECISION.match(lines[start])[1], lines[start : min(end, foot_at)]))
    return lines[:first], lines[foot_at:], decisions


def trim(body):
    """Drop the blank lines and the "---" rule that only separated sections."""
    body = list(body)
    while body and body[-1] in ("", "---"):
        body.pop()
    return body


def rewrite(number, body, slugs):
    """Make a decision's links right for a file one directory deeper."""
    own = {slug(line[line.index(" ") + 1 :]) for line in body if re.match(r"^#{1,6} ", line)}
    changed, unresolved, fence, out = 0, [], "", []
    for line in body:
        marker = FENCE.match(line)
        if marker:
            fence = "" if fence and line.lstrip().startswith(fence) else (fence or marker[1])
            out.append(line)
            continue
        if fence:
            out.append(line)
            continue

        def link(match):
            nonlocal changed
            target = match[1]
            if target.startswith("#"):
                name = target[1:]
                if name in own:
                    return match[0]
                if name in slugs:
                    changed += 1
                    return f"]({slugs[name]}.md)"
                unresolved.append((number, target))
                return match[0]
            if re.match(r"^(https?:|mailto:|\.\./|/)", target):
                return match[0]
            changed += 1
            return f"](../{target})"

        out.append(LINK.sub(link, line))
    return out, changed, unresolved


def main_split(source, folder):
    lines = source.read_text(encoding="utf-8").splitlines(keepends=True)
    plain = [line.rstrip("\n") for line in lines]
    preface, foot, decisions = split(plain)
    numbers = [number for number, _ in decisions]
    rows = {m[1] for line in preface for m in [ROW.match(line)] if m}
    missing = [number for number in numbers if number not in rows]
    if missing or len(set(numbers)) != len(numbers):
        print(f"decisions: no row in the index for {', '.join(missing) or 'none'};"
              " or a number twice")
        return 1
    slugs = {}
    for number, body in decisions:
        slugs[slug(body[0][3:])] = number
    folder.mkdir(parents=True, exist_ok=True)
    total, unresolved = 0, []
    for number, body in decisions:
        text, changed, bad = rewrite(number, trim(body), slugs)
        total += changed
        unresolved += bad
        (folder / f"{number}.md").write_text("\n".join(text) + "\n", encoding="utf-8")
    linked = [
        ROW.sub(lambda m: f"| [{m[1]}](decisions/{m[1]}.md) |", line) for line in preface
    ]
    source.write_text("\n".join(trim(linked) + [""] + foot) + "\n", encoding="utf-8")
    for number, target in unresolved:
        print(f"unresolved: {number} {target}")
    print(f"decisions: {len(decisions)} moved, {total} links rewritten, "
          f"{len(unresolved)} anchors unresolved")
    return 0


def main_check(source, folder, old):
    files = sorted(folder.glob("D-*.md"))
    size = len(source.read_bytes()) + sum(len(path.read_bytes()) for path in files)
    spread = abs(size - old)
    print(f"decisions: {len(files)} files, {size} bytes, old {old}, difference {spread}")
    return 0 if spread <= PER_FILE * len(files) else 1


def main():
    args = sys.argv[1:]
    if len(args) == 4 and args[0] == "--check":
        return main_check(Path(args[1]), Path(args[2]), int(args[3]))
    if len(args) == 2:
        return main_split(Path(args[0]), Path(args[1]))
    print(__doc__)
    return 2


sys.exit(main())
