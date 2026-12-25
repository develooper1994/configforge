#!/usr/bin/env python3
"""Write tests/codec/data/*.bin, for tests/codec/schema.cmake.

A schema and a document of each format that is read by one, as files, and the document
cut in half. They are the bytes of lib/config/tests/<format>_vectors.h, whose
scripts run this one when they have written it; alone it needs none of their compilers.

    python3 scripts/check/codec_fixtures.py
"""

import gzip
import os
import re

TABLES = {
    "protobuf": ("protobuf", "pv_schema", "pv_kinds"),
    "thrift-binary": ("thrift", "tv_schema", "tv_kinds_binary"),
    "thrift-compact": ("thrift", "tv_schema", "tv_kinds_compact"),
    "flatbuffers": ("flatbuffers", "fv_schema", "fv_kinds"),
    "capnp": ("capnp", "cv_schema", "cv_kinds"),
    "capnp-packed": ("capnp", "cv_schema", "cv_kinds_packed"),
}


def table(text, name):
    body = re.search(r"unsigned char " + name + r"\[\] = \{(.*?)\};", text, re.DOTALL)[1]
    return bytes(int(b, 16) for b in re.findall(r"0x([0-9A-F]{2})", body))


def main():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
    data = os.path.join(root, "tests", "codec", "data")
    for kind, (source, schema, doc) in TABLES.items():
        path = os.path.join(root, "lib", "config", "tests", f"{source}_vectors.h")
        with open(path, encoding="utf-8") as f:
            text = f.read()
        doc = table(text, doc)
        files = {f"{source}.schema.bin": table(text, schema), f"{kind}.doc.bin": doc,
                 f"{kind}.cut.bin": doc[:len(doc) // 2]}
        if kind == "protobuf":
            files["protobuf-ext.schema.bin"] = table(text, "pv_ext_schema")
            files["protobuf-ext.doc.bin"] = table(text, "pv_ext")
            files["protobuf.doc.bin.gz"] = gzip.compress(doc, mtime=0)
        for name, content in files.items():
            with open(os.path.join(data, name), "wb") as f:
                f.write(content)


if __name__ == "__main__":
    main()
