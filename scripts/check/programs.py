#!/usr/bin/env python3
"""The programs under tools/ use the public interface and nothing else (D-345).

    python3 scripts/check/programs.py [<root>]
    python3 scripts/check/programs.py --self-test

Refused, with the file and the line: CF_INTERNAL_API, a header *_internal.h, a path
into lib/ or doctor/, and a cfi_ name. Exempt is what stands under
CF_CODEC_VALIDATION_ONLY_EXPERIMENT, a static pilot that no build turns on.
"""

import pathlib
import re
import sys
import tempfile

EXPERIMENT = "CF_CODEC_VALIDATION_ONLY_EXPERIMENT"
FAULTS = [
    (re.compile(r"CF_INTERNAL_API\b"), "the internal tier"),
    (re.compile(r"#\s*include\s*[\"<][^\">]*_internal\.h"), "a private header"),
    (re.compile(r"\.\./(lib|doctor)/"), "a path into the library's sources"),
    (re.compile(r"\bcfi_\w+"), "an internal name"),
]
OPENS = re.compile(r"^\s*(#\s*if|if\s*\()")
CLOSES = re.compile(r"^\s*(#\s*endif|endif\s*\()")


def faults_of(path):
    depth = 0  # of the experiment's block, 0 outside
    for number, line in enumerate(
        path.read_text(encoding="utf-8").splitlines(), start=1
    ):
        if depth:
            depth += bool(OPENS.match(line)) - bool(CLOSES.match(line))
            continue
        if OPENS.match(line) and EXPERIMENT in line:
            depth = 1
            continue
        for pattern, what in FAULTS:
            found = pattern.search(line)
            if found:
                yield number, what, found.group(0)


def check(root):
    tools = pathlib.Path(root) / "tools"
    files = [
        p
        for p in sorted(tools.rglob("*"))
        if p.suffix in (".c", ".h", ".cmake") or p.name == "CMakeLists.txt"
    ]
    if not files:
        print(f"programs: nothing under {tools}")
        return 1
    bad = 0
    for path in files:
        for number, what, text in faults_of(path):
            print(f"{path.relative_to(root).as_posix()}:{number}: {what}: {text}")
            bad += 1
    print(f"programs: {len(files)} files, {bad} fault(s)")
    return 1 if bad else 0


def self_test():
    cases = [
        ("a.c", "add_definitions(-DCF_INTERNAL_API=1)\n", 1),
        ("a.c", '#include "configforge/word_internal.h"\n', 1),
        ("CMakeLists.txt", "set(x ${D}/../../lib/compress)\n", 1),
        ("a.h", "cfi_sha256 s;\n", 1),
        ("a.c", "int is_table = 1; /* csv_internal.h */\n", 0),
        ("a.c", f"#ifdef {EXPERIMENT}\n#if A\n#endif\ncfi_x();\n#endif\n", 0),
        ("a.c", f"#ifdef {EXPERIMENT}\n#if A\n#endif\n#endif\ncfi_x();\n", 1),
        ("apart.cmake", f"if({EXPERIMENT})\n  cfi_x\nendif()\n", 0),
    ]
    for name, text, expected in cases:
        with tempfile.TemporaryDirectory() as root:
            tools = pathlib.Path(root) / "tools"
            tools.mkdir()
            (tools / name).write_text(text, encoding="utf-8")
            if check(root) != expected:
                print(f"programs: self-test: {name}: {text!r}")
                return 1
    print("programs: the self-test passed")
    return 0


def main(argv):
    if argv[1:] == ["--self-test"]:
        return self_test()
    return check(pathlib.Path(argv[1] if len(argv) > 1 else "."))


if __name__ == "__main__":
    sys.exit(main(sys.argv))
