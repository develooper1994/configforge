"""Move the Roadmap's finished items to docs/Done.md (G-2).

Usage:
  move_done.py [<Roadmap.md> <Done.md>]
      moves every item marked 🟩 out of the Roadmap's detail sections into
      the Done page, under the heading it came from, and links the 🟩 rows
      of "At a glance" to it. A second run moves nothing.
  move_done.py --check [<Roadmap.md> <Done.md>]
      exits 1, naming them, while a 🟩 item is still in the Roadmap.

An item is a bullet that begins "* 🟩 **" with its indented lines (and the
blank lines between them), or a heading that begins "### 🟩" with everything
to the next heading. A 🟨 item stays whole. Defaults: docs/Roadmap.md and
docs/Done.md, from the repository root. Run by hand when an item turns 🟩.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TITLE = "# Done, not yet released"
PREFACE = (
    "Items of the Roadmap marked 🟩: on `main` and verified, not in a "
    "published version. Each keeps the heading it had; the Roadmap's row in "
    '"At a glance" links here.'
)
FENCE = re.compile(r"^ {0,3}(`{3,}|~{3,})")
HEADING = re.compile(r"^(#{1,6}) +(.*?)\s*$")
BULLET = "* 🟩 **"
SECTION = "### 🟩"


def slug(text):
    """The anchor mkdocs gives a heading."""
    text = re.sub(r"[^\w\s-]", "", text.lower()).strip()
    return re.sub(r"[-\s]+", "-", text)


def norm(text):
    return re.sub(r"[^a-z0-9]", "", text.lower())


def fenced(lines):
    """True for each line inside, or opening or closing, a code fence."""
    flags, mark = [], None
    for line in lines:
        match = FENCE.match(line)
        inside = mark is not None
        if match and mark is None:
            mark, inside = match.group(1)[0], True
        elif match and match.group(1)[0] == mark:
            mark = None
            inside = True
        flags.append(inside)
    return flags


def item_end(lines, flags, start):
    """The index after the item that begins at start, trailing blanks out."""
    if lines[start].startswith(SECTION):
        end = start + 1
        while end < len(lines) and not (
            HEADING.match(lines[end])
            and not flags[end]
            and len(HEADING.match(lines[end]).group(1)) <= 3
        ):
            end += 1
    else:
        end = start + 1
        while end < len(lines):
            if lines[end].startswith(" "):
                end += 1
                continue
            look = end
            while look < len(lines) and not lines[look].strip():
                look += 1
            if look > end and look < len(lines) and lines[look].startswith(" "):
                end = look + 1
                continue
            break
    while not lines[end - 1].strip():
        end -= 1
    return end


def title_of(first):
    if first.startswith(SECTION):
        text = first[len(SECTION) :].strip()
        return re.sub(r"\s*\(.*$", "", text)
    match = re.match(r"\* 🟩 \*\*(.*?)\*\*", first)
    return match.group(1).rstrip(".") if match else first


def find_items(lines):
    """[(start, end, group heading, title)] of the 🟩 items, in order."""
    flags = fenced(lines)
    items, group, sub = [], None, None
    index = 0
    while index < len(lines):
        line = lines[index]
        if flags[index]:
            index += 1
            continue
        match = HEADING.match(line)
        if match and not line.startswith(SECTION):
            level = len(match.group(1))
            if level == 2:
                group, sub = match.group(2), None
            elif level == 3:
                sub = match.group(2)
        if line.startswith(BULLET) or line.startswith(SECTION):
            end = item_end(lines, flags, index)
            if line.startswith(SECTION):
                heading = group
            else:
                heading = sub or group
            items.append((index, end, heading, title_of(line)))
            # a section is skipped whole; a bullet's lines hold no heading
            index = end
            continue
        index += 1
    return items


def read_done(path):
    """(groups) as {heading: body}, in order; the preface is rebuilt."""
    groups = {}
    if not path.exists():
        return groups
    lines = path.read_text(encoding="utf-8").split("\n")
    flags = fenced(lines)
    name = None
    for line, inside in zip(lines, flags):
        match = None if inside else HEADING.match(line)
        if match and len(match.group(1)) == 2:
            name = match.group(2)
            groups[name] = []
        elif name is not None:
            groups[name].append(line)
    return {k: "\n".join(v).strip("\n") for k, v in groups.items()}


def add_block(body, block):
    if not body:
        return block
    last = max(body.rfind("\n* "), body.rfind("\n### "), -1)
    after_section = (
        body.startswith("### ") if last < 0 else body[last + 1 :].startswith("### ")
    )
    gap = "\n\n" if block.startswith("### ") or after_section else "\n"
    return body + gap + block


def write_done(path, groups):
    parts = [TITLE, "", PREFACE]
    for name, body in groups.items():
        parts += ["", f"## {name}", "", body]
    path.write_text("\n".join(parts) + "\n", encoding="utf-8")


def link_rows(lines, groups, done_name):
    """Add a link to the Done page to each 🟩 row of the table that has none."""
    entries = []  # (normalised title, anchor)
    for name, body in groups.items():
        entries.append((None, slug(name)))
        for line in body.split("\n"):
            if line.startswith(BULLET) or line.startswith(SECTION):
                anchor = (
                    slug(line[len(SECTION) :])
                    if line.startswith(SECTION)
                    else slug(name)
                )
                entries.append((norm(title_of(line)), anchor))
    for number, line in enumerate(lines):
        if not line.startswith("| 🟩 |"):
            continue
        cells = line.rstrip().rstrip("|").split(" | ")
        if len(cells) < 3 or "](" in cells[-1]:
            continue
        item = norm(re.sub(r"\(.*", "", cells[1]))
        for title, anchor in entries:
            if (
                title
                and len(title) >= 8
                and len(item) >= 8
                and (item.startswith(title) or title.startswith(item))
            ):
                cells[-1] = f"{cells[-1].strip()} ([done]({done_name}#{anchor}))"
                lines[number] = " | ".join(cells) + " |"
                break


def main(argv):
    check = "--check" in argv
    args = [a for a in argv if a != "--check"]
    roadmap = Path(args[0]) if args else ROOT / "docs/Roadmap.md"
    done = Path(args[1]) if len(args) > 1 else ROOT / "docs/Done.md"
    lines = roadmap.read_text(encoding="utf-8").split("\n")
    items = find_items(lines)

    if check:
        for start, _, _, title in items:
            print(f"{roadmap}:{start + 1}: marked 🟩, still in the Roadmap: {title}")
        return 1 if items else 0

    groups = read_done(done)
    out, position, moved = [], 0, 0
    for start, end, heading, _ in items:
        out += lines[position:start]
        block = "\n".join(lines[start:end])
        groups[heading] = add_block(groups.get(heading, ""), block)
        moved += end - start
        position = end
        if lines[start].startswith(SECTION):  # the blank lines that closed it
            while position < len(lines) and not lines[position].strip():
                position += 1
        elif out and not out[-1].strip():  # a bullet: one gap, not two
            while (
                position < len(lines)
                and not lines[position].strip()
                and (position + 1 >= len(lines) or not lines[position + 1].strip())
            ):
                position += 1
            if position < len(lines) and not lines[position].strip():
                position += 1
    out += lines[position:]
    if items:
        link_rows(out, groups, done.name)
        roadmap.write_text("\n".join(out), encoding="utf-8")
        write_done(done, groups)
    elif done.exists():
        before = list(out)
        link_rows(out, groups, done.name)
        if out != before:
            roadmap.write_text("\n".join(out), encoding="utf-8")
    print(
        f"move_done: {len(items)} items, {moved} lines out of the Roadmap, "
        f"{moved} lines into the Done page (headings and preface not counted)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
