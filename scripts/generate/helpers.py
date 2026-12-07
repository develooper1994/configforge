#!/usr/bin/env python3
"""The table of the helpers the readers write for themselves (X-18, D-150).

Reads docs/Codemap.md (a file's name in backticks, then "- <symbol> <first>-<last>"
lines) and scripts/generate/helpers.txt, and writes docs/Layout.md between
<!-- helpers:begin --> and <!-- helpers:end -->.

    helpers.py           write the table
    helpers.py --check   exit 1 when the written table differs, or a line of
                         helpers.txt names a function the Codemap does not list
"""

import os
import re
import sys

ROOT = os.path.normpath(
    os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
)
CODEMAP = os.path.join(ROOT, "docs", "Codemap.md")
LIST = os.path.join(ROOT, "scripts", "generate", "helpers.txt")
PAGE = os.path.join(ROOT, "docs", "Layout.md")
BEGIN = "<!-- helpers:begin -->"
END = "<!-- helpers:end -->"
KINDS = ("utf8", "escape", "number", "space", "line")
DECISIONS = ("move", "keep", "shared")
LIB_DIRS = ("lib/text/", "lib/numeric/")


def read_codemap():
    """{file: {symbol: (first, last)}}; a symbol listed twice keeps its first."""
    files = {}
    cur = None
    with open(CODEMAP, encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            m = re.fullmatch(r"`([^`]+)`", line)
            if m:
                cur = files.setdefault(m.group(1), {})
                continue
            m = re.fullmatch(r"- (?:\S+ )*?(\w+) (\d+)(?:-(\d+))?", line)
            if m and cur is not None:
                first = int(m.group(2))
                last = int(m.group(3) or first)
                cur.setdefault(m.group(1), (first, last))
    return files


def read_list(files, errors):
    rows = []
    with open(LIST, encoding="utf-8") as f:
        for no, raw in enumerate(f, 1):
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            cells = [c.strip() for c in line.split("|")]
            where = f"helpers.txt:{no}"
            if len(cells) not in (5, 6):
                errors.append(f"{where}: want 5 or 6 fields, found {len(cells)}")
                continue
            kind, path, func, held, decision = cells[:5]
            note = cells[5] if len(cells) == 6 else ""
            if kind not in KINDS:
                errors.append(
                    "{}: kind {!r} is not one of {}".format(
                        where, kind, ", ".join(KINDS)
                    )
                )
                continue
            if decision not in DECISIONS:
                errors.append(
                    "{}: decision {!r} is not one of {}".format(
                        where, decision, ", ".join(DECISIONS)
                    )
                )
                continue
            span = files.get(path, {}).get(func)
            if span is None:
                errors.append(
                    f"{where}: docs/Codemap.md does not list {func} in {path} (rename it "
                    "here, or the Codemap is stale)"
                )
                continue
            if held != "-":
                found = any(
                    held in syms for p, syms in files.items() if p.startswith(LIB_DIRS)
                )
                if not found:
                    errors.append(
                        f"{where}: {func} names {held} as held in lib/, which lib/text and "
                        "lib/numeric do not list"
                    )
                    continue
            elif decision in ("move", "shared"):
                errors.append(
                    f"{where}: {func} is {decision} but nothing in lib/ holds it"
                )
                continue
            rows.append((kind, path, func, span[1] - span[0] + 1, held, decision, note))
    return rows


def table(rows):
    out = [
        "| Kind | File | Function | Lines | In lib/ | Decision |",
        "| --- | --- | --- | ---: | --- | --- |",
    ]
    for kind, path, func, n, held, decision, note in rows:
        d = decision + (f" ({note})" if note else "")
        held_cell = f"`{held}`" if held != "-" else "-"
        out.append(
            f"| {kind} | `{path.replace('lib/serialize/src/', '')}` | `{func}` | {n} | {held_cell} | {d} |"
        )
    out += [
        "",
        "| Kind | Copies | Lines in readers | Still to move |",
        "| --- | ---: | ---: | ---: |",
    ]
    for kind in KINDS:
        mine = [r for r in rows if r[0] == kind]
        move = sum(1 for r in mine if r[5] == "move")
        out.append(f"| {kind} | {len(mine)} | {sum(r[3] for r in mine)} | {move} |")
    return "\n".join(out)


def page_text(current, body):
    block = f"{BEGIN}\n{body}\n{END}"
    if BEGIN in current and END in current:
        head, rest = current.split(BEGIN, 1)
        return head + block + rest.split(END, 1)[1]
    return current.rstrip("\n") + "\n\n" + block + "\n"


def main(argv):
    check = argv[1:] == ["--check"]
    if argv[1:] and not check:
        print(__doc__)
        return 2
    errors = []
    for need in (CODEMAP, LIST, PAGE):
        if not os.path.isfile(need):
            errors.append(f"missing {os.path.relpath(need, ROOT)}")
    if errors:
        print("\n".join(errors))
        return 1
    files = read_codemap()
    rows = read_list(files, errors)
    if errors:
        print("\n".join(errors))
        return 1
    with open(PAGE, encoding="utf-8") as f:
        current = f.read()
    new = page_text(current, table(rows))
    if check:
        if new != current:
            print("docs/Layout.md is stale: run python3 scripts/generate/helpers.py")
            return 1
        print(f"helpers: {len(rows)} copies, docs/Layout.md is true")
        return 0
    with open(PAGE, "w", encoding="utf-8", newline="\n") as f:
        f.write(new)
    print(f"helpers: wrote {len(rows)} copies to docs/Layout.md")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
