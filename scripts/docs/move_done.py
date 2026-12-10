"""Move the Roadmap's finished items to docs/Done.md (G-2).

Usage:
  move_done.py [<Roadmap.md> <Done.md>]
      moves every item marked 🟩 out of the Roadmap's detail sections into
      the Done page, under the heading it came from, and links the 🟩 rows
      of "At a glance" to it. A second run moves nothing.
  move_done.py --check [<Roadmap.md> <Done.md>]
      exits 1, naming them, while a 🟩 item is still in the Roadmap.
  move_done.py --map <old Roadmap.md> [<Roadmap.md> <Done.md>]
      prints "<old line> <file> <new line>" for every non-blank line of the
      old Roadmap; exits 1, with the count, if any has no new place.
  move_done.py --cite <old Roadmap.md> [<Roadmap.md> <Done.md>] [--in FILE...]
        [--old-done FILE]
      rewrites each "Roadmap.md:<a>[-<b>]" and "Done.md:<a>[-<b>]" citation (with or without the
      "docs/" prefix) to the file and range its lines now hold, once, after
      a move: the old Roadmap is `git show HEAD:docs/Roadmap.md` taken
      before the move. A range split across both files names the file with
      most of its lines. Files: the repository's documents and scripts, or
      those given with --in. A Done citation follows the Done page's own
      shift: --old-done is the page before the move (default: its copy at
      HEAD, else empty, when Done citations are left alone).

An item is a bullet that begins "* 🟩 **" with its indented lines (and the
blank lines between them), or a heading that begins "### 🟩" with everything
to the next heading. A 🟨 item stays whole. Defaults: docs/Roadmap.md and
docs/Done.md, from the repository root. Run by hand when an item turns 🟩.
"""

import argparse
import difflib
import re
import subprocess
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
CITE = re.compile(
    r"(?P<prefix>(?:docs/)?)(?P<name>Roadmap|Done)\.md:(?P<a>\d+)(?:(?P<dash>-)(?P<tilde>~?)(?P<b>\d+)?)?"
)
CITE_SCOPE = ("docs", "HANDOFF.md", "CLAUDE.md", "AGENTS.md", "scripts")
CITE_SCOPE += ("README.md", "CONTRIBUTING.md")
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
        if line.startswith((BULLET, SECTION)):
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
            if line.startswith((BULLET, SECTION)):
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


def like(line, candidates, floor=0.6):
    """Index of the candidate most like the line, when it is like enough."""
    best, score = None, floor
    for at, other in enumerate(candidates):
        ratio = difflib.SequenceMatcher(None, line, other).ratio()
        if ratio > score:
            best, score = at, ratio
    return best


def block_map(old_block, new_block, first_old, first_new):
    """{old line number: new line number} inside one moved item.

    Lines that stayed carry over; a changed span pairs its lines by rank; a
    deleted line takes the next line of the block, or the block's last.
    """
    mapping = {}
    matcher = difflib.SequenceMatcher(None, old_block, new_block, False)
    for tag, i1, i2, j1, j2 in matcher.get_opcodes():
        for k in range(i2 - i1):
            if tag == "equal":
                j = j1 + k
            elif tag == "replace":
                j = j1 + min(k, j2 - j1 - 1)
            else:  # delete
                j = min(j1, len(new_block) - 1)
            mapping[first_old + i1 + k + 1] = first_new + j + 1
    return mapping


def line_map(old, road, done):
    """{old line number: (file, new line number)} for the non-blank old lines.

    Each old item marked 🟩 is paired with the Done page's item of the same
    title (its group heading tells two equal titles apart), however the
    mover reworded it; every other line is matched, in order, against the
    new Roadmap (a line the mover changed, a table row, is paired with its
    most like line).
    """
    moved, mapping = set(), {}
    taken, there = set(), find_items(done)
    for start, end, heading, title in find_items(old):
        pool = [n for n, item in enumerate(there) if item[3] == title]
        pool = [n for n in pool if n not in taken]
        pool.sort(key=lambda n: there[n][2] != heading)
        if not pool:
            continue
        taken.add(pool[0])
        first, last = there[pool[0]][:2]
        for n, place in block_map(
            old[start:end], done[first:last], start, first
        ).items():
            mapping[n] = ("Done.md", place)
        moved.update(range(start, end))
    rest = [i for i in range(len(old)) if i not in moved]
    matcher = difflib.SequenceMatcher(None, [old[i] for i in rest], road, False)
    blocks = []
    for tag, i1, i2, j1, j2 in matcher.get_opcodes():
        if tag == "equal":
            for k in range(i2 - i1):
                mapping[rest[i1 + k] + 1] = ("Roadmap.md", j1 + k + 1)
        elif tag == "replace":
            blocks.append((rest[i1:i2], j1, j2))
            pool = list(range(j1, j2))
            for i in range(i1, i2):
                best = like(old[rest[i]], [road[j] for j in pool])
                if best is not None:
                    mapping[rest[i] + 1] = ("Roadmap.md", pool[best] + 1)
                    pool = pool[best + 1 :]
    # an item the mover moved with its mark or its last words changed
    for n in range(1, len(old) + 1):
        if n not in mapping and old[n - 1].strip():
            at = like(old[n - 1], done, 0.85)
            near = mapping.get(n - 1)  # the line after one that moved moved too
            if at is None and near and near[0] == "Done.md" and near[1] < len(done):
                at = near[1] if like(old[n - 1], [done[near[1]]], 0.5) == 0 else None
            if at is not None:
                mapping[n] = ("Done.md", at + 1)
    # what is left of a replaced block takes the place its rank in the block gives
    for numbers, j1, j2 in blocks:
        for rank, i in enumerate(numbers):
            if i + 1 not in mapping:
                j = j1 + rank * (j2 - j1) // len(numbers)
                mapping[i + 1] = ("Roadmap.md", j + 1)
    return {n: place for n, place in mapping.items() if old[n - 1].strip()}


def unmapped(old, mapping):
    return [n for n, line in enumerate(old, 1) if line.strip() and n not in mapping]


def done_map(old, page):
    """{old Done line: ("Done.md", new line)}: the page only gains lines."""
    matcher = difflib.SequenceMatcher(None, old, page, False)
    mapping = {}
    for tag, i1, i2, j1, _ in matcher.get_opcodes():
        if tag == "equal":
            for k in range(i2 - i1):
                mapping[i1 + k + 1] = ("Done.md", j1 + k + 1)
    return {n: place for n, place in mapping.items() if old[n - 1].strip()}


def retarget(match, mapping, old_count):
    """(text, split) for one citation; None when its lines have no new place."""
    first = int(match.group("a"))
    last = int(match.group("b")) if match.group("b") else first
    places = [mapping[n] for n in range(first, last + 1) if n in mapping]
    if not places:  # blank lines only: the next line that is not
        later = [n for n in range(first, old_count + 1) if n in mapping]
        if not later:
            return None
        places = [mapping[later[0]]]
    count = {}
    for name, _ in places:
        count[name] = count.get(name, 0) + 1
    name = max(count, key=lambda k: (count[k], k == "Roadmap.md"))
    numbers = [n for f, n in places if f == name]
    low, high = min(numbers), max(numbers)
    text = f"{match.group('prefix')}{name}:{low}"
    if match.group("dash"):
        text += "-" + match.group("tilde") + (str(high) if match.group("b") else "")
    elif high != low:
        text += f"-{high}"
    return text, len(count) > 1


def cite_files(root, names):
    out = subprocess.run(
        ["git", "ls-files", "--", *CITE_SCOPE],
        capture_output=True,
        text=True,
        check=False,
        cwd=root,
    )
    listed = out.stdout.split() if out.returncode == 0 else []
    return [root / n for n in listed] if listed else names


def cite(old, road, done, files, old_done=()):
    """Rewrite the citations of the old pages' lines; the exit code."""
    mapping = line_map(old, road, done)
    lost = unmapped(old, mapping)
    if lost:
        print(f"move_done: {len(lost)} old lines have no new place: {lost[:20]}")
        return 1
    places = {"Roadmap": (mapping, len(old))}
    if any(line.strip() for line in old_done):
        shifted = done_map(list(old_done), done)
        lost = unmapped(list(old_done), shifted)
        if lost:
            print(
                f"move_done: {len(lost)} old Done lines have no new place: {lost[:20]}"
            )
            return 1
        places["Done"] = (shifted, len(old_done))
    plan, changed, same, split, failed = {}, 0, 0, [], []
    for path in files:
        try:
            text = path.read_text(encoding="utf-8")
        except (OSError, UnicodeDecodeError):
            continue

        def sub(match, path=path):
            nonlocal changed, same
            if match.group("name") not in places:  # no old Done page: left as is
                same += 1
                return match.group(0)
            result = retarget(match, *places[match.group("name")])
            if result is None:
                failed.append(f"{path}: {match.group(0)}")
                return match.group(0)
            new, parted = result
            if parted:
                split.append(f"{path}: {match.group(0)} -> {new}")
            if new == match.group(0):
                same += 1
            else:
                changed += 1
            return new

        new_text = CITE.sub(sub, text)
        if new_text != text:
            plan[path] = new_text
    if failed:
        print("\n".join(failed))
        print(f"move_done: {len(failed)} citations have no new place; nothing written")
        return 1
    for path, new_text in plan.items():
        path.write_text(new_text, encoding="utf-8")
    print("\n".join(split))
    print(f"{changed} citations rewritten, {len(split)} split ({same} unchanged)")
    return 0


def old_done_page(given, done):
    """The Done page before the move: FILE, else HEAD's copy, else empty."""
    if given:
        return Path(given).read_text(encoding="utf-8").split("\n")
    out = subprocess.run(
        ["git", "ls-files", "--full-name", "--", done.name],
        capture_output=True,
        text=True,
        check=False,
        cwd=done.resolve().parent,
    )
    if out.returncode or not out.stdout.strip():
        return []
    shown = subprocess.run(
        ["git", "show", f"HEAD:{out.stdout.splitlines()[0]}"],
        capture_output=True,
        text=True,
        check=False,
        cwd=done.resolve().parent,
    )
    return shown.stdout.split("\n") if shown.returncode == 0 else []


def main(argv):
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--map", metavar="OLD")
    parser.add_argument("--cite", metavar="OLD")
    parser.add_argument("--old-done", metavar="FILE")
    parser.add_argument("--in", dest="files", nargs="+")
    parser.add_argument("paths", nargs="*")
    args = parser.parse_args(argv)
    check, paths = args.check, args.paths
    roadmap = Path(paths[0]) if paths else ROOT / "docs/Roadmap.md"
    done = Path(paths[1]) if len(paths) > 1 else ROOT / "docs/Done.md"
    if args.map or args.cite:
        old = Path(args.map or args.cite).read_text(encoding="utf-8").split("\n")
        road = roadmap.read_text(encoding="utf-8").split("\n")
        page = done.read_text(encoding="utf-8").split("\n")
        if args.cite:
            files = [Path(f) for f in args.files] if args.files else None
            before = old_done_page(args.old_done, done)
            return cite(old, road, page, files or cite_files(ROOT, []), before)
        mapping = line_map(old, road, page)
        for number in sorted(mapping):
            print(number, *mapping[number])
        lost = unmapped(old, mapping)
        print(f"move_done: {len(lost)} old lines have no new place", file=sys.stderr)
        return 1 if lost else 0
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
