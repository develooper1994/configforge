"""Exercise scripts/docs/move_done.py on a small Roadmap (G-2).

Usage: test_move_done.py <move_done.py> <build dir>
"""

import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

ROADMAP = """# Roadmap

### Marks

A mark moves one way.

### At a glance

| Mark | Item | Where |
| :--: | ---- | ----- |
| 🟩 | Finished bullet | D-1 |
| 🟨 | Half bullet | D-2 |
| 🟩 | Finished section | D-3 |

## Ideas

### 🟩 Finished section

Its first paragraph.

Its second paragraph.

### Mixed

* 🟩 **Finished bullet.** First line,
  second line,

  third line after a blank.
* 🟨 **Half bullet.** Done in part;
  the rest is open.
* ⬜ **Open bullet.** Nothing yet.

### Last

* 🟩 **Another finished bullet.** One line.
"""


def run(script, *args):
    return subprocess.run(
        [sys.executable, str(script), *map(str, args)],
        capture_output=True,
        text=True,
        check=False,
    )


def main():
    script, build_dir = map(Path, sys.argv[1:])
    with TemporaryDirectory(dir=build_dir) as directory:
        root = Path(directory)
        roadmap = root / "Roadmap.md"
        done = root / "Done.md"
        roadmap.write_text(ROADMAP, encoding="utf-8")

        before = run(script, "--check", roadmap, done)
        assert before.returncode == 1, before

        moved = run(script, roadmap, done)
        assert moved.returncode == 0, moved
        assert "3 items" in moved.stdout.splitlines()[-1], moved

        text = roadmap.read_text(encoding="utf-8")
        assert "🟩 **" not in text and "### 🟩" not in text
        assert "🟨 **Half bullet.** Done in part;\n  the rest is open.\n" in text
        assert "⬜ **Open bullet.**" in text
        assert "| 🟨 | Half bullet | D-2 |" in text  # untouched
        assert "| 🟩 | Finished bullet | D-1 ([done](Done.md#mixed)) |" in text
        assert (
            "| 🟩 | Finished section | D-3 ([done](Done.md#finished-section)) |" in text
        )
        assert "\n\n\n" not in text  # no gap left behind

        page = done.read_text(encoding="utf-8")
        assert page.startswith("# Done, not yet released\n")
        order = [
            page.index(piece)
            for piece in (
                "## Ideas\n\n### 🟩 Finished section\n",
                "Its second paragraph.\n",
                "## Mixed\n\n* 🟩 **Finished bullet.** First line,\n",
                "  third line after a blank.\n",
                "## Last\n\n* 🟩 **Another finished bullet.**",
            )
        ]
        assert order == sorted(order), order
        assert "Half bullet" not in page

        again = run(script, "--check", roadmap, done)
        assert again.returncode == 0, again
        snapshot = (text, page)
        second = run(script, roadmap, done)
        assert second.returncode == 0 and "0 items" in second.stdout, second
        assert (
            roadmap.read_text(encoding="utf-8"),
            done.read_text(encoding="utf-8"),
        ) == snapshot

        # a later item joins the group it came from, after the earlier ones
        roadmap.write_text(
            text.replace(
                "* ⬜ **Open bullet.** Nothing yet.\n",
                "* ⬜ **Open bullet.** Nothing yet.\n* 🟩 **Late bullet.** Now done.\n",
            ),
            encoding="utf-8",
        )
        third = run(script, roadmap, done)
        assert third.returncode == 0 and "1 items" in third.stdout, third
        page = done.read_text(encoding="utf-8")
        assert page.count("## Mixed\n") == 1
        assert page.index("Late bullet") < page.index("## Last")
        assert page.index("Late bullet") > page.index("third line")

        citations(script, root)
        done_citations(script, root)
        reworded_citations(script, root)


def citations(script, root):
    """--map and --cite follow every line of the old Roadmap to where it went."""
    old = ROADMAP.replace(
        "One line.\n", "One line.\n* ⬜ **Flipped.** Opens,\n  closes.\n"
    )
    lines = old.split("\n")

    def at(prefix):
        return next(n for n, line in enumerate(lines, 1) if line.startswith(prefix))

    (root / "old.md").write_text(old, encoding="utf-8")
    roadmap, done = root / "R.md", root / "D.md"
    # the mark flips and a word is added in the same commit as the move
    roadmap.write_text(
        old.replace("⬜ **Flipped", "🟩 **Flipped").replace("closes.", "closes, done."),
        encoding="utf-8",
    )
    assert run(script, roadmap, done).returncode == 0

    mapped = run(script, "--map", root / "old.md", roadmap, done)
    assert mapped.returncode == 0 and "0 old lines" in mapped.stderr, mapped
    places = {
        int(a): (f, int(b))
        for a, f, b in (row.split() for row in mapped.stdout.splitlines())
    }
    assert places[at("Its second")][0] == "Done.md"
    assert places[at("* ⬜ **Open")][0] == "Roadmap.md"
    assert places[at("  closes.")][0] == "Done.md"  # moved, and reworded
    assert at("### Mixed") + 1 not in places  # a blank line has no place

    first, last = at("* 🟩 **Finished bullet"), at("  third line")
    note = root / "note.md"
    note.write_text(
        f"Roadmap.md:{at('Its second')} and docs/Roadmap.md:{at('* ⬜ **Open')}\n"
        f"Roadmap.md:{first - 2}-{last} and Roadmap.md:{at('  closes.')}-~{at('  closes.')}\n",
        encoding="utf-8",
    )
    cited = run(script, "--cite", root / "old.md", roadmap, done, "--in", note)
    assert cited.returncode == 0, cited
    assert "4 citations rewritten, 1 split" in cited.stdout, cited
    text = note.read_text(encoding="utf-8")
    row1, row2, _ = text.split("\n")
    assert row1.startswith(
        f"Done.md:{places[at('Its second')][1]} and docs/Roadmap.md:"
    )
    assert row1.endswith(f"docs/Roadmap.md:{places[at('* ⬜ **Open')][1]}"), row1
    assert row2.split(" and ")[0].startswith("Done.md:"), row2  # split: most is Done
    assert f"Done.md:{places[at('  closes.')][1]}-~" in row2, row2


def done_citations(script, root):
    """--cite also follows the Done page's own lines when a group grows."""
    roadmap, done = root / "R2.md", root / "D2.md"
    roadmap.write_text(ROADMAP, encoding="utf-8")
    assert run(script, roadmap, done).returncode == 0
    old_roadmap, old_done = root / "old2.md", root / "olddone2.md"
    old_roadmap.write_text(roadmap.read_text(encoding="utf-8"), encoding="utf-8")
    old_done.write_text(done.read_text(encoding="utf-8"), encoding="utf-8")
    lines = done.read_text(encoding="utf-8").split("\n")
    target = next(n for n, x in enumerate(lines, 1) if x.startswith("* 🟩 **Another"))
    # a second item joins an earlier group, so the later group moves down
    roadmap.write_text(
        roadmap.read_text(encoding="utf-8").replace(
            "* ⬜ **Open bullet.** Nothing yet.\n",
            "* ⬜ **Open bullet.** Nothing yet.\n* 🟩 **Late bullet.** Now done.\n",
        ),
        encoding="utf-8",
    )
    assert run(script, roadmap, done).returncode == 0
    shifted = next(
        n
        for n, x in enumerate(done.read_text(encoding="utf-8").split("\n"), 1)
        if x.startswith("* 🟩 **Another")
    )
    assert shifted > target, (shifted, target)
    note = root / "note2.md"
    note.write_text(f"see docs/Done.md:{target - 2}-{target}\n", encoding="utf-8")
    cited = run(
        script, "--cite", old_roadmap, roadmap, done, "--old-done", old_done,
        "--in", note,
    )  # fmt: skip
    assert cited.returncode == 0, cited
    assert "1 citations rewritten" in cited.stdout, cited
    expect = f"see docs/Done.md:{shifted - 2}-{shifted}\n"
    assert note.read_text(encoding="utf-8") == expect, note.read_text()


def reworded_citations(script, root):
    """An item whose first line and body change as it moves is found by title."""
    old = ROADMAP.replace(
        "* 🟩 **Another finished bullet.** One line.\n",
        "* 🟩 **Another finished bullet.** One line (the old way of doing it, kept for history),\n"
        "  with a body that says plenty.\n",
    )
    lines = old.split("\n")
    (root / "old3.md").write_text(old, encoding="utf-8")
    roadmap, done = root / "R3.md", root / "D3.md"
    roadmap.write_text(old, encoding="utf-8")
    # the mover-by-hand edit: drop the parenthesis, change one word
    done.write_text(
        "## Ideas\n\n"
        "* 🟩 **Another finished bullet.** One line,\n"
        "  with a body that says much.\n",
        encoding="utf-8",
    )
    roadmap.write_text(
        old.replace(
            "* 🟩 **Another finished bullet.** One line (the old way of doing it, kept for history),\n"
            "  with a body that says plenty.\n",
            "",
        ),
        encoding="utf-8",
    )
    first = next(n for n, x in enumerate(lines, 1) if x.startswith("* 🟩 **Another"))
    mapped = run(script, "--map", root / "old3.md", roadmap, done)
    assert mapped.returncode == 0 and "0 old lines" in mapped.stderr, mapped
    places = {
        int(a): (f, int(b))
        for a, f, b in (row.split() for row in mapped.stdout.splitlines())
    }
    assert places[first] == ("Done.md", 3), places
    assert places[first + 1] == ("Done.md", 4), places
    note = root / "note3.md"
    note.write_text(f"Roadmap.md:{first}\n", encoding="utf-8")
    cited = run(script, "--cite", root / "old3.md", roadmap, done, "--in", note)
    assert cited.returncode == 0, cited
    assert note.read_text(encoding="utf-8").startswith("Done.md:3"), cited


main()
