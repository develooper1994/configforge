"""Exercise scripts/check/decisions.py on small trees (G-1a).

Usage: test_decisions.py <decisions.py> <build dir>
"""

import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

INDEX = """# Decisions

## Decision Index

| ID | Subject | Blocks | Status |
| -- | ------- | ------ | ------ |
| [D-01](decisions/D-01.md) | One | x | **Decided** |
| [D-02](decisions/D-02.md) | Two | x | **Decided** |
"""

BOTH = {"D-01.md": "## D-01 — One\n\nText.\n", "D-02.md": "## D-02 — Two\n"}


def build(root, index=INDEX, files=None):
    (root / "docs" / "decisions").mkdir(parents=True)
    (root / "docs" / "Decisions.md").write_text(index, encoding="utf-8")
    for name, text in (BOTH if files is None else files).items():
        (root / "docs" / "decisions" / name).write_text(text, encoding="utf-8")


def run(script, root):
    return subprocess.run(
        [sys.executable, str(script), str(root)],
        capture_output=True,
        text=True,
        check=False,
    )


def expect(script, build_dir, message, **kwargs):
    with TemporaryDirectory(dir=build_dir) as directory:
        root = Path(directory)
        build(root, **kwargs)
        done = run(script, root)
    if message is None:
        assert done.returncode == 0, done
        return
    assert done.returncode == 1, done
    first = done.stdout.splitlines()[0] if done.stdout else ""
    assert first.startswith("decisions: ") and message in first, done


def main():
    script, build_dir = map(Path, sys.argv[1:])
    with TemporaryDirectory(dir=build_dir) as directory:
        root = Path(directory)
        (root / "docs").mkdir()
        (root / "docs" / "Decisions.md").write_text("## D-01 — One\n", encoding="utf-8")
        assert run(script, root).returncode == 0  # no docs/decisions: passes
    expect(script, build_dir, None)
    expect(
        script,
        build_dir,
        "D-03.md: not linked",
        files=dict(BOTH, **{"D-03.md": "## D-03 — Three\n"}),
    )
    expect(
        script,
        build_dir,
        "D-02.md: does not exist",
        files={"D-01.md": "## D-01 — One\n"},
    )
    expect(
        script,
        build_dir,
        "D-02.md: heading",
        files={"D-01.md": "## D-01 — One\n", "D-02.md": "## D-05 — Two\n"},
    )
    expect(
        script,
        build_dir,
        "D-02.md: does not start with",
        files={"D-01.md": "## D-01 — One\n", "D-02.md": "text\n"},
    )
    expect(
        script,
        build_dir,
        "Decisions.md: heading '## D-03",
        index=INDEX + "\n## D-03 — Left\n",
    )
    expect(
        script,
        build_dir,
        "D-01.md: linked twice",
        index=INDEX + "| [D-01](decisions/D-01.md) | Again | x | y |\n",
    )


main()
