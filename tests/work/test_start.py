"""Exercise scripts/check/start.py on small trees (G-3, D-160).

Usage: test_start.py <start.py> <build dir>
"""

import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

EXAMPLE = """int main(void) {
    /* start:2 */
    int a = 1;
    /* end:2 */
    /* start:3 */
    return a - 1;
    /* end:3 */
}
"""

PAGE = """# X

<!-- from examples/x.c start:2 -->
```c
int a = 1;
```

Some words.

<!-- from examples/x.c start:3 -->
```c
return a - 1;
```

<!-- output examples/x.c -->
```text
hello
```
"""


def build(root, page=PAGE, example=EXAMPLE, expected="hello\n", guide=None):
    (root / "docs" / "start").mkdir(parents=True)
    (root / "examples").mkdir()
    if page is not None:
        (root / "docs" / "start" / "x.md").write_text(page, encoding="utf-8")
    if guide is not None:
        (root / "docs" / "Guide.md").write_text(guide, encoding="utf-8")
    (root / "examples" / "x.c").write_text(example, encoding="utf-8")
    (root / "examples" / "x.expected").write_text(expected, encoding="utf-8")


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
    assert first.startswith("start: ") and message in first, (message, done)


def main():
    script, build_dir = map(Path, sys.argv[1:])
    # No docs/start/ at all, and an empty one: nothing to check.
    with TemporaryDirectory(dir=build_dir) as directory:
        assert run(script, Path(directory)).returncode == 0
    expect(script, build_dir, None, page=None)
    # Equal blocks pass, trailing blanks ignored.
    expect(script, build_dir, None)
    expect(
        script, build_dir, None, page=PAGE.replace("int a = 1;\n", "int a = 1;   \n")
    )
    # One line changed.
    expect(
        script,
        build_dir,
        "docs/start/x.md:4: block differs from examples/x.c start:2",
        page=PAGE.replace("int a = 1;", "int a = 2;"),
    )
    # A line more in the page.
    expect(
        script,
        build_dir,
        "block differs from examples/x.c start:3",
        page=PAGE.replace("return a - 1;\n", "return a - 1;\nreturn 0;\n"),
    )
    # The region is not in the file.
    expect(
        script,
        build_dir,
        "examples/x.c has no region start:3",
        example=EXAMPLE.replace("/* start:3 */", "/* begin:3 */"),
    )
    # A region with no end.
    expect(
        script,
        build_dir,
        "examples/x.c has no region start:3",
        example=EXAMPLE.replace("/* end:3 */", ""),
    )
    # The file is not there.
    expect(
        script,
        build_dir,
        "examples/y.c does not exist",
        page=PAGE.replace("examples/x.c start:3", "examples/y.c start:3"),
    )
    # A marker not followed by a fence.
    expect(
        script,
        build_dir,
        "docs/start/x.md:3: a marker not followed by a fenced block",
        page=PAGE.replace("start:2 -->\n```c", "start:2 -->\n\n```c"),
    )
    # A page with no marker.
    expect(
        script,
        build_dir,
        "docs/start/x.md: no code is tied to a file",
        page="# X\n\nNo code.\n",
    )
    # A valid tied block must not mask an unrelated unmarked code block.
    expect(
        script,
        build_dir,
        "fenced block without a source marker",
        page=PAGE + "\n```c\nint untracked;\n```\n",
    )
    expect(
        script,
        build_dir,
        "fenced block without a source marker",
        page="   ~~~c\n   int untracked;\n   ~~~\n\n" + PAGE,
    )
    # The output block differs from the expected output.
    expect(
        script,
        build_dir,
        "docs/start/x.md:16: output differs from examples/x.expected",
        expected="goodbye\n",
    )
    # Hash comments (Python) and slash comments (C++, Rust) mark regions too.
    expect(
        script,
        build_dir,
        None,
        example=EXAMPLE.replace("/* start:2 */", "// start:2").replace(
            "/* end:2 */", "# end:2"
        ),
    )
    # The Guide: a block without a marker is its own, one with a marker is held.
    expect(script, build_dir, None, guide="# G\n\n```c\nint untracked;\n```\n")
    expect(
        script,
        build_dir,
        "docs/Guide.md:4: block differs from examples/x.c start:2",
        guide=PAGE.replace("int a = 1;", "int a = 2;"),
    )
    print("work.start: 17 cases")
    return 0


if __name__ == "__main__":
    sys.exit(main())
