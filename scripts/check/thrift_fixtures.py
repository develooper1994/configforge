#!/usr/bin/env python3
"""Write lib/config/tests/thrift_vectors.h, for test_thrift.c and test_fuzz.c.

It has the JSON that the Thrift compiler writes of a schema in two files, and structs that
Apache's library writes in the binary and the compact protocol, each with its values. The
file is committed, so the tests need neither; run this again to add a struct.

    apt-get install thrift-compiler && python3 -m pip install thrift
    python3 scripts/check/thrift_fixtures.py
"""

import importlib
import math
import os
import re
import subprocess
import sys
import tempfile

import codec_fixtures
from thrift.protocol import TBinaryProtocol, TCompactProtocol
from thrift.TSerialization import serialize

BASE = """
/** Of every file: "quotes", \\ and
 * a second line. */
enum Level { DEBUG = 0, WARN = 5, INFO = 1, LOST = -2 }
struct Rule { 2: list<i32> codes, 1: required string path }
"""

MAIN = """
include "base.thrift"
typedef base.Level Lv
typedef map<string, i32> Counts
struct Inner { 1: i32 n, 2: optional list<base.Rule> rules }
union Choice { 1: string name, 2: i32 number, 3: Inner inner }
struct All {
  1: bool b = true, 2: i8 i8, 3: i16 i16, 4: i32 i32, 5: i64 i64, 6: double d,
  7: string s, 8: Lv level, 20: optional i32 far, 9: list<double> reals,
  10: list<string> texts, 11: list<bool> flags, 12: set<i64> ids, 13: Counts counts,
  14: map<i16, Inner> by_id, 15: map<bool, string> by_flag, 16: map<base.Level, i8> by_level,
  17: list<list<i32>> grid, 18: Choice choice, 19: base.Rule rule, 21: optional binary raw,
  300: optional i32 last, 32767: optional i32 most
}
exception Gone { 1: string why }
service Unread { void ping(1: All all) throws (1: Gone gone) }
"""


def kinds(t, base):
    return t.All(b=False, i8=-128, i16=32767, i32=-2**31, i64=-2**63, d=-1.5e300,
                 s="caf\u00e9 \u2713", level=5, far=0, last=2**31 - 1, most=-1), [
        "b=false", "i8=-128", "i16=32767", "i32=-2147483648", "i64=-9223372036854775808",
        "d=-1.5e+300", "s=caf\u00e9 \u2713", "level=WARN", "far=0", "last=2147483647",
        "most=-1"]


def lists(t, base):
    return t.All(b=True, reals=[0.25, math.inf, -math.inf], texts=["", "a" * 200],
                 flags=[True, False], ids={7}, grid=[[], [1, -1], list(range(16))]), [
        "b=true", "reals/0=0.25", "reals/1=inf", "reals/2=-inf", "texts/0=",
        "texts/1=" + "a" * 200, "flags/0=true", "flags/1=false", "ids/0=7", "grid/0/{}",
        "grid/1/0=1", "grid/1/1=-1"] + [f"grid/2/{i}={i}" for i in range(16)]


def maps(t, base):
    return t.All(b=True, counts={"a": 1, "": 0}, reals=[],
                 by_id={-5: t.Inner(n=2), 0: t.Inner()},
                 by_flag={True: "yes", False: "no"}, by_level={-2: 1, 77: 2}), [
        "b=true", "counts/a=1", "counts/=0", "reals/{}", "by_id/-5/n=2", "by_id/0/{}",
        "by_flag/true=yes", "by_flag/false=no", "by_level/LOST=1", "by_level/77=2"]


def nested(t, base):
    rules = [base.Rule(path="/x", codes=[1]), base.Rule(path="")]
    return t.All(b=True, rule=base.Rule(path="/"),
                 choice=t.Choice(inner=t.Inner(n=1, rules=rules))), [
        "b=true", "rule/path=/", "choice/inner/n=1", "choice/inner/rules/0/path=/x",
        "choice/inner/rules/0/codes/0=1", "choice/inner/rules/1/path="]


def quoted(s):
    out = "".join(chr(b) if 32 <= b < 127 and chr(b) not in '"\\' else f"\\{b:03o}"
                  for b in s.encode())
    return f'"{out}"'


def table(name, data):
    rows = [data[i:i + 14] for i in range(0, len(data), 14)]
    body = ",\n".join("    " + ", ".join(f"0x{b:02X}" for b in row) for row in rows)
    return f"static const unsigned char {name}[] = {{\n{body}}};\n"


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.join(here, "..", "..", "lib", "config", "tests", "thrift_vectors.h")
    with tempfile.TemporaryDirectory() as tmp:
        for name, source in (("base.thrift", BASE), ("all.thrift", MAIN)):
            with open(os.path.join(tmp, name), "w", encoding="utf-8") as f:
                f.write(source)
        for how in ("json:merge", "py"):
            subprocess.run(["thrift", "-r", "--gen", how, "all.thrift"], cwd=tmp,
                           check=True)
        with open(os.path.join(tmp, "gen-json", "all.json"), "rb") as f:
            schema = f.read()
        version = subprocess.run(["thrift", "-version"], stdout=subprocess.PIPE, check=True)
        version = re.search(r"[0-9.]+", version.stdout.decode())[0]
        sys.path.insert(0, os.path.join(tmp, "gen-py"))
        t = importlib.import_module("all.ttypes")
        base = importlib.import_module("base.ttypes")
        parts = [table("tv_schema", schema)]
        rows = []
        for fill in (kinds, lists, maps, nested):
            m, values = fill(t, base)
            name = fill.__name__
            for how, factory in (
                    ("binary", TBinaryProtocol.TBinaryProtocolFactory()),
                    ("compact", TCompactProtocol.TCompactProtocolFactory())):
                parts.append(table(f"tv_{name}_{how}", serialize(m, factory)))
            body = ",\n".join("    " + quoted(s) for s in values)
            parts.append(f"static const char* const tv_{name}_is[] = {{\n{body},\n"
                         "    NULL};\n")
            rows.append(f"    {{tv_{name}_binary, sizeof tv_{name}_binary,\n"
                        f"     tv_{name}_compact, sizeof tv_{name}_compact, tv_{name}_is}}")
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("/*\n * thrift_vectors.h - written by scripts/check/thrift_fixtures.py: "
                "the JSON of a\n * schema in two files as the Thrift compiler "
                f"{version} writes it, and structs of its All\n * that Apache's library "
                "writes in the two protocols, with their values. Do not edit.\n"
                " */\n#ifndef THRIFT_VECTORS_H\n#define THRIFT_VECTORS_H\n\n"
                "#include <stddef.h>\n\n/* clang-format off */\n")
        f.write("\n".join(parts))
        f.write("\ntypedef struct tv_vector {\n    const unsigned char* binary;\n"
                "    size_t nbinary;\n    const unsigned char* compact;\n"
                "    size_t ncompact;\n"
                "    const char* const* is; /* \"path=value\", ending with NULL */\n"
                "} tv_vector;\n\nstatic const tv_vector tv_vectors[] = {\n")
        f.write(",\n".join(rows))
        f.write("};\n/* clang-format on */\n\n#endif\n")
    codec_fixtures.main()


if __name__ == "__main__":
    main()
