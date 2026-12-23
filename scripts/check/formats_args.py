#!/usr/bin/env python3
"""The arguments of every call that formats a message, held to its text.

cf_fmt has conversions of its own (%S, a slice, takes two arguments; %I and
%U are 64 bits wide), so no compiler reads its calls as it reads printf's.
This does: every function declared in lib/ and tools/ whose last parameter
before "..." is `const char* fmt` is a formatter, and each call of one with
its text written in place must have the conversions cf_fmt knows
(cf_port.h) and as many arguments as they take.

  scripts/check/formats_args.py [<repository>]

Exit 0, or 1 with each call that does not agree. Without a compiler the
arguments' types are not known: what is checked is how many there are.
"""

import os
import re
import sys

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
    for top in ("lib", "tools"):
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
    for m in re.finditer(r"%(zu|.|$)", text, re.DOTALL):
        c = m.group(1)
        if c not in TAKES:
            return "%" + c
        n += TAKES[c]
    return n


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else "."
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
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
