#!/usr/bin/env python3
"""The arguments of every call that formats a message, held to its text.

cf_fmt has conversions of its own (%S, a slice, takes two arguments; %I and
%U are 64 bits wide), so no compiler reads its calls as it reads printf's.
This does: every function declared in lib/ and tools/ whose last parameter
before "..." is `const char* fmt` is a formatter, and each call of one with
its text written in place must have the conversions cf_fmt knows
(cf_port.h) and as many arguments as they take.

  scripts/check/formats_args.py [<repository>] [--types <build directory>]

Exit 0, or 1 with each call that does not agree. That is how many arguments
there are. With --types their types are checked too: lib/ and tools/ are
copied with each text written in printf's conversions and each formatter
declared as one (__attribute__((format))), and the compiler of the build's
compile_commands.json reads the copies, one by one, for -Wformat alone.
"""

import argparse
import concurrent.futures
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile

TOKEN = re.compile(
    r"""//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|\w+|\s+|.""", re.DOTALL
)
TAKES = {
    "s": 1,
    "c": 1,
    "d": 1,
    "i": 1,
    "u": 1,
    "zu": 1,
    "ld": 1,
    "li": 1,
    "lu": 1,
    "x": 1,
    "I": 1,
    "U": 1,
    "S": 2,
    "%": 0,
}
# printf's own: not this library's text, and the compiler checks them.
DECLARED = re.compile(
    r"\b(\w+)\s*\(([^()]*?)\bconst\s+char\s*\*\s*fmt\s*,\s*\.\.\.\s*\)"
)


def sources(root):
    for top in ("lib", "doctor", "tools"):
        for base, dirs, names in os.walk(os.path.join(root, top)):
            dirs.sort()
            for name in sorted(names):
                if name.endswith((".c", ".h")):
                    path = os.path.join(base, name)
                    with open(path, encoding="utf-8") as f:
                        yield os.path.relpath(path, root).replace(os.sep, "/"), f.read()


def tokens(text):
    """(token, line) without white space and comments."""
    line = 1
    out = []
    for m in TOKEN.finditer(text):
        t = m.group()
        if not (t.isspace() or t.startswith(("//", "/*"))):
            out.append((t, line))
        line += t.count("\n")
    return out


def arguments(toks, i):
    """The arguments of the call whose '(' is at i, and the index after it."""
    depth = 0
    args = [[]]
    while i < len(toks):
        t = toks[i][0]
        if t in "([{" and len(t) == 1:
            depth += 1
            if depth > 1:
                args[-1].append(t)
        elif t in ")]}" and len(t) == 1:
            depth -= 1
            if depth == 0:
                return ([] if args == [[]] else args), i + 1
            args[-1].append(t)
        elif t == "," and depth == 1:
            args.append([])
        else:
            args[-1].append(t)
        i += 1
    return None, i


def texts(arg):
    """The texts an argument may be: one, or the two of `c ? "a" : "b"`; None
    for one that is not written in place."""
    out = []
    cur = None
    for t in arg:
        if t.startswith('"'):
            cur = (cur or "") + t[1:-1]
        elif cur is not None and re.fullmatch(r"[A-Z_][A-Z0-9_]*", t):
            pass  # a macro's text between two others, which has no '%'
        elif cur is not None:
            out.append(cur)
            cur = None
    if cur is not None:
        out.append(cur)
    return out or None


def taken(text):
    """How many arguments the text takes, or the conversion it may not have."""
    n = 0
    for m in re.finditer(r"%(zu|l[diu]|.|$)", text, re.DOTALL):
        c = m.group(1)
        if c not in TAKES:
            return "%" + c
        n += TAKES[c]
    return n


def printf_text(literal):
    """A literal of a formatter's text in the conversions of printf; a slice is
    its pointer and its size, one after the other."""
    said = {"S": "%s%zu", "I": "%lld", "U": "%llu"}
    return re.sub(
        r"%(zu|l[diu]|.)", lambda m: said.get(m.group(1), m.group()), literal, flags=re.DOTALL
    )


def as_printf(text, where):
    """A source whose formatters are printf's own, line for line; cf_i64 is
    one type under every standard."""
    text = text.replace("typedef int64_t ", "typedef long long ").replace(
        "typedef uint64_t ", "typedef unsigned long long "
    )
    spans = [m for m in TOKEN.finditer(text)]
    code = [
        m
        for m in spans
        if not (m.group().isspace() or m.group().startswith(("//", "/*")))
    ]
    toks = [(m.group(), 0) for m in code]
    edits = []
    named = set()  # texts that are arrays, such as `static const char x[] = "..."`
    for i, (t, _) in enumerate(toks[:-1]):
        if t not in where or toks[i + 1][0] != "(":
            continue
        args, end = arguments(toks, i + 1)
        at = where[t]
        if args is None or len(args) <= at:
            continue
        if args[at][:2] == ["const", "char"]:
            attribute = f"__attribute__((format(printf, {at + 1}, {at + 2}))) "
            edits.append((code[i].start(), code[i].start(), attribute))
            continue
        if len(args[at]) == 1:
            named.add(args[at][0])
        depth = commas = 0
        for m in code[i + 1 : end]:
            c = m.group()
            depth += (c in "([{") - (c in ")]}") if len(c) == 1 else 0
            commas += c == "," and depth == 1
            if commas == at and c.startswith('"'):
                edits.append((m.start(), m.end(), printf_text(c)))
    for i, (t, _) in enumerate(toks):
        if t in named and [c for c, _ in toks[i + 1 : i + 4]] == ["[", "]", "="]:
            for m in code[i + 4 :]:
                if m.group() == ";":
                    break
                if m.group().startswith('"'):
                    edits.append((m.start(), m.end(), printf_text(m.group())))
    # A formatter's argument may be a call of another: each place once.
    for start, end, new in sorted(set(edits), reverse=True):
        text = text[:start] + new + text[end:]
    return text


def commands_of(build, root):
    """(source, command) of each file of lib/ and tools/ the build compiles."""
    with open(os.path.join(build, "compile_commands.json"), encoding="utf-8") as f:
        entries = json.load(f)
    out = {}
    for entry in entries:
        file = os.path.realpath(os.path.join(entry["directory"], entry["file"]))
        path = os.path.relpath(file, root).replace(os.sep, "/")
        if path.endswith(".c") and re.match(r"(lib/\w+/src|tools)/", path):
            words = entry.get("arguments") or shlex.split(entry["command"])
            out.setdefault(path, (path, words, entry["directory"]))
    return [out[path] for path in sorted(out)]


def types(root, build, files, where):
    """The calls the compiler refuses, and how many sources it read."""
    # The build's commands may name the tree through a link.
    names = sorted({os.path.abspath(root), os.path.realpath(root)}, reverse=True)
    root = os.path.realpath(root)
    build = os.path.realpath(build)  # the compiler runs in another directory
    commands = commands_of(build, root)
    if not commands:
        return ["no source of lib/ or tools/ is in compile_commands.json"], 0
    scratch = tempfile.mkdtemp(prefix="formats-", dir=build)
    try:
        for top in ("lib", "doctor", "tools"):
            shutil.copytree(
                os.path.join(root, top),
                os.path.join(scratch, top),
                ignore=shutil.ignore_patterns("tests"),
            )
        for path, _, text in files:
            if os.path.exists(os.path.join(scratch, path)):
                with open(os.path.join(scratch, path), "w", encoding="utf-8") as f:
                    f.write(as_printf(text, where))

        def read(command):
            path, words, directory = command
            line = []
            skip = False
            for word in words:
                if skip or word in ("-o", "-c"):
                    skip = word == "-o"
                elif not word.startswith(("-W", "-pedantic", "-O", "-M", "-f")):
                    for name in names:
                        for top in ("lib", "doctor", "tools"):
                            word = word.replace(f"{name}/{top}/", f"{scratch}/{top}/")
                    line.append(word)
            if f"{scratch}/{path}" not in line:
                return [f"{path}: its command does not name it by {root}"]
            done = subprocess.run(
                [*line, "-fsyntax-only", "-Wformat"],
                cwd=directory,
                capture_output=True,
                text=True,
                check=False,
            )
            said = [
                row.replace(scratch + "/", "")
                for row in done.stderr.splitlines()
                if "error:" in row or "[-Wformat" in row
            ]
            if done.returncode != 0 and not said:
                said = [f"{path}: the compiler gave up: {done.stderr[-400:]}"]
            return said

        with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
            said = [row for rows in pool.map(read, commands) for row in rows]
        return sorted(set(said)), len(commands)
    finally:
        shutil.rmtree(scratch)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("root", nargs="?", default=".")
    parser.add_argument("--types", metavar="<build directory>")
    options = parser.parse_args()
    root = options.root
    files = [(p, tokens(t), t) for p, t in sources(root)]
    where = {}
    for _, _, text in files:
        for m in DECLARED.finditer(text):
            where[m.group(1)] = m.group(2).count(",")
    calls = passed = bad = 0
    for path, toks, _ in files:
        for i, (t, line) in enumerate(toks[:-1]):
            if t not in where or toks[i + 1][0] != "(":
                continue
            args, _ = arguments(toks, i + 1)
            at = where[t]
            if args is None or len(args) <= at or args[at][:2] == ["const", "char"]:
                continue  # its declaration
            found = texts(args[at])
            if found is None:
                passed += 1  # a wrapper's own `fmt`, or a table's text
                continue
            calls += 1
            for text in found:
                want = taken(text)
                have = len(args) - at - 1
                if want != have:
                    bad += 1
                    said = (
                        f"{want} is no conversion of cf_fmt"
                        if isinstance(want, str)
                        else f"the text takes {want} arguments, the call gives {have}"
                    )
                    print(f"VIOLATION: {path}:{line}: {t}: {said}")
    print(
        f"formats_args: {len(where)} formatters, {calls} calls read, "
        f"{passed} with a text of their caller's"
    )
    if calls == 0:
        print("VIOLATION: no call was found; has cf_fmt's parameter another name?")
        bad = 1
    if options.types:
        said, read = types(root, options.types, files, where)
        for row in said:
            print(f"VIOLATION: {row}")
        print(f"formats_args: the types of the arguments in {read} sources read")
        bad += len(said)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
