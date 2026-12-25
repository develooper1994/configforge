#!/usr/bin/env python3
"""Write lib/config/tests/flatbuffers_vectors.h, for test_flatbuffers.c and test_fuzz.c.

It has the binary schema that `flatc` writes of a schema, and buffers that it writes of
JSON, each with its values. The file is committed, so the tests need no flatc; run this
again to add a buffer.

    apt-get install flatbuffers-compiler
    python3 scripts/check/flatbuffers_fixtures.py
"""

import json
import os
import re
import subprocess
import tempfile

import codec_fixtures

SCHEMA = """
namespace app;
enum Level : byte { Debug = -1, Info = 0, Warn = 5 }
enum Big : ulong { One = 1, Top = 18446744073709551615 }
struct Point { x:float; y:float; }
struct Box { a:Point; b:[ubyte:3]; level:Level; far:double; at:[Point:2]; }
table Rule { path:string (required); codes:[int]; }
union Choice { Rule, Where:Point, Text:string }
table All {
  b:bool; i8:byte; u8:ubyte; i16:short; u16:ushort; i32:int; u32:uint; i64:long;
  u64:ulong; f:float; d:double; s:string; level:Level; big:Big = One; maybe:int = null;
  port:int = 8080; box:Box; reals:[double]; texts:[string]; flags:[bool];
  levels:[Level]; points:[Point]; rules:[Rule]; choice:Choice; choices:[Choice];
  raw:[ubyte]; gone:int (deprecated); last:string;
}
table Node { in:[Node]; yes:bool; }
table Old { a:int; }
table New { a:int; b:string; }
table Holder { u:Choice; us:[Choice]; }
struct Blob { b:[ubyte:1000]; }
table Held { blob:Blob; }
table Holds { all:[Held]; }
"""

# A buffer: the table it is, its JSON, and the values that are read of it.
BUFFERS = {
    "kinds": ("All", {
        "b": True, "i8": -128, "u8": 255, "i16": -32768, "u16": 65535, "i32": -2**31,
        "u32": 2**32 - 1, "i64": -2**63, "u64": 2**63 - 1, "f": 0.25, "d": -1.5e300,
        "s": "caf\u00e9 \u2713", "level": "Warn", "big": "Top", "maybe": 0,
        "port": 8080, "last": ""}, [
        "b=true", "i8=-128", "u8=255", "i16=-32768", "u16=65535", "i32=-2147483648",
        "u32=4294967295", "i64=-9223372036854775808", "u64=9223372036854775807",
        "f=0.25", "d=-1.5e+300", "s=caf\u00e9 \u2713", "level=Warn", "big=Top",
        "maybe=0", "last="]),
    "lists": ("All", {
        "reals": [0.5], "texts": ["", "a" * 200], "flags": [True, False],
        "levels": ["Debug", "Info", 77], "points": [], "raw": [0, 255],
        "rules": [{"path": "/x", "codes": [1, -1]}, {"path": ""}]}, [
        "reals/0=0.5", "texts/0=", "texts/1=" + "a" * 200, "flags/0=true",
        "flags/1=false", "levels/0=Debug", "levels/1=Info", "levels/2=77", "points/{}",
        "rules/0/path=/x", "rules/0/codes/0=1", "rules/0/codes/1=-1", "rules/1/path=",
        "raw/0=0", "raw/1=255"]),
    "structs": ("All", {
        "box": {"a": {"x": 1.5, "y": 2.5}, "b": [1, 2, 3], "level": "Warn", "far": 0.5,
                "at": [{"x": 3.5, "y": 4.5}, {"x": 5.5, "y": 6.5}]},
        "points": [{"x": 7.5, "y": 8.5}]}, [
        "box/a/x=1.5", "box/a/y=2.5", "box/b/0=1", "box/b/1=2", "box/b/2=3",
        "box/level=Warn", "box/far=0.5", "box/at/0/x=3.5", "box/at/0/y=4.5", "box/at/1/x=5.5",
        "box/at/1/y=6.5", "points/0/x=7.5", "points/0/y=8.5"]),
    "unions": ("All", {
        "choice_type": "Rule", "choice": {"path": "/"},
        "choices_type": ["Text", "Where", "Rule"],
        "choices": ["t", {"x": 1.5, "y": 2.5}, {"path": "p"}]}, [
        "choice_type=Rule", "choice/path=/", "choices_type/0=Text",
        "choices_type/1=Where", "choices_type/2=Rule", "choices/0=t", "choices/1/x=1.5",
        "choices/1/y=2.5", "choices/2/path=p"]),
    "new": ("New", {"a": 7, "b": "more"}, ["a=7"]),
}


def quoted(s):
    out = "".join(chr(b) if 32 <= b < 127 and chr(b) not in '"\\' else f"\\{b:03o}"
                  for b in s.encode())
    return f'"{out}"'


def table(name, data):
    rows = [data[i:i + 14] for i in range(0, len(data), 14)]
    body = ",\n".join("    " + ", ".join(f"0x{b:02X}" for b in row) for row in rows)
    return f"static const unsigned char {name}[] = {{\n{body}}};\n"


def flatc(tmp, root, *args):
    with open(os.path.join(tmp, "all.fbs"), "w", encoding="utf-8") as f:
        f.write(f'{SCHEMA}root_type {root};\nfile_identifier "CFFB";\n')
    subprocess.run(["flatc", "--binary", *args], cwd=tmp, check=True)


def read(tmp, name):
    with open(os.path.join(tmp, name), "rb") as f:
        return f.read()


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.join(here, "..", "..", "lib", "config", "tests",
                       "flatbuffers_vectors.h")
    parts = []
    rows = []
    with tempfile.TemporaryDirectory() as tmp:
        flatc(tmp, "All", "--schema", "all.fbs")
        parts.append(table("fv_schema", read(tmp, "all.bfbs")))
        for name, (root, values, said) in BUFFERS.items():
            with open(os.path.join(tmp, "one.json"), "w", encoding="utf-8") as f:
                json.dump(values, f)
            flatc(tmp, root, "all.fbs", "one.json")
            parts.append(table(f"fv_{name}", read(tmp, "one.bin")))
            body = ",\n".join("    " + quoted(s) for s in said)
            parts.append(f"static const char* const fv_{name}_is[] = {{\n{body},\n"
                         "    NULL};\n")
            if root == "All":
                rows.append(f"    {{fv_{name}, sizeof fv_{name}, fv_{name}_is}}")
        version = subprocess.run(["flatc", "--version"], stdout=subprocess.PIPE, check=True)
        version = re.search(r"[0-9.]+", version.stdout.decode())[0]
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("/*\n * flatbuffers_vectors.h - written by "
                "scripts/check/flatbuffers_fixtures.py: a binary\n * schema and buffers "
                f"as flatc {version} writes them, with their values. Do not edit.\n"
                " */\n#ifndef FLATBUFFERS_VECTORS_H\n#define FLATBUFFERS_VECTORS_H\n\n"
                "#include <stddef.h>\n\n/* clang-format off */\n")
        f.write("\n".join(parts))
        f.write("\ntypedef struct fv_vector {\n    const unsigned char* p;\n"
                "    size_t n;\n"
                "    const char* const* is; /* \"path=value\", ending with NULL */\n"
                "} fv_vector;\n\nstatic const fv_vector fv_vectors[] = {\n")
        f.write(",\n".join(rows))
        f.write("};\n/* clang-format on */\n\n#endif\n")
    codec_fixtures.main()


if __name__ == "__main__":
    main()
