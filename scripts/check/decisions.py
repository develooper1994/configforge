"""The decision files and docs/Decisions.md agree (G-1a, D-159).

With no docs/decisions/ the check passes. With it: every D-*.md starts with
a "## D-<n>" heading that matches its name, is linked once from the index,
every link in the index reaches a file, and no "## D-" heading is left in
docs/Decisions.md.

Usage: decisions.py [source root]
"""

import re
import sys
from pathlib import Path

LINK = re.compile(r"\[(D-\d+)\]\(([^)\s]+)\)")
HEADING = re.compile(r"^## (D-\d+)\b")


def fail(reason):
    print(f"decisions: {reason}")
    return 1


def main():
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).parents[2]
    folder = root / "docs" / "decisions"
    if not folder.is_dir():
        return 0
    index = (root / "docs" / "Decisions.md").read_text(encoding="utf-8")
    for line in index.splitlines():
        if line.startswith("## D-"):
            return fail(
                f"docs/Decisions.md: heading '{line}' belongs in docs/decisions/"
            )

    linked = {}
    for number, target in LINK.findall(index):
        name = target.rsplit("/", 1)[-1]
        if not (root / "docs" / target).is_file():
            return fail(f"docs/{target}: does not exist (linked from the index)")
        if name in linked:
            return fail(f"docs/decisions/{name}: linked twice from the index")
        linked[name] = number

    for path in sorted(folder.glob("D-*.md")):
        text = path.read_text(encoding="utf-8").splitlines()
        first = text[0] if text else ""
        found = HEADING.match(first)
        if not found:
            return fail(f"docs/decisions/{path.name}: does not start with '## D-<n>'")
        if found[1] + ".md" != path.name:
            return fail(
                f"docs/decisions/{path.name}: heading says {found[1]}, the name differs"
            )
        if path.name not in linked:
            return fail(f"docs/decisions/{path.name}: not linked from the index")
    return 0


sys.exit(main())
