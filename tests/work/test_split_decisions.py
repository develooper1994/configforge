"""Exercise scripts/docs/split_decisions.py on a small Decisions.md (G-1b).

Usage: test_split_decisions.py <split_decisions.py> <build dir>
"""

import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

SOURCE = """# Decisions

## Decision Index

| ID | Subject | Blocks | Status |
| -- | ------- | ------ | ------ |
| D-01 | One | x | **Decided** |
| D-02 | Two | x | **Decided** |
| D-03 | Three | x | **Decided** |

---

## D-01 — One

See [the design](Design.md) and [web](https://example.org/a).

```text
## D-99 — Not a decision
```

---

## D-02 — Two

Back to [one](#d-01-one), [itself](#d-02-two) and [nowhere](#no-such-heading).

---

## D-03 — Three

Last text.

---

## Closing

The foot stays in the index.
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
        source = root / "Decisions.md"
        folder = root / "decisions"
        source.write_text(SOURCE, encoding="utf-8")
        size = len(SOURCE.encode())

        done = run(script, source, folder)
        assert done.returncode == 0, done
        assert done.stdout.splitlines()[-1] == (
            "decisions: 3 moved, 2 links rewritten, 1 anchors unresolved"
        ), done
        assert sorted(p.name for p in folder.iterdir()) == [
            "D-01.md",
            "D-02.md",
            "D-03.md",
        ]
        one = (folder / "D-01.md").read_text(encoding="utf-8")
        assert one.startswith("## D-01 — One\n")
        assert "[the design](../Design.md)" in one and "(https://example.org/a)" in one
        assert "## D-99 — Not a decision" in one  # kept inside the fence
        two = (folder / "D-02.md").read_text(encoding="utf-8")
        assert "[one](D-01.md)" in two and "[itself](#d-02-two)" in two
        assert "(#no-such-heading)" in two  # listed, not guessed
        index = source.read_text(encoding="utf-8")
        for number in ("01", "02", "03"):
            assert f"| [D-{number}](decisions/D-{number}.md) |" in index
        assert "\n---\n\n## Closing\n\nThe foot stays in the index.\n" in index
        assert "## D-0" not in index and "Last text" not in index

        done = run(script, "--check", source, folder, size)
        assert done.returncode == 0, done
        done = run(script, "--check", source, folder, size + 5000)
        assert done.returncode == 1, done

        # a section with no row in the index stops the split
        source.write_text(
            SOURCE.replace("| D-03 | Three | x | **Decided** |\n", ""),
            encoding="utf-8",
        )
        done = run(script, source, root / "other")
        assert done.returncode == 1 and "D-03" in done.stdout, done
        assert not (root / "other").exists()


main()
