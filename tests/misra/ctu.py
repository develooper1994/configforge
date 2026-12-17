"""Exercise Rule 5.9 on small C89 translation units, not diagnostic fixtures."""

import json
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory


def reports(cppcheck, addon, root, sources, builds):
    root.mkdir(parents=True, exist_ok=True)
    cache = root / "cache"
    cache.mkdir(exist_ok=True)
    for name, text in sources.items():
        (root / name).write_text(text, encoding="ascii")
    commands = [
        {
            "directory": str(root),
            "file": str(root / name),
            "arguments": ["cc", "-std=c89", f"-DVARIANT={index}", "-c", name],
        }
        for index, name in enumerate(builds)
    ]
    project = root / "compile_commands.json"
    project.write_text(json.dumps(commands), encoding="ascii")
    run = subprocess.run(
        [
            cppcheck,
            f"--addon={addon}",
            f"--project={project}",
            f"--cppcheck-build-dir={cache}",
            "--enable=style",
            "--std=c89",
            "--quiet",
            "--template={file}:{line}:{column}: {id}",
        ],
        cwd=root,
        capture_output=True,
        text=True,
        check=True,
    )
    output = run.stdout + run.stderr
    if any(error in output for error in ("internalAstError", "syntaxError", "cppcheckError")):
        raise ValueError(output)
    return {
        Path(line.split(": ", 1)[0].rsplit(":", 2)[0]).name
        for line in output.splitlines()
        if line.endswith(": misra-c2012-5.9")
    }


def main():
    cppcheck, addon, directory = sys.argv[1:]
    root = Path(directory).resolve()
    a = "static int counted(void) { return 1; }\nint a(void) { return counted(); }\n"
    b = "static int counted(void) { return 2; }\nint b(void) { return counted(); }\n"
    shared = '#include "shared.h"\n'
    cases = [
        ("duplicate", {"a.c": a}, ("a.c", "a.c"), set()),
        ("distinct", {"a.c": a, "b.c": b}, ("a.c", "b.c"), {"a.c", "b.c"}),
        ("mixed", {"a.c": a, "b.c": b}, ("a.c", "a.c", "b.c"), {"a.c", "b.c"}),
        (
            "header",
            {
                "shared.h": "static int counted(void) { return 3; }\n",
                "a.c": shared + "int a(void) { return counted(); }\n",
                "b.c": shared + "int b(void) { return counted(); }\n",
            },
            ("a.c", "b.c"),
            {"shared.h"},
        ),
    ]
    root.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=root) as clean:
        for label, sources, builds, expected in cases:
            actual = reports(cppcheck, addon, Path(clean) / label, sources, builds)
            if actual != expected:
                raise SystemExit(f"{label}: Rule 5.9 files {sorted(actual)}, expected {sorted(expected)}")
    print("MISRA Rule 5.9: four translation-unit controls passed")


if __name__ == "__main__":
    main()
