#!/usr/bin/env python3
"""Write lib/config/tests/capnp_vectors.h, for test_capnp.c and test_fuzz.c.

It has the compiled schema that `capnp` writes of a schema, and messages that it writes of
values in its own text, plain and packed, each with its values. The file is committed, so
the tests need no capnp; run this again to add a message.

    apt-get install capnproto
    python3 scripts/check/capnp_fixtures.py
"""

import os
import re
import subprocess
import tempfile

import codec_fixtures

SCHEMA = """@0xbf5147cbbecf40c1;
enum Level { info @0; warn @1; debug @2; }
struct Point { x @0 :Float32; y @1 :Float32; }
struct Rule { path @0 :Text; codes @1 :List(Int32); }
struct All {
  b @0 :Bool; i8 @1 :Int8; u8 @2 :UInt8; i16 @3 :Int16; u16 @4 :UInt16; i32 @5 :Int32;
  u32 @6 :UInt32; i64 @7 :Int64; u64 @8 :UInt64; f @9 :Float32; d @10 :Float64;
  s @11 :Text; level @12 :Level = warn; port @13 :UInt16 = 8080; on @14 :Bool = true;
  gain @15 :Float64 = 0.5; nothing @16 :Void;
  tls :group { cert @17 :Text; depth @18 :UInt8 = 3; }
  choice :union { none @19 :Void; rule @20 :Rule; where @21 :Point; text @22 :Text = "t";
    many :group { a @23 :Int32; b @24 :Int32; } }
  flags @25 :List(Bool); levels @26 :List(Level); reals @27 :List(Float64);
  texts @28 :List(Text); grid @29 :List(List(Int16)); rules @30 :List(Rule);
  voids @31 :List(Void); raw @32 :Data; any @33 :AnyPointer;
  union { off @34 :Void; every @35 :UInt32; }
}
"""

MORE = """@0xbf5147cbbecf40c3;
struct Node { in @0 :List(Node); yes @1 :Bool; }
struct Old { a @0 :Int32; }
struct Deep { in @0 :Deep; g :group { a @1 :Int32; } }
struct New { a @0 :Int32; b @1 :Text; c @2 :Int64; }
struct Tag { union { a @0 :Int32; b @1 :Int32; } }
struct Tags { union { a @0 :Int32; b @1 :Int32; c @2 :Int32; } }
struct Twin { a @0 :Import.Twin; }
struct Deft { u :union { none @0 :Void; li @1 :List(Int32) = [1, 2]; st @2 :New = (a = 7);
    tx @3 :Text = "t"; no @4 :List(Int32); } after @5 :Text; }
using Import = import "other.capnp";
"""

OTHER = "@0xbf5147cbbecf40c2; struct Twin { a @0 :Int32; }"

# A message: the struct it is, its values as the tool reads them, and as they are read;
# None for one that is refused.
MESSAGES = {
    "kinds": ("All", ('b = true, i8 = -128, u8 = 255, i16 = -32768, u16 = 65535, '
                     'i32 = -2147483648, u32 = 4294967295, i64 = -9223372036854775808, '
                     'u64 = 9223372036854775807, f = 0.25, d = -1.5e300, '
                     's = "caf\u00e9 \u2713", level = debug, port = 0, on = false, gain = 0'), [
        "b=true", "i8=-128", "u8=255", "i16=-32768", "u16=65535", "i32=-2147483648",
        "u32=4294967295", "i64=-9223372036854775808", "u64=9223372036854775807",
        "f=0.25", "d=-1.5e+300", "s=caf\u00e9 \u2713", "level=debug", "port=0", "on=false",
        "gain=0.0"]),
    "defaults": ("All", ('b = false, i8 = 0, s = "", level = warn, port = 8080, on = true, '
                        'tls = (depth = 3), choice = (none = void), off = void'), ["s="]),
    "lists": ("All", ('flags = [true, false, true, true, false, false, false, false, true], '
                     'levels = [info, debug], reals = [0.5], texts = ["", "ab"], '
                     'grid = [[1, -1], [], [2]], voids = [void, void], '
                     'rules = [(path = "/x", codes = [1]), ()]'), [
        "flags/0=true", "flags/1=false", "flags/2=true", "flags/3=true", "flags/4=false",
        "flags/5=false", "flags/6=false", "flags/7=false", "flags/8=true", "levels/0=info",
        "levels/1=debug", "reals/0=0.5", "texts/0=", "texts/1=ab", "grid/0/0=1",
        "grid/0/1=-1", "grid/1/{}", "grid/2/0=2", "rules/0/path=/x", "rules/0/codes/0=1",
        "rules/1/{}", "voids/0=null", "voids/1=null"]),
    "unions": ("All", 'choice = (where = (x = 1.5)), every = 0, tls = (cert = "c")', [
        "tls/cert=c", "choice/where/x=1.5", "every=0"]),
    "groups": ("All", "choice = (many = (b = 7))", ["choice/many/b=7"]),
    "new": ("New", 'a = 7, b = "more", c = 1', ["a=7"]),
    "tags": ("Tags", "c = 5", []),
    "raw": ("All", 'raw = 0x"01"', None),
    "big": ("All", "u64 = 18446744073709551615", None),
}


def quoted(s):
    out = "".join(chr(b) if 32 <= b < 127 and chr(b) not in '"\\' else f"\\{b:03o}"
                  for b in s.encode())
    return f'"{out}"'


def table(name, data):
    rows = [data[i:i + 14] for i in range(0, len(data), 14)]
    body = ",\n".join("    " + ", ".join(f"0x{b:02X}" for b in row) for row in rows)
    return f"static const unsigned char {name}[] = {{\n{body}}};\n"


def capnp(tmp, *args, given=None):
    env = dict(os.environ, PWD=tmp)
    return subprocess.run(["capnp", *args], cwd=tmp, input=given, stdout=subprocess.PIPE,
                          env=env, check=True).stdout


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.join(here, "..", "..", "lib", "config", "tests", "capnp_vectors.h")
    parts = []
    plain = []
    packed = []
    with tempfile.TemporaryDirectory() as tmp:
        for name, text in (("all", SCHEMA), ("more", MORE), ("other", OTHER)):
            with open(os.path.join(tmp, f"{name}.capnp"), "w", encoding="utf-8") as f:
                f.write(text)
        parts.append(table("cv_schema", capnp(tmp, "compile", "-o-", "all.capnp")))
        parts.append(table("cv_more", capnp(tmp, "compile", "-o-", "more.capnp",
                                            "other.capnp")))
        for name, (root, values, said) in MESSAGES.items():
            for form, rows in (("binary", plain), ("packed", packed)):
                data = capnp(tmp, "convert", f"text:{form}",
                             "all.capnp" if root == "All" else "more.capnp", root,
                             given=f"({values})".encode())
                table_name = f"cv_{name}" + ("_packed" if form == "packed" else "")
                read = root == "All" and said is not None
                if form == "packed" and not read:
                    continue
                parts.append(table(table_name, data))
                if read:
                    rows.append(f"    {{{table_name}, sizeof {table_name}, cv_{name}_is}}")
            if not said:
                continue
            body = ",\n".join("    " + quoted(s) for s in said)
            parts.append(f"static const char* const cv_{name}_is[] = {{\n{body},\n"
                         "    NULL};\n")
        version = capnp(tmp, "--version").decode()
        version = re.search(r"[0-9.]+", version)[0]
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("/*\n * capnp_vectors.h - written by scripts/check/capnp_fixtures.py: "
                f"compiled\n * schemas and messages as capnp {version} writes them, with "
                "their values. Do not edit.\n"
                " */\n#ifndef CAPNP_VECTORS_H\n#define CAPNP_VECTORS_H\n\n"
                "#include <stddef.h>\n\n/* clang-format off */\n")
        f.write("\n".join(parts))
        f.write("\ntypedef struct cv_vector {\n    const unsigned char* p;\n"
                "    size_t n;\n"
                "    const char* const* is; /* \"path=value\", ending with NULL */\n"
                "} cv_vector;\n")
        for name, rows in (("cv_vectors", plain), ("cv_packed", packed)):
            f.write(f"\nstatic const cv_vector {name}[] = {{\n")
            f.write(",\n".join(rows))
            f.write("};\n")
        f.write("/* clang-format on */\n\n#endif\n")
    codec_fixtures.main()


if __name__ == "__main__":
    main()
