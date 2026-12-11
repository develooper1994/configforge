#!/usr/bin/env python3
"""Converts a JSON document to libconfig's syntax (L-15b), so that the
comparison can give libconfig the `mixed` document it reads in its own text.

    json_to_libconfig.py <in.json> <out.cfg>

An object becomes a group (`name = {...};`, the root's members lines of their
own), an array a list `( ... )`, a string is written with libconfig's escapes
(a quote, a backslash, \\n \\r \\t \\f, any other control byte as \\xHH), an
integer outside 32 bits gets the `L` suffix, a real always has a point. A
`null` has no libconfig type: it is dropped, with its key, and counted in the
file's first comment (`# dropped nulls: N`). A key that is not a libconfig
name, `[A-Za-z*][-A-Za-z0-9_*]*`, stops the conversion: exit 1, the key named
on stderr and no output written.

Python 3 standard library only.
"""

import json
import re
import sys

NAME = re.compile(r"[A-Za-z*][-A-Za-z0-9_*]*\Z")
ESCAPES = {'"': '\\"', "\\": "\\\\", "\n": "\\n", "\r": "\\r", "\t": "\\t", "\f": "\\f"}


class BadKey(Exception):
    """A key (or a root) libconfig cannot say."""


def string(s):
    out = []
    for ch in s:
        e = ESCAPES.get(ch)
        if e is not None:
            out.append(e)
        elif ord(ch) < 0x20 or ord(ch) == 0x7F:
            out.append("\\x%02x" % ord(ch))
        else:
            out.append(ch)
    return '"' + "".join(out) + '"'


def real(x):
    r = repr(x)
    if "." not in r:
        if "e" in r:
            m, e = r.split("e")
            r = m + ".0e" + e
        else:
            r += ".0"
    return r


class Converter:
    def __init__(self):
        self.dropped = 0

    def value(self, v, out):
        if isinstance(v, bool):
            out.append("true" if v else "false")
        elif isinstance(v, int):
            out.append(str(v) if -2**31 <= v < 2**31 else "%dL" % v)
        elif isinstance(v, float):
            out.append(real(v))
        elif isinstance(v, str):
            out.append(string(v))
        elif isinstance(v, dict):
            out.append("{")
            self.members(v, out)
            out.append("}")
        elif isinstance(v, list):
            out.append("(")
            first = True
            for e in v:
                if e is None:
                    self.dropped += 1
                    continue
                if not first:
                    out.append(", ")
                first = False
                self.value(e, out)
            out.append(")")
        else:
            raise BadKey("unsupported value %r" % (v,))

    def members(self, d, out, newline=False):
        for k, v in d.items():
            if not NAME.match(k):
                raise BadKey("key %r is not a libconfig name" % k)
            if v is None:
                self.dropped += 1
                continue
            out.append(k + " = ")
            self.value(v, out)
            out.append(";\n" if newline else ";")


def convert(doc):
    """(text, dropped nulls) of a JSON object read by json.load."""
    if not isinstance(doc, dict):
        raise BadKey("the root is not an object")
    c = Converter()
    body = []
    c.members(doc, body, newline=True)
    return "# dropped nulls: %d\n%s" % (c.dropped, "".join(body)), c.dropped


def main(argv):
    if len(argv) != 2:
        sys.stderr.write("usage: json_to_libconfig.py <in.json> <out.cfg>\n")
        return 2
    with open(argv[0], encoding="utf-8") as f:
        doc = json.load(f)
    try:
        text, _ = convert(doc)
    except BadKey as e:
        sys.stderr.write("json_to_libconfig: %s: %s\n" % (argv[0], e))
        return 1
    with open(argv[1], "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
