#!/usr/bin/env python3
"""Write lib/config/tests/protobuf_vectors.h: a descriptor set that protoc writes, and
messages that Google's protobuf writes, each with the values that it reads from them, for
test_protobuf.c and test_fuzz.c. The file is committed, so the tests need no package; run
this again to add a message.

    python3 -m pip install protobuf grpcio-tools && python3 scripts/check/protobuf_fixtures.py
"""

import math
import os
import tempfile

import codec_fixtures
import google.protobuf
from google.protobuf import descriptor_pb2, descriptor_pool, message_factory
from grpc_tools import protoc

BASE = """
syntax = "proto2";
package t.base;
message Old {
  required string host = 1;
  optional int32 port = 2 [default = 80];
  repeated group Rule = 3 {
    optional string path = 4;
    repeated sint32 codes = 5;
  }
  repeated uint32 loose = 6;
  extensions 100 to 199;
}
"""

MAIN = """
syntax = "proto3";
package t;
import "base.proto";
enum Level { DEBUG = 0; INFO = 1; option allow_alias = true; NOTE = 1; LOST = -2; }
message All {
  double d = 1; float f = 2; int64 i64 = 3; uint64 u64 = 4; int32 i32 = 5;
  fixed64 f64 = 6; fixed32 f32 = 7; bool b = 8; string s = 9; uint32 u32 = 13;
  Level level = 14; sfixed32 sf32 = 15; sfixed64 sf64 = 16; sint32 s32 = 17;
  sint64 s64 = 18; bytes raw = 19; optional int32 maybe = 20;
  oneof choice { string name = 21; int32 number = 22; Inner inner = 23; }
  repeated int32 list = 24; repeated string texts = 25; repeated Inner parts = 26;
  repeated Level levels = 27; repeated double reals = 28;
  map<string, int32> counts = 30; map<int32, string> by_id = 31;
  map<bool, Inner> by_flag = 32; map<sint64, Level> by_num = 33;
  message Inner { int32 n = 1; Inner in = 2; repeated Inner more = 3; }
  Inner one = 40; base.Old old = 41; int32 far = 536870911;
}
"""


def fill_kinds(m):
    m.d, m.f, m.i64, m.u64, m.i32 = -1.5e300, 0.25, -2**63, 2**63 - 1, -2**31
    m.f64, m.f32, m.b, m.s, m.u32 = 2**63 - 1, 2**32 - 1, True, "caf\u00e9 \u2713", 2**32 - 1
    m.level, m.sf32, m.sf64, m.s32, m.s64 = 1, -2**31, -2**63, -2**31, -2**63
    m.maybe, m.far = 0, 2**31 - 1


def fill_lists(m):
    m.list.extend([0, -1, 127, 128, 2**31 - 1])
    m.texts.extend(["", "a", "x" * 200])
    m.levels.extend([0, 1, -2, 77])
    m.reals.extend([1.5, math.inf, -math.inf])
    m.parts.add().n = 1
    m.parts.add()
    m.parts.add().more.add().n = 3


def fill_maps(m):
    m.counts["a"] = 1
    m.counts[""] = 0
    m.by_id[-5] = "minus"
    m.by_id[0] = ""
    m.by_flag[True].n = 7
    m.by_flag[False].SetInParent()
    m.by_num[-2**63] = 1
    m.by_num[9] = 0


def fill_nested(m):
    m.inner.n = 4
    getattr(getattr(m.one, "in"), "in").n = 3
    m.old.host = "h"
    m.old.port = 0
    m.old.rule.add(path="/x", codes=[-1, 1])
    m.old.rule.add()
    m.old.loose.extend([1, 300])


def merged(m):
    """Two messages one after the other are one: each field's last, lists joined."""
    m.i32 = 1
    m.name = "first"
    m.list.append(1)
    m.one.n = 1
    m.old.host = "a"
    first = m.SerializeToString(deterministic=True)
    m.Clear()
    m.i32 = 2
    m.number = 5
    m.list.append(2)
    getattr(m.one, "in").n = 9
    m.old.host = "b"
    return first + m.SerializeToString(deterministic=True)


def text(field, v):
    if field.type == field.TYPE_ENUM:
        names = [x.name for x in field.enum_type.values if x.number == v]
        return names[0] if names else str(v)
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, float):
        return repr(v)
    return str(v)


def lines(m, path):
    """A line for each value, "path=value", and one for a container of nothing."""
    out = []
    for f, v in m.ListFields():
        at = f"{path}{f.name}"
        if f.message_type is not None and f.message_type.GetOptions().map_entry:
            vf = f.message_type.fields_by_name["value"]
            for k in v:
                key = str(k).lower() if isinstance(k, bool) else str(k)
                out += value(vf, v[k], f"{at}/{key}")
        elif f.is_repeated:
            for n, x in enumerate(v):
                out += value(f, x, f"{at}/{n}")
        else:
            out += value(f, v, at)
    return out or [f"{path}{{}}"]


def value(field, v, at):
    if field.message_type is not None:
        return lines(v, f"{at}/")
    return [f"{at}={text(field, v)}"]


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
    out = os.path.join(here, "..", "..", "lib", "config", "tests", "protobuf_vectors.h")
    with tempfile.TemporaryDirectory() as tmp:
        for name, source in (("base.proto", BASE), ("main.proto", MAIN)):
            with open(os.path.join(tmp, name), "w", encoding="utf-8") as f:
                f.write(source)
        path = os.path.join(tmp, "set")
        assert protoc.main(["protoc", f"-I{tmp}", "--include_imports",
                            f"--descriptor_set_out={path}", "main.proto"]) == 0
        with open(path, "rb") as f:
            schema = f.read()
    pool = descriptor_pool.DescriptorPool()
    for f in descriptor_pb2.FileDescriptorSet.FromString(schema).file:
        pool.AddSerializedFile(f.SerializeToString())
    kind = message_factory.GetMessageClass(pool.FindMessageTypeByName("t.All"))
    parts = [table("pv_schema", schema)]
    rows = []
    for fill in (fill_kinds, fill_lists, fill_maps, fill_nested, merged):
        m = kind()
        data = fill(m) or m.SerializeToString(deterministic=True)
        m = kind.FromString(data)
        name = fill.__name__.replace("fill_", "")
        parts.append(table(f"pv_{name}", data))
        body = ",\n".join("    " + quoted(s) for s in lines(m, ""))
        parts.append(f"static const char* const pv_{name}_is[] = {{\n{body},\n    NULL}};\n")
        rows.append(f"    {{pv_{name}, sizeof pv_{name}, pv_{name}_is}}")
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("/*\n * protobuf_vectors.h - written by scripts/check/protobuf_fixtures.py: a "
                "descriptor set\n * that protoc writes, and messages of its t.All with the "
                f"values that protobuf\n * {google.protobuf.__version__} reads. Do not edit.\n"
                " */\n#ifndef PROTOBUF_VECTORS_H\n#define PROTOBUF_VECTORS_H\n\n"
                "#include <stddef.h>\n\n/* clang-format off */\n")
        f.write("\n".join(parts))
        f.write("\ntypedef struct pv_vector {\n    const unsigned char* p;\n    size_t n;\n"
                "    const char* const* is; /* \"path=value\", ending with NULL */\n"
                "} pv_vector;\n\nstatic const pv_vector pv_vectors[] = {\n")
        f.write(",\n".join(rows))
        f.write("};\n/* clang-format on */\n\n#endif\n")
    codec_fixtures.main()


if __name__ == "__main__":
    main()
