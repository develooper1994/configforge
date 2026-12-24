#!/usr/bin/env python3
"""Write tests/conformance/avro_values.json: Avro container files that fastavro (MIT)
writes, as hex, each with the values that fastavro reads back from it. The file is
committed, so conformance.py needs no package; run this again to add a document.

    python3 -m pip install fastavro && python3 scripts/check/avro_fixtures.py
"""

import io
import json
import os

import fastavro

SYNC = b"ConfigForge-test"


def record(name, *fields, **more):
    return {"type": "record", "name": name, **more,
            "fields": [{"name": n, "type": t} for n, t in fields]}


NODE = record("Node", ("name", "string"), ("next", ["null", "Node"]))
TLS = record("Tls", ("on", "boolean"), ("cert", ["null", "string"]))
LEVEL = {"type": "enum", "name": "Level", "symbols": ["debug", "info", "warn"]}

DOCUMENTS = (
    # every kind that a configuration has a type for
    (record("Kinds", ("n", "null"), ("b", "boolean"), ("i", "int"), ("l", "long"),
            ("f", "float"), ("d", "double"), ("s", "string"), ("e", LEVEL),
            ("a", {"type": "array", "items": "int"}),
            ("m", {"type": "map", "values": "long"})),
     {"n": None, "b": True, "i": -2147483648, "l": 9223372036854775807, "f": 0.25,
      "d": -1.0e300, "s": "caf\u00e9 \u2713", "e": "info", "a": [0, -1, 64, 8192],
      "m": {"one": 1, "minus": -9223372036854775808}}),
    # a list of records, one of them named again
    (record("Service", ("name", "string"), ("tls", TLS),
            ("peers", {"type": "array", "items": record("Peer", ("host", "string"),
                                                         ("tls", "Tls"))})),
     {"name": "edge", "tls": {"on": True, "cert": "/etc/c.pem"},
      "peers": [{"host": "a", "tls": {"on": False, "cert": None}},
                {"host": "b", "tls": {"on": True, "cert": ""}}]}),
    # a union of null and a type, both ways
    (record("Maybe", ("a", ["null", "string"]), ("b", ["null", "string"]),
            ("c", ["int", "null"]), ("d", ["null", "boolean", "long", "string"])),
     {"a": None, "b": "x", "c": 5, "d": 1099511627776}),
    # a record in itself
    (NODE, {"name": "1", "next": {"name": "2", "next": {"name": "3", "next": None}}}),
    # maps of maps and of arrays, and empty ones
    (record("Maps", ("m", {"type": "map", "values": {"type": "map", "values": "string"}}),
            ("a", {"type": "map", "values": {"type": "array", "items": "double"}}),
            ("none", {"type": "map", "values": "int"}),
            ("nothing", {"type": "array", "items": "string"})),
     {"m": {"x": {"y": "z", "w": ""}, "e": {}}, "a": {"r": [0.5, 1.5], "s": []},
      "none": {}, "nothing": []}),
    # namespaces, and the enum of one used in another
    (record("App", ("level", {**LEVEL, "namespace": "log"}), ("also", "log.Level"),
            ("part", record("Part", ("own", {**LEVEL, "name": "Level"}), ("again", "Level"),
                            namespace="other")), namespace="com.example"),
     {"level": "warn", "also": "debug", "part": {"own": "info", "again": "warn"}}),
    # logical types, which are what is under them, and what no reader needs
    (record("Logical", ("at", {"type": "long", "logicalType": "x-millis"}),
            ("day", {"type": "int", "logicalType": "x-day"}), doc="a \"quoted\" \u00e9",
            aliases=["Old"]),
     {"at": 1700000000000, "day": 19675}),
    # texts on both sides of a length that one byte says
    (record("Long", ("t", {"type": "array", "items": "string"})),
     {"t": ["x" * n for n in (1, 62, 63, 64, 65, 300)]}),
)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.join(here, "..", "..", "tests", "conformance", "avro_values.json")
    documents = []
    for schema, value in DOCUMENTS:
        data = io.BytesIO()
        fastavro.writer(data, schema, [value], sync_marker=SYNC)
        data.seek(0)
        read = list(fastavro.reader(data))
        assert len(read) == 1
        documents.append({"hex": data.getvalue().hex(), "values": read[0]})
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(f'{{"reader": "fastavro {fastavro.__version__}, '
                'through scripts/check/avro_fixtures.py",\n "documents": [\n')
        f.write(",\n".join("  " + json.dumps(d) for d in documents))
        f.write("\n ]}\n")


if __name__ == "__main__":
    main()
