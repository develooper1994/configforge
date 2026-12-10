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


main()
