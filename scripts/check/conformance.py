"""How closely the library's readers follow each format's own standard,
measured with the standard's own test suite rather than claimed.

    python3 scripts/check/conformance.py <conform> <suites-dir> [--floor F] [--list]
                                   [--yaml-name NAME] [--feed N]
                                   [--codec <library> <symbol> <format>]
    python3 scripts/check/conformance.py --properties-java <conform> <floor> <java>
    python3 scripts/check/conformance.py --self <conform> <repository>

With --codec, a codec from a shared library is scored instead of this
library's reader, on <format>'s suite alone and against its floors: a
format of one's own measured as the built-in ones are (D-68).

With --feed, each document is read as a stream, N bytes at a time, and is
held to the same floors; a format whose reader has no stream of its own
scores nothing (D-173).

<conform> is the program tests/conformance/conform.c builds into;
<suites-dir> holds the suites, each at the commit recorded in
docs/Conformance.md:

    JSONTestSuite    github.com/nst/JSONTestSuite         (RFC 8259)
    toml-test        github.com/toml-lang/toml-test       (TOML 1.1.0)
    yaml-test-suite  github.com/yaml/yaml-test-suite      (YAML 1.2)
    json5-tests      github.com/json5/json5-tests         (JSON5 1.0.0)
    cbor-test-vectors github.com/cbor/test-vectors        (RFC 8949 Appendix A)
    msgpack-test-suite github.com/kawanet/msgpack-test-suite (MessagePack)
    specifications   github.com/mongodb/specifications    (BSON, its bson-corpus)

For each: how many documents the standard calls valid were accepted,
and how many it calls invalid were refused; with --list, the ones that
went the other way by name. With --floor, the exit status is 1 when a
score falls below the floor file's (tests/conformance/floor.txt). A
suite's documents are data: they are read by the reader under test and
never run.
"""

import ast
import datetime
import json
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile

# conform's arguments after the document: ["--codec", library, symbol]
# when a codec from a shared library is scored (--codec, D-68).
EXTRA = []


def run(conform, fmt, path):
    """The exit status, and what conform printed."""
    try:
        p = subprocess.run([conform, fmt, path] + EXTRA, check=False, capture_output=True, timeout=20)
    except subprocess.TimeoutExpired:
        return 3, ""  # a hang is a failure of its own
    return p.returncode, p.stdout.decode("utf-8", "replace")


# What a configuration has no place for, which the YAML reader refuses by
# name though the document is YAML (D-39, D-63): counted apart, so the
# grammar's score is the grammar's. JSON's lone values are measured
# wrapped instead (conform.c), and TOML has none.
MODEL = (
    "a configuration is a mapping at the top",
    "a second document",
    "a key has to be a scalar",
    "an empty key",
    "not one this library resolves",
    # CBOR's items a configuration has no place for (D-91): a byte string,
    # undefined, a simple value, an integer past 64 bits, a key that is no
    # text, and a tag the reader does not read.
    "which a configuration does not hold",
    "which this reader does not read",
    # MessagePack's (D-141): bin 8/16/32; its extension types and a uint 64
    # past the signed range say "which a configuration does not hold".
    "which a configuration has no type for",
    # Dates that are none of RFC 3339's (D-326).
    "a timestamp of a year or a month alone, which is no date",
    "a date outside the years 0 to 9999",
    # HCL's (D-144): code, templates, and a block that would be a list.
    "which a configuration reads as its value and not as code",
    "a template, which needs evaluating",
    "a block defined twice",
    # HOCON's (D-145): what takes its value from elsewhere.
    "a substitution, which takes its value from elsewhere",
    "an include, which a document that is read alone cannot follow",
    "an append, which needs the value that its key had",
    # KDL's (D-146): what a node has beside a value or a table, and numbers past those a
    # configuration holds.
    "a node with arguments and properties or children",
    "a type annotation, which a configuration has no place for",
    "a property and a child of one name",
    "an integer past 64 bits signed, which a configuration does not hold",
    "a real out of a double's range",
)


def report(name, fmt, conform, valid, invalid, out, accepted=None):
    good, model = [], []
    for f in valid:
        rc, text = run(conform, fmt, f)
        if rc == 0:
            good.append(f)
        elif rc == 1 and any(m in text for m in MODEL):
            model.append(f)
    bad = [f for f in invalid if run(conform, fmt, f)[0] == 1]
    if accepted is not None:
        accepted[name] = (fmt, good)
    wrong_valid = sorted(set(valid) - set(good) - set(model))
    wrong_invalid = sorted(set(invalid) - set(bad))
    out.append((name, len(good), len(valid) - len(model), len(bad), len(invalid),
                wrong_valid, wrong_invalid, len(model)))


def detected(conform, path):
    """The format conform's content detection (D-73) says a file is, from
    its bytes alone - no name, so as if renamed without an extension - or
    None when it chooses none."""
    try:
        p = subprocess.run([conform, "--detect", path], check=False, capture_output=True, timeout=20)
    except subprocess.TimeoutExpired:
        return None
    return p.stdout.decode("utf-8", "replace").strip() if p.returncode == 0 else None


def detect_score(conform, fmt, good):
    """(detected as its own format, tried, the ones that were not): of the
    valid documents the reader accepts, how many content detection says are
    `fmt`'s."""
    missed = [f for f in good if detected(conform, f) != fmt]
    return len(good) - len(missed), len(good), missed


ESCAPES = {"\\": "\\", "t": "\t", "n": "\n", "r": "\r", "0": "\0"}


def unescape(s):
    """conform's escaping undone: \\\\, \\t, \\n, \\r and \\0."""
    out, i = [], 0
    while i < len(s):
        if s[i] == "\\" and i + 1 < len(s) and s[i + 1] in ESCAPES:
            out.append(ESCAPES[s[i + 1]])
            i += 2
        else:
            out.append(s[i])
            i += 1
    return "".join(out)


def keys_of(conform, fmt, path, *, strict_status=False):
    """What the reader made of a document, as {flat key: (type, text)};
    None when it refused it."""
    p = subprocess.run([conform, fmt, path, "--keys"] + EXTRA, check=False, capture_output=True,
                       timeout=20)
    if p.returncode != 0:
        if strict_status and p.returncode != 1:
            raise RuntimeError(f'{fmt}: reader failed (exit {p.returncode})')
        return None
    got = {}
    # Split on the line feed alone: an escaped value holds none, and a
    # carriage return in one is data.
    for line in p.stdout.decode("utf-8", "replace").split("\n"):
        parts = line.split("\t", 2)
        if len(parts) == 3:
            got[unescape(parts[0])] = (parts[1], unescape(parts[2]))
    return got


def join(prefix, name):
    """A flat key as conform builds one: segments joined by dots, the
    first without one - so an empty name still makes its own segment."""
    return name if prefix is None else f"{prefix}.{name}"


# toml-test's expected values: {"type": ..., "value": ...} at each leaf.
# Dates and times, and inf and nan, are read here as their text (D-62),
# so they are compared as text, normalised the way toml-test writes them.
TOML_TYPES = {"string": "text", "integer": "int", "float": "real", "bool": "bool"}


def toml_expected(doc, prefix, out):
    if isinstance(doc, dict) and set(doc) == {"type", "value"} and \
            isinstance(doc["type"], str):
        t, v = doc["type"], doc["value"]
        if t.startswith(("date", "time")):
            out[prefix] = ("datetime", v)
        elif t == "float" and v.lstrip("+-") in ("inf", "nan"):
            out[prefix] = ("nonfinite", v.lstrip("+") if "inf" in v else "nan")
        else:
            out[prefix] = (TOML_TYPES.get(t, t), v)
    elif isinstance(doc, dict):
        for k, v in doc.items():
            toml_expected(v, join(prefix, k), out)
    elif isinstance(doc, list):
        for i, v in enumerate(doc):
            toml_expected(v, join(prefix, str(i)), out)
        out[f"{prefix}.count"] = ("int", str(len(doc)))


def millis(t):
    """A date-time's fraction of a second with its trailing zeros gone."""
    import re
    return re.sub(r"\.(\d*?)0*(?=[^\d]|$)", lambda m: "." + m.group(1) if m.group(1) else "", t)


def toml_same(want, got):
    wtype, wtext = want
    gtype, gtext = got
    if wtype == "datetime":
        # toml-test writes the delimiter as T and the zone as Z.
        g = gtext.replace("t", "T").replace("z", "Z")
        if len(g) > 10 and g[10] == " ":
            g = g[:10] + "T" + g[11:]
        # TOML 1.1 lets the seconds go; toml-test writes them as :00.
        import re
        g = re.sub(r"(^|T)(\d\d:\d\d)(?=$|[Z+-])",
                   lambda m: m.group(1) + m.group(2) + ":00", g)
        # and fractions of a second to milliseconds: .6 as .600.
        return gtype == "untyped" and millis(g) == millis(wtext)
    if wtype == "nonfinite":
        g = gtext.lstrip("+")
        return gtype == "untyped" and (g == wtext or (wtext == "nan" and g == "-nan"))
    if wtype == "real":
        try:
            return gtype == "real" and float(gtext) == float(wtext)
        except ValueError:
            return False
    if wtype == "int":
        return gtype == "int" and int(gtext) == int(wtext)
    return wtype == gtype and wtext == gtext


def toml_values(conform, valid, wrong_out):
    """How many valid documents were read to exactly toml-test's values."""
    import json
    good = 0
    for path in valid:
        expected = os.path.splitext(path)[0] + ".json"
        got = keys_of(conform, "toml", path)
        if got is None or not os.path.isfile(expected):
            wrong_out.append(path)
            continue
        with open(expected, encoding="utf-8") as f:
            want = {}
            toml_expected(json.load(f), None, want)
        if set(want) == set(got) and all(toml_same(want[k], got[k]) for k in want):
            good += 1
        else:
            wrong_out.append(path)
    return good


def json_values(conform, valid, wrong_out):
    """How many valid JSON documents were read to the values Python's json
    reads, the non-object root measured as {"v": ...} as conform reads it."""
    import json
    good = 0
    for path in valid:
        got = keys_of(conform, "json", path)
        unread = False  # a lone null is a document, so None cannot say this
        try:
            with open(path, encoding="utf-8") as f:
                doc = json.load(f)
        except (ValueError, UnicodeDecodeError):
            unread = True
        if got is None or unread:
            wrong_out.append(path)
            continue
        want = {}
        flat(doc if isinstance(doc, dict) else {"v": doc}, None, want)
        if set(want) == set(got) and all(same(want[k], got[k]) for k in want):
            good += 1
        else:
            wrong_out.append(path)
    return good


# The built-in parser's values that differ from the suite's in.json on
# purpose, by the case's directory under the data branch, with the reason.
# Compared apart: one that agrees again fails the run, as INI_CASES' do.
YAML_DESIGNED = {
    "L24T/01": (
        ("a literal block scalar's last line at the end of input with no "
        "line break keeps no final line feed: clip's b-chomped-last is "
        "b-as-line-feed or <end-of-input>, which adds nothing (YAML 1.2.2 "
        "8.1.1.2; K-8.1 decided (A), 2026-11-27; #50); the suite adds one"),
        {"foo": ("text", "x\n ")},
    ),
}


def yaml_case(path):
    """The case's directory under the data branch: `L24T/01` or `229Q`."""
    parts = os.path.normpath(os.path.dirname(path)).split(os.sep)
    if len(parts) >= 2 and re.fullmatch(r"\d\d", parts[-1]):
        return parts[-2] + "/" + parts[-1]
    return parts[-1]


def yaml_values(conform, valid, wrong_out, designed=None, design_out=None):
    """Of the valid YAML documents read whose in.json the suite gives, how
    many were read to its values: (good, compared). A plain scalar is
    untyped here and compared as the text of the suite's value. A case in
    `designed` is left out of both counts and goes to `design_out` as
    (case, why, outcome)."""
    import json
    good = compared = 0
    designed = designed or {}
    if design_out is None:
        design_out = []
    for path in valid:
        expected = os.path.join(os.path.dirname(path), "in.json")
        if not os.path.isfile(expected):
            continue
        case = yaml_case(path)
        got = keys_of(conform, "yaml", path)
        if got is None:
            if case in designed:
                design_out.append((case, designed[case][0], "unexpected"))
            continue  # refused: counted by report()
        try:
            with open(expected, encoding="utf-8") as f:
                doc = json.load(f)
        except ValueError:
            continue  # several documents: a model refusal
        if not isinstance(doc, dict):
            continue
        want = {}
        flat(doc, None, want)
        agree = set(want) == set(got) and all(same(want[k], got[k]) for k in want)
        if case in designed:
            reason, documented = designed[case]
            outcome = "unexpected"
            if agree:
                outcome = "agrees"
            elif documented == got:
                outcome = "documented"
            design_out.append((case, reason, outcome))
            continue
        compared += 1
        if agree:
            good += 1
        else:
            wrong_out.append(path)
    return good, compared


def json5_values(conform, valid, wrong_out):
    """How many valid JSON5 documents were read to the values the json5
    package reads, the root measured as {"v": ...} as conform reads it;
    (good, compared), compared 0 where the package is not installed."""
    try:
        import json5
    except ImportError:
        return 0, 0
    good = 0
    for path in valid:
        got = keys_of(conform, "json5", path)
        try:
            with open(path, encoding="utf-8") as f:
                doc = json5.load(f)
        except (ValueError, UnicodeDecodeError):
            wrong_out.append(path)
            continue
        if got is None:
            wrong_out.append(path)
            continue
        want = {}
        flat({"v": doc}, None, want)
        if set(want) == set(got) and all(same(want[k], got[k]) for k in want):
            good += 1
        else:
            wrong_out.append(path)
    return good, len(valid)


def json5_suite(root):
    """json5-tests: .json and .json5 files are valid JSON5; .js files are
    valid ECMAScript and not JSON5, and .txt files neither."""
    base = os.path.join(root, "json5-tests")
    valid, invalid = [], []
    if not os.path.isdir(base):
        return valid, invalid
    for top, dirs, files in os.walk(base):
        dirs.sort()
        if ".git" in dirs:
            dirs.remove(".git")
        for f in sorted(files):
            ext = os.path.splitext(f)[1]
            if ext in (".json", ".json5"):
                valid.append(os.path.join(top, f))
            elif ext in (".js", ".txt"):
                invalid.append(os.path.join(top, f))
    return valid, invalid


def json_suite(root):
    d = os.path.join(root, "JSONTestSuite", "test_parsing")
    files = sorted(os.listdir(d))
    valid = [os.path.join(d, f) for f in files if f.startswith("y_")]
    invalid = [os.path.join(d, f) for f in files if f.startswith("n_")]
    return valid, invalid


def toml_suite(root):
    base = os.path.join(root, "toml-test", "tests")
    listing = os.path.join(base, "files-toml-1.1.0")  # the latest, a superset of 1.0
    valid, invalid = [], []
    with open(listing, encoding="utf-8") as f:
        for line in f:
            rel = line.strip()
            if not rel.endswith(".toml"):
                continue
            (valid if rel.startswith("valid/") else invalid).append(os.path.join(base, rel))
    return valid, invalid


def yaml_suite(root):
    """The suite's data branch, the cases as files: a directory a case
    (or one a sub-case) holding in.yaml, and `error` where it is invalid."""
    data = os.path.join(root, "yaml-test-suite-data")
    valid, invalid = [], []
    if not os.path.isdir(data):
        return valid, invalid
    for top, dirs, files in os.walk(data):
        dirs.sort()
        if ".git" in dirs:
            dirs.remove(".git")
        if "in.yaml" in files:
            doc = os.path.join(top, "in.yaml")
            (invalid if "error" in files else valid).append(doc)
    return valid, invalid


# RFC 8949 Appendix F.1's malformed items, as (group, hex): the group is
# F.1's heading for it. Hex strings are facts, not the RFC's text. The
# valid vectors are fetched (cbor-test-vectors); these are in the RFC only.
INVALID_CBOR = tuple(
    (group, h)
    for group, items in (
        ("end of input in a head",
         ("18 19 1a 1b 1901 1a0102 1b01020304050607 38 58 78 98 9a01ff00 b8 d8 f8 "
         "f900 fa0000 fb000000")),
        ("definite-length strings with short data",
         ("41 61 5affffffff00 5bffffffffffffffff010203 7affffffff00 "
         "7b7fffffffffffffff010203")),
        ("definite-length maps and arrays not closed with enough items",
         "81 818181818181818181 8200 a1 a20102 a100 a2000000"),
        ("tag number not followed by tag content", "c0"),
        ("indefinite-length strings not closed by a break", "5f4100 7f6100"),
        ("indefinite-length maps and arrays not closed by a break",
         "9f 9f0102 bf bf01020102 819f 9f8000 9f9f9f9f9fffffffff 9f819f819f9fffffff"),
        ("reserved additional information values",
         "1c 1d 1e 3c 3d 3e 5c 5d 5e 7c 7d 7e 9c 9d 9e bc bd be dc dd de fc fd fe"),
        ("reserved two-byte encodings of simple values", "f800 f801 f818 f81f"),
        ("indefinite-length string chunks not of the correct type",
         "5f00ff 5f21ff 5f6100ff 5f80ff 5fa0ff 5fc000ff 5fe0ff 7f4100ff"),
        ("indefinite-length string chunks not definite length",
         "5f5f4100ffff 7f7f6100ffff"),
        ("a break on its own", "ff"),
        ("a break in a definite-length array, map or tag",
         "81ff 8200ff a1ff a1ff00 a100ff a20000ff 9f81ff 9f829f819f9fffffffff"),
        ("a break in a map's value position", "bf00ff bf000000ff"),
        ("major type 0, 1 or 6 with additional information 31", "1f 3f df"),
    )
    for h in items.split()
)


def cbor_suite(root, tmp):
    """cbor-test-vectors' Appendix A as files of bytes, and F.1's malformed
    items likewise, in `tmp`: (valid, invalid, {path: vector})."""
    import base64
    import json
    valid, invalid, vectors = [], [], {}
    path = os.path.join(root, "cbor-test-vectors", "appendix_a.json")
    if not os.path.isfile(path):
        return valid, invalid, vectors
    malformed = {h for _group, h in INVALID_CBOR}
    with open(path, encoding="utf-8") as f:
        for n, v in enumerate(json.load(f)):
            # The repository follows RFC 7049's Appendix A, which lists
            # simple(24), f818; RFC 8949 calls that encoding malformed
            # (F.1), and the later RFC wins: the item is scored there.
            if v["hex"].lower() in malformed:
                continue
            p = os.path.join(tmp, f"a{n:03d}.cbor")
            with open(p, "wb") as out:
                out.write(base64.b64decode(v["cbor"]))
            valid.append(p)
            vectors[p] = v
    for n, (_group, h) in enumerate(INVALID_CBOR):
        p = os.path.join(tmp, f"f{n:03d}.cbor")
        with open(p, "wb") as out:
            out.write(bytes.fromhex(h))
        invalid.append(p)
    return valid, invalid, vectors


def cbor_values(conform, valid, vectors, wrong_out):
    """Of the vectors with a `decoded` value that were read, how many were
    read to it: (good, compared). A vector with only a diagnostic notation
    has no JSON form to compare with."""
    good = compared = 0
    for path in valid:
        v = vectors[path]
        if "decoded" not in v:
            continue
        got = keys_of(conform, "cbor", path)
        if got is None:
            continue  # refused: counted by report()
        compared += 1
        want = {}
        flat({"v": v["decoded"]}, None, want)
        if set(want) == set(got) and all(same(want[k], got[k]) for k in want):
            good += 1
        else:
            wrong_out.append(path)
    return good, compared


# Malformed MessagePack (D-141), as (what, hex): the suite has no invalid
# set, so these are written here, each a fact of the specification. Each is
# the value of "v" once conform wraps it (wrap.h), as the exams are, so
# "a byte after the map" is a byte after the wrapping map.
INVALID_MSGPACK = (
    ("a str 8 cut short", "d9 05 61"),
    ("the byte c1, never used", "c1"),
    ("a map cut after a key", "82 a1 61 01 a1 62"),
    ("an array 32 of 4294967295 items and no bytes", "dd ff ff ff ff"),
    ("a str of the bytes ff fe", "a2 ff fe"),
    ("a map key that is the integer 1", "81 01 01"),
    ("a byte after the map", "01 00"),
)


def msgpack_suite(root, tmp):
    """msgpack-test-suite's exams, each encoding a file of bytes, and the
    malformed items of INVALID_MSGPACK, in `tmp`: (valid, invalid,
    {path: (kind, value, hex)}). Each is wrapped as the member "v" by
    conform (wrap.h)."""
    import json
    valid, invalid, vectors = [], [], {}
    path = os.path.join(root, "msgpack-test-suite", "dist", "msgpack-test-suite.json")
    if not os.path.isfile(path):
        return valid, invalid, vectors
    with open(path, encoding="utf-8") as f:
        suite = json.load(f)
    n = 0
    for group in sorted(suite):
        for exam in suite[group]:
            kind = next(k for k in exam if k != "msgpack")
            for h in exam["msgpack"]:
                p = os.path.join(tmp, f"m{n:03d}.msgpack")
                n += 1
                with open(p, "wb") as out:
                    out.write(bytes.fromhex(h.replace("-", "")))
                valid.append(p)
                vectors[p] = (kind, exam[kind], h)
    for k, (_what, h) in enumerate(INVALID_MSGPACK):
        p = os.path.join(tmp, f"x{k:03d}.msgpack")
        with open(p, "wb") as out:
            out.write(bytes.fromhex(h))
        invalid.append(p)
    return valid, invalid, vectors


def msgpack_values(conform, valid, vectors, wrong_out):
    """Of the exams of the JSON model's kinds that were read, how many were
    read to the value the suite states: (good, compared). A number the
    encoding writes as a float is a real."""
    good = compared = 0
    for path in valid:
        kind, value, h = vectors[path]
        if kind not in ("nil", "bool", "number", "string", "array", "map", "timestamp"):
            continue
        got = keys_of(conform, "msgpack", path)
        if got is None:
            continue  # refused: counted by report()
        if kind == "timestamp":
            value = date_text(*value)
        if kind == "number" and h[:2] in ("ca", "cb"):
            value = float(value)
        compared += 1
        want = {}
        flat({"v": value}, None, want)
        if set(want) == set(got) and all(same(want[k], got[k]) for k in want):
            good += 1
        else:
            wrong_out.append(path)
    return good, compared


def msgpack_reference(conform, wrong_out):
    """Compare a document written by the msgpack package with the keys and
    values read by conform: (good, compared), or None if msgpack is absent."""
    try:
        import msgpack
    except ImportError:
        return None
    doc = {"server": {"port": 8080, "hosts": ["a", "b"], "tls": True},
           "ratio": 0.5, "name": "x" * 40, "none": None, "neg": -70000,
           "big": 2 ** 40, "nested": [[1, 2], {"k": "v"}]}
    with tempfile.TemporaryDirectory() as tmp:
        p = os.path.join(tmp, "ref.msgpack")
        with open(p, "wb") as f:
            f.write(msgpack.packb(doc, use_bin_type=True))
        got = keys_of(conform, "msgpack", p)
    want = {}
    # conform_wrap puts every MessagePack document under the key "v".
    flat({"v": doc}, None, want)
    if got is not None and set(want) == set(got) and all(same(want[k], got[k]) for k in want):
        return 1, 1
    wrong_out.append("msgpack.packb document")
    return 0, 1


def bson_suite(root, tmp):
    """The MongoDB specifications' bson-corpus, each document a file of bytes in
    `tmp`: (valid, invalid, {path: canonical extended JSON}). Its parseErrors are
    of extended JSON and are not BSON's."""
    import json
    valid, invalid, vectors = [], [], {}
    d = os.path.join(root, "specifications", "source", "bson-corpus", "tests")
    if not os.path.isdir(d):
        return valid, invalid, vectors
    for name in sorted(os.listdir(d)):
        if not name.endswith(".json"):
            continue
        with open(os.path.join(d, name), encoding="utf-8") as f:
            suite = json.load(f)
        stem = name[:-len(".json")]
        for kind, cases, field, into in (
                ("v", suite.get("valid", []), "canonical_bson", valid),
                ("x", suite.get("decodeErrors", []), "bson", invalid)):
            for n, case in enumerate(cases):
                p = os.path.join(tmp, f"{stem}-{kind}{n:03d}.bson")
                with open(p, "wb") as out:
                    out.write(bytes.fromhex(case[field]))
                into.append(p)
                if kind == "v":
                    vectors[p] = case["canonical_extjson"]
    return valid, invalid, vectors


def date_text(seconds, ns):
    """An instant as the readers give it (D-326), or None outside the years 0 to 9999."""
    # Python's years begin at 1: 400 of them, which are 146097 days, are lent to year 0.
    lent = 400 if seconds < -62135596800 else 0
    try:
        at = datetime.datetime(1970, 1, 1, tzinfo=datetime.timezone.utc) + datetime.timedelta(
            days=146097 if lent else 0, seconds=seconds)
    except OverflowError:
        return None
    return (f"{at.year - lent:04d}" + at.isoformat()[4:19] +
            (f".{ns:09d}".rstrip("0") if ns else "") + "Z")


def plain_extjson(v):
    """The JSON a canonical extended JSON value stands for, for the kinds that a
    configuration holds."""
    if isinstance(v, list):
        return [plain_extjson(x) for x in v]
    if isinstance(v, dict):
        if len(v) == 1:
            k, x = next(iter(v.items()))
            if k in ("$numberInt", "$numberLong"):
                return int(x)
            if k == "$numberDouble":
                words = {"NaN": "nan", "Infinity": "inf", "-Infinity": "-inf"}
                return words[x] if x in words else float(x)
            if k == "$date":
                ms = int(x["$numberLong"])
                return date_text(ms // 1000, ms % 1000 * 1000000)
        return {k: plain_extjson(x) for k, x in v.items()}
    return v


def bson_values(conform, valid, vectors, wrong_out):
    """Of the documents that were read, how many were read to the value the corpus
    states: (good, compared)."""
    import json
    good = compared = 0
    for path in valid:
        got = keys_of(conform, "bson", path)
        if got is None:
            continue  # refused: counted by report()
        compared += 1
        want = {}
        flat(plain_extjson(json.loads(vectors[path])), None, want)
        if set(want) == set(got) and all(same(want[k], got[k]) for k in want):
            good += 1
        else:
            wrong_out.append(path)
    return good, compared


def bson_reference(conform, wrong_out):
    """Compare a document written by the bson package (pymongo) with the keys and
    values read by conform: (good, compared), or None where it is absent."""
    try:
        from bson import Int64, encode
    except ImportError:
        return None
    doc = {"server": {"port": 8080, "hosts": ["a", "b"], "tls": True},
           "ratio": 0.5, "name": "x" * 40, "none": None, "neg": -70000,
           "big": 2 ** 40, "wide": Int64(1), "nested": [[1, 2], {"k": "v"}]}
    with tempfile.TemporaryDirectory() as tmp:
        p = os.path.join(tmp, "ref.bson")
        with open(p, "wb") as f:
            f.write(encode(doc))
        got = keys_of(conform, "bson", p)
    want = {}
    flat(doc, None, want)
    if got is not None and set(want) == set(got) and all(same(want[k], got[k]) for k in want):
        return 1, 1
    wrong_out.append("bson.encode document")
    return 0, 1


def ion_suite(root, tmp):
    """amazon-ion/ion-tests' binary files: (valid, invalid). Nearly all are lone values,
    which are no configuration, so each is put in a list in a struct, as a file in
    `tmp`; one with a symbol table is read as it is, because a table has its place only
    at the top."""
    def length(n):
        out = [0x80 | (n & 0x7F)]
        while n > 0x7F:
            n >>= 7
            out.insert(0, n & 0x7F)
        return bytes(out)

    def wrapped(path, n):
        with open(path, "rb") as f:
            b = f.read()
        body = b[4:]
        if (b[:4] != b"\xe0\x01\x00\xea" or b"\xe0\x01\x00\xea" in body or
                (body[:1] and body[0] >> 4 == 14 and b"\x81\x83" in body[:8])):
            return path
        values = b"\xbe" + length(len(body)) + body
        p = os.path.join(tmp, f"{n:03d}-" + os.path.basename(path))
        with open(p, "wb") as f:
            f.write(b[:4] + b"\xde" + length(len(values) + 1) + b"\x84" + values)
        return p

    found = ([], [])
    base = os.path.join(root, "ion-tests", "iontestdata")
    for into, sub in zip(found, ("good", "bad")):
        n = 0
        for d, dirs, files in sorted(os.walk(os.path.join(base, sub))):
            dirs[:] = [x for x in dirs if x not in ("equivs", "non-equivs")]
            for name in sorted(files):
                if name.endswith(".10n"):
                    into.append(wrapped(os.path.join(d, name), n))
                    n += 1
    return found


def hcl_suite(root, tmp):
    """hashicorp/hcl's documents: (valid, invalid). The specification's tests, invalid
    where the .t beside one wants a syntax error, and the seeds of its fuzzers, written
    to `tmp` as the bytes that they stand for."""
    base = os.path.join(root, "hcl")
    found = ([], [])
    for d, _dirs, files in sorted(os.walk(os.path.join(base, "specsuite", "tests"))):
        for name in sorted(files):
            if name.endswith(".hcl"):
                bad = name in ("singleline_bad.hcl", "single_oneline_invalid.hcl",
                               "single_unclosed.hcl")
                found[bad].append(os.path.join(d, name))
    seeds = {}
    for part in ("hclsyntax", "hclwrite"):
        d = os.path.join(base, part, "fuzz", "testdata", "fuzz", "FuzzParseConfig")
        for name in sorted(os.listdir(d)) if os.path.isdir(d) else ():
            with open(os.path.join(d, name), encoding="utf-8") as f:
                line = f.read().split("\n")[1]
            text = ast.literal_eval(line[len("[]byte("):-1])
            seeds[text] = f"{part}-{name}"
    for text, name in seeds.items():
        p = os.path.join(tmp, name)
        with open(p, "w", encoding="utf-8", newline="") as f:
            f.write(text)
        found[0].append(p)
    return found


def scala_texts(source, name):
    """The string literals of the list `name` in a Scala source, comments left out."""
    start = source.index(f"val {name} ")
    body = source[start:re.compile(r"\n    (?:private|protected) ").search(source, start).start()]
    for m in re.finditer(r'"""(.*?)"""(?!")|"((?:[^"\\]|\\.)*)"|//[^\n]*', body, re.DOTALL):
        if m.group(1) is not None:
            yield m.group(1)
        elif m.group(2) is not None:
            yield json.loads(f'"{m.group(2)}"')


def hocon_suite(root, tmp):
    """lightbend/config's documents: (valid, invalid, those of `equiv`). Its files, and
    the lists of its unit tests, written to `tmp`; one that is an array there is a key's
    value here, for a configuration is an object."""
    base = os.path.join(root, "lightbend_config", "config", "src", "test")
    found = ([], [])
    equiv = []
    res = os.path.join(base, "resources")
    for d, dirs, files in sorted(os.walk(res)):
        dirs.sort()
        for name in sorted(files):
            p = os.path.join(d, name)
            if re.match(r"equiv\d+$", os.path.basename(d)) and name != "original.json":
                equiv.append(p)
            elif name.endswith(".conf"):
                found[0].append(p)
    path = os.path.join(base, "scala", "com", "typesafe", "config", "impl", "TestUtils.scala")
    if not os.path.isfile(path):
        return found[0], found[1], equiv
    with open(path, encoding="utf-8") as f:
        source = f.read()
    for bad, name in ((0, "validJson"), (0, "validConfInvalidJson"),
                      (1, "invalidJsonInvalidConf")):
        for n, text in enumerate(scala_texts(source, name)):
            p = os.path.join(tmp, f"{name}-{n}.hocon")
            with open(p, "w", encoding="utf-8", newline="") as f:
                f.write("a = " + text if text.startswith("[") else text)
            found[bad].append(p)
    return found[0] + equiv, found[1], equiv


def hocon_equiv(conform, files, wrong_out):
    """The files of a directory `equiv` say what the original.json beside them says:
    (as many as do, as many as are read)."""
    good = total = 0
    for p in files:
        got = keys_of(conform, "hocon", p)
        if got is None:
            continue
        total += 1
        if got == keys_of(conform, "json", os.path.join(os.path.dirname(p), "original.json")):
            good += 1
        else:
            wrong_out.append(p)
    return good, total


def kdl_suite(root):
    """kdl-org/kdl's cases: (valid, invalid, those with the form expected of them). One
    that has no such form is invalid, as its README has it."""
    base = os.path.join(root, "kdl-org_kdl", "tests", "test_cases")
    found = ([], [])
    if os.path.isdir(base):
        for name in sorted(os.listdir(os.path.join(base, "input"))):
            bad = not os.path.isfile(os.path.join(base, "expected_kdl", name))
            found[bad].append(os.path.join(base, "input", name))
    return found


def kdl_equiv(conform, files, wrong_out):
    """A case says what the canonical form that is expected of it says: (as many as do,
    as many as are read)."""
    good = total = 0
    for p in files:
        got = keys_of(conform, "kdl", p)
        if got is None:
            continue
        total += 1
        if got == keys_of(conform, "kdl", p.replace(f"{os.sep}input{os.sep}",
                                                    f"{os.sep}expected_kdl{os.sep}")):
            good += 1
        else:
            wrong_out.append(p)
    return good, total


def recorded_values(conform, fmt, wrong_out):
    """Compare the documents of tests/conformance/<fmt>_values.json with the keys and
    values recorded there, which the reference reader named in that file read: (good,
    compared)."""
    here = os.path.dirname(os.path.abspath(__file__))
    with open(os.path.join(here, "..", "..", "tests", "conformance",
                           f"{fmt}_values.json"), encoding="utf-8") as f:
        docs = json.load(f)["documents"]
    good = 0
    with tempfile.TemporaryDirectory() as tmp:
        for n, doc in enumerate(docs):
            p = os.path.join(tmp, f"{n}.{fmt}")
            with open(p, "wb") as f:
                f.write(bytes.fromhex(doc["hex"]) if "hex" in doc
                        else doc["text"].encode("utf-8"))
            want = {}
            flat(doc["values"], None, want)
            got = keys_of(conform, fmt, p)
            if (got is not None and set(want) == set(got) and
                    all(same(want[k], got[k]) for k in want)):
                good += 1
            else:
                wrong_out.append(f"{fmt}_values.json, document {n}")
    return good, len(docs)


AVRO_SCHEMA = (b'{"type":"record","name":"R","fields":[{"name":"a","type":%s}]}')


def avro_file(kind, data, *, count=1, size=None, sync=b"0123456789abcdef"):
    """A container of one field `a` of the type `kind` (JSON), its bytes `data`."""
    def long(i):
        z = i * 2 if i >= 0 else -i * 2 - 1
        out = bytearray()
        while z >= 128:
            out.append(z & 127 | 128)
            z >>= 7
        return bytes(out) + bytes([z])
    schema = AVRO_SCHEMA % kind
    return (b"Obj\x01" + long(1) + long(11) + b"avro.schema" + long(len(schema)) + schema
            + long(0) + b"0123456789abcdef" + long(count)
            + long(len(data) if size is None else size) + data + sync)


# What an Avro reader must refuse, by hand: there is no corpus.
INVALID_AVRO = (
    ("a bad magic", b"Obj\x02" + avro_file(b'"int"', b"\x02")[4:]),
    ("a sync marker of another file", avro_file(b'"int"', b"\x02", sync=b"x" * 16)),
    ("a block's size past the file", avro_file(b'"int"', b"\x02", size=1 << 40)),
    ("a block's size that is not its record's", avro_file(b'"int"', b"\x02\x02")),
    ("a negative size", avro_file(b'"int"', b"\x02", size=-1)),
    ("a union's number past its branches", avro_file(b'["null","int"]', b"\x04")),
    ("an enum's number past its symbols",
     avro_file(b'{"type":"enum","name":"E","symbols":["s"]}', b"\x02")),
    ("a type that is not defined", avro_file(b'"P"', b"\x02")),
    ("a union in a union", avro_file(b'["null",["int"]]', b"\x00")),
    ("a schema that is not JSON", avro_file(b'"int', b"\x02")),
    ("a boolean of 2", avro_file(b'"boolean"', b"\x02")),
    ("an int past 32 bits", avro_file(b'"int"', b"\x80\x80\x80\x80\x10")),
    ("a long past 64 bits", avro_file(b'"long"', b"\xff" * 9 + b"\x02")),
    ("a string that is not UTF-8", avro_file(b'"string"', b"\x02\xff")),
    ("a string past the file", avro_file(b'"string"', b"\x80\x80\x80\x80\x04")),
)


def avro_suite(tmp):
    """The recorded documents as files in `tmp`, and INVALID_AVRO's: (valid, invalid)."""
    here = os.path.dirname(os.path.abspath(__file__))
    with open(os.path.join(here, "..", "..", "tests", "conformance", "avro_values.json"),
              encoding="utf-8") as f:
        docs = json.load(f)["documents"]
    found = ([], [])
    for kind, blobs in enumerate(([bytes.fromhex(d["hex"]) for d in docs],
                                  [b for _what, b in INVALID_AVRO])):
        for n, b in enumerate(blobs):
            p = os.path.join(tmp, f"{'vx'[kind]}{n:03d}.avro")
            with open(p, "wb") as f:
                f.write(b)
            found[kind].append(p)
    return found


def ion_date(v):
    """A timestamp of amazon.ion as the reader gives it (D-326)."""
    day = v.strftime("%Y-%m-%d") if v.year > 999 else f"{v.year:04d}-{v.month:02d}-{v.day:02d}"
    if v.precision.name == "DAY":
        return day
    # A precision past the microsecond is in the fraction alone.
    ns = int(v.fractional_seconds * 10**9) if v.fractional_precision else 0
    away = v.utcoffset()
    zone = "-00:00" if away is None else "Z"
    if away:
        minutes = abs(away) // datetime.timedelta(minutes=1)
        zone = f"{'-' if away < datetime.timedelta() else '+'}{minutes // 60:02d}:{minutes % 60:02d}"
    return (f"{day}T{v.hour:02d}:{v.minute:02d}:{v.second:02d}" +
            (f".{ns:09d}".rstrip("0") if ns else "") + zone)


def plain_ion(v):
    """What a configuration has of a value that amazon.ion read."""
    kind = getattr(getattr(v, "ion_type", None), "name", None)
    if v is None or kind == "NULL" or type(v).__name__ == "IonPyNull":
        return None
    if hasattr(v, "items"):
        return {k: plain_ion(x) for k, x in v.items()}
    if isinstance(v, (list, tuple)) and not hasattr(v, "text"):
        return [plain_ion(x) for x in v]
    if hasattr(v, "text"):
        return v.text
    if kind == "BOOL":
        return bool(v)
    if kind in ("FLOAT", "DECIMAL"):
        return float(v)
    if kind == "INT":
        return int(v)
    if kind == "TIMESTAMP":
        return ion_date(v)
    return str(v) if kind == "STRING" else v


def ion_values(conform, valid, wrong_out):
    """Compare what conform reads of the suite's files, and of a document of its own,
    with what the amazon.ion package reads: (good, compared), or None where it is
    absent."""
    try:
        from amazon.ion import simpleion
    except ImportError:
        return None
    good = total = 0
    with tempfile.TemporaryDirectory() as tmp:
        own = os.path.join(tmp, "own.10n")
        doc = simpleion.loads(
            '{server: {port: 8080, hosts: ["a", b], tls: true}, neg: -70000,'
            ' big: 1099511627776, least: -9223372036854775808, ratio: 1.5,'
            ' tenth: 0.1, small: 12.5e-9, f: 2.5e0, inf: +inf, none: null,'
            ' note: x::"annotated", empty: "", l: [[1, 2], {k: v}, []]}')
        with open(own, "wb") as f:
            f.write(simpleion.dumps(doc, binary=True))
        for path in [own] + valid:
            got = keys_of(conform, "ion", path)
            if got is None:
                continue
            with open(path, "rb") as f:
                want = {}
                flat(plain_ion(simpleion.load(f)), None, want)
            total += 1
            if set(want) == set(got) and all(same(want[k], got[k]) for k in want):
                good += 1
            else:
                wrong_out.append(path)
    return good, total


def ubjson_reference(conform, wrong_out):
    """Compare documents written by the ubjson package (py-ubjson) with the keys and
    values read by conform, plain and with counts and types: (good, compared), or None
    where it is absent. There is no corpus of UBJSON's own."""
    try:
        import ubjson
    except ImportError:
        return None
    doc = {"server": {"port": 8080, "hosts": ["a", "b"], "tls": True},
           "ratio": 0.5, "third": 1 / 3, "name": "x" * 400, "none": None, "neg": -70000,
           "big": 2 ** 40, "small": [1, 2, 3], "nested": [[1, 2], {"k": "v"}],
           "empty": [], "table": {}, "flags": [True, True], "c": "c"}
    good = 0
    ways = ({}, {"container_count": True}, {"no_float32": False})
    with tempfile.TemporaryDirectory() as tmp:
        for n, how in enumerate(ways):
            if how == {"no_float32": False}:
                del doc["third"]  # the package itself rounds it
            want = {}
            flat(doc, None, want)
            p = os.path.join(tmp, f"ref{n}.ubj")
            with open(p, "wb") as f:
                f.write(ubjson.dumpb(doc, **how))
            got = keys_of(conform, "ubjson", p)
            if (got is not None and set(want) == set(got) and
                    all(same(want[k], got[k]) for k in want)):
                good += 1
            else:
                wrong_out.append(f"ubjson.dumpb document {n}")
    return good, len(ways)


def bencode_reference(conform, wrong_out):
    """Compare documents written by the bencode.py package with the keys and values read
    by conform: BEP 3's examples, a torrent without its hashes, and one of each kind:
    (good, compared), or None where it is absent. There is no corpus of Bencode's."""
    try:
        import bencodepy
    except ImportError:
        return None
    docs = ({"cow": "moo", "spam": "eggs"}, {"spam": ["a", "b"]},
            {"announce": "http://tracker.example.org/announce",
             "creation date": 1700000000,
             "info": {"length": 20000, "name": "notes.txt", "piece length": 16384}},
            {"none": "", "neg": -70000, "most": 2 ** 63 - 1, "long": "x" * 400,
             "nested": [[1, 2], {"k": "v"}], "empty": [], "table": {}})
    good = 0
    with tempfile.TemporaryDirectory() as tmp:
        for n, doc in enumerate(docs):
            want = {}
            flat(doc, None, want)
            p = os.path.join(tmp, f"ref{n}.bencode")
            with open(p, "wb") as f:
                f.write(bencodepy.encode(doc))
            got = keys_of(conform, "bencode", p)
            if (got is not None and set(want) == set(got) and
                    all(same(want[k], got[k]) for k in want)):
                good += 1
            else:
                wrong_out.append(f"bencodepy.encode document {n}")
    return good, len(docs)


def plist_reference(conform, wrong_out):
    """Compare property lists written by Python's plistlib, each in the binary form and
    in XML, with the keys and values read by conform: (good, compared). There is no
    corpus of either."""
    import plistlib
    docs = ({"Label": "org.example.agent", "KeepAlive": True, "StartInterval": 300,
             "ProgramArguments": ["/usr/local/bin/agent", "--log=\"a & b\"", "<x>"]},
            {"name": "g\u00f6ky\u00fcz\u00fc \U0001d11e", "line": "a\nb\tc",
             "neg": -70000, "least": -2 ** 63, "most": 2 ** 63 - 1, "ratio": 0.1,
             "small": 5e-324, "empty": "", "none": [], "table": {},
             "deep": [[1, [2, {"k": "v"}]], False]},
            {f"key{n}": {"n": n, "again": "the same", "to": [n, n + 1]}
             for n in range(300)})
    good = 0
    forms = (("bplist", plistlib.FMT_BINARY), ("plist", plistlib.FMT_XML))
    with tempfile.TemporaryDirectory() as tmp:
        for n, doc in enumerate(docs):
            want = {}
            flat(doc, None, want)
            for fmt, how in forms:
                p = os.path.join(tmp, f"ref{n}.{fmt}")
                with open(p, "wb") as f:
                    f.write(plistlib.dumps(doc, fmt=how, sort_keys=False))
                got = keys_of(conform, fmt, p)
                if (got is not None and set(want) == set(got) and
                        all(same(want[k], got[k]) for k in want)):
                    good += 1
                else:
                    wrong_out.append(f"plistlib.dumps document {n} as {fmt}")
    return good, len(docs) * len(forms)


# The project's own configuration, read as a user's would be: each file
# through its reader, and every key and value compared with what the
# reference reader for its format makes of it.
OWN = (
    ("CMakePresets.json", "json"),
    ("pyproject.toml", "toml"),
    (".clang-format", "yaml"),
    (".clang-tidy", "yaml"),
    ("mkdocs.yml", "yaml"),
    (".pre-commit-hooks.yaml", "yaml"),
)


def reference(fmt, path):
    """The reference reader's document, or None where there is none."""
    if fmt == "json":
        import json
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    if fmt == "toml":
        try:
            import tomllib
        except ImportError:
            return None
        with open(path, "rb") as f:
            return tomllib.load(f)
    if fmt == "yaml":
        try:
            import yaml
        except ImportError:
            return None
        with open(path, encoding="utf-8") as f:
            return yaml.safe_load(f)
    return None


def flat(doc, prefix, out):
    """A document as the library's flat keys: a.b, a.0, a.count."""
    if isinstance(doc, dict):
        for k, v in doc.items():
            flat(v, join(prefix, str(k)), out)
    elif isinstance(doc, list):
        for i, v in enumerate(doc):
            flat(v, join(prefix, str(i)), out)
        out[f"{prefix}.count"] = ("int", str(len(doc)))
    elif isinstance(doc, bool):
        out[prefix] = ("bool", "true" if doc else "false")
    elif isinstance(doc, int):
        out[prefix] = ("int", str(doc))
    elif isinstance(doc, float):
        out[prefix] = ("real", doc)
    elif doc is None:
        out[prefix] = ("null", "")
    else:
        out[prefix] = ("text", str(doc))


NULLS = ("", "~", "null", "Null", "NULL")
BOOLS = {"true": "true", "True": "true", "TRUE": "true",
         "false": "false", "False": "false", "FALSE": "false"}


def untyped_same(wtype, wtext, gtext):
    """Untyped text - a YAML plain scalar, typed by its definition - against
    a reference value: the same when the text says that value."""
    try:
        if wtype == "int":
            return int(gtext.replace("_", ""), 0) == int(wtext)
        if wtype == "real":
            g = float(gtext)  # JSON5's Infinity and NaN are their text
            return g == wtext or (math.isnan(g) and isinstance(wtext, float) and math.isnan(wtext))
    except ValueError:
        return False
    if wtype == "bool":
        return BOOLS.get(gtext) == wtext
    if wtype == "null":
        return gtext in NULLS
    return gtext == wtext


def same(want, got):
    wtype, wtext = want
    gtype, gtext = got
    if gtype == "untyped":
        return untyped_same(wtype, wtext, gtext)
    if wtype == "null":
        return gtype == "null"  # its text is the writer's spelling
    if wtype == "real":
        try:
            return gtype == "real" and float(gtext) == wtext
        except ValueError:
            return False
    return wtype == gtype and wtext == gtext


def differential(conform, repo):
    """0 when every file the library and the reference both read agrees."""
    failed = False
    for name, fmt in OWN:
        path = os.path.join(repo, name)
        if not os.path.isfile(path):
            continue
        doc = reference(fmt, path)
        if doc is None:
            print(f"{name}: no reference reader for {fmt} here, skipped")
            continue
        if not isinstance(doc, dict):
            # A hook list, say: a file, not a configuration (D-39).
            print(f"{name}: its root is a {type(doc).__name__}, and a configuration "
                  "is a mapping; skipped")
            continue
        p = subprocess.run([conform, fmt, path], check=False, capture_output=True, timeout=20)
        if p.returncode == 2:
            print(f"{name}: this build has no {fmt} reader, skipped")
            continue
        if p.returncode != 0:
            print(f"{name}: REFUSED - {p.stdout.decode('utf-8', 'replace').strip()}")
            failed = True
            continue
        got = keys_of(conform, fmt, path)
        want = {}
        flat(doc, None, want)
        wrong = [k for k in sorted(set(want) | set(got))
                 if k not in want or k not in got or not same(want[k], got[k])]
        if wrong:
            failed = True
            print(f"{name}: {len(wrong)} of {len(want)} keys differ")
            for k in wrong[:10]:
                print(f"  {k}: reference {want.get(k)}, library {got.get(k)}")
        else:
            print(f"{name}: {len(want)} keys, the same as the reference")
    return 1 if failed else 0


# INI has no standard, so its reader is compared with the most used one,
# Python's configparser (RawConfigParser: interpolation off; strict off, so
# that a repeated key or section is read, last one winning, as the library
# reads it; keys keep their case, the library's reader does not fold it).
# Each case is a small document, read by both and compared as text: the
# same keys with the same text, or both refusing. A case the two differ on
# by design says why, and is checked to still differ; any other
# difference is a finding and counts against the score (docs/Formats.md).
INI_CASES = (
    # name, document, why they differ (None: they should agree)
    ("plain", "[s]\na = 1\nb = two\n", None),
    ("sections", "[a]\nx = 1\n[b]\nx = 2\n", None),
    ("dotted-section", "[s.t.u]\ndeep = 1\n", None),
    ("spaces-around", "[s]\n  spaced   =   value with spaces  \n", None),
    ("no-spaces", "[s]\nk=v\n", None),
    ("equals-in-value", "[s]\nk = a = b\n", None),
    ("empty-value", "[s]\nk =\nj = \n", None),
    ("full-line-hash", "# c\n[s]\n# c\nk = 1\n", None),
    ("full-line-semicolon", "; c\n[s]\n; c\nk = 1\n", None),
    ("indented-comment", "[s]\n   # c\nk = 1\n", None),
    ("blank-lines", "\n\n[s]\n\nk = 1\n\n\nj = 2\n\n", None),
    ("inline-hash", "[s]\nk = v # not a comment\n", None),
    ("inline-semicolon", "[s]\nk = v ; not a comment\n", None),
    ("hash-in-value", "[s]\nk = a#b\n", None),
    ("case-of-keys", "[s]\nMixed = 1\nmixed2 = 2\n", None),
    ("case-of-sections", "[Server]\nk = 1\n", None),
    ("duplicate-key", "[s]\nk = 1\nk = 2\n", None),
    ("duplicate-section", "[a]\nx = 1\n[a]\ny = 2\n", None),
    ("crlf", "[s]\r\nk = 1\r\nj = 2\r\n", None),
    ("last-line-no-newline", "[s]\nk = 1", None),
    ("many-sections", "[a]\n[b]\nk = 1\n[c]\n", None),
    ("percent", "[s]\nk = 100%\n", None),
    ("interpolation-text", "[s]\na = 1\nk = %(a)s ${a}\n", None),
    ("unicode", "[s]\nk = é中\n", None),
    ("tab-around", "[s]\nk\t=\tv\t\n", None),
    ("empty-document", "", None),
    ("only-comments", "# a\n; b\n", None),
    ("unterminated-section", "[unterminated\nk = 1\n", None),
    ("empty-section-name", "[]\nk = 1\n", None),
    ("line-without-equals", "[s]\nno equals here\n", None),
    ("empty-key", "[s]\n= no key\n", None),
    ("double-quote-stripped", '[s]\nk = "a quoted value"\n',
     "quotes around a whole value are removed; configparser keeps them"),
    ("single-quote-stripped", "[s]\nk = 'single'\n",
     "quotes around a whole value are removed; configparser keeps them"),
    ("quote-inside-kept", '[s]\nk = say "hi"\n', None),
    ("quote-one-sided", '[s]\nk = "unterminated quote\n', None),
    ("quoted-with-comment", '[s]\nk = "a # b"\n',
     "quotes around a whole value are removed; configparser keeps them"),
    ("key-before-section", "root = 1\n[s]\nk = 2\n",
     "keys before any section are allowed (the root table); configparser refuses them"),
    ("colon-delimiter", "[s]\nk: v\n",
     "only '=' separates a key from its value; configparser also takes ':'"),
    ("colon-in-key-value", "[s]\nurl = http://x:80\n", None),
    ("continuation", "[s]\nk = a\n  b\n  c\n",
     ("no continuation lines: an indented line is a line of its own, and "
     "this one is refused for having no '='; configparser joins them")),
    ("continuation-blank", "[s]\nk = a\n\n  b\n",
     "no continuation lines; configparser joins them"),
    ("array-append", "[s]\nports[] = 80\nports[] = 443\n",
     "name[] appends to an array (D-60); configparser takes it as a key"),
    ("array-index", "[s]\nports[1] = 8443\n",
     "name[i] is an element of an array (D-60); configparser takes it as a key"),
    ("section-with-spaces", "[ a ]\nk = 1\n",
     "a section's name is trimmed; configparser keeps the spaces"),
    ("section-trailing-text", "[a] x\nk = 1\n",
     "text after a section header is refused; configparser ignores it"),
    ("section-comment", "[a] # c\nk = 1\n", None),
    ("space-in-key", "[s]\nBad Key = 1\n", None),
    ("default-section", "[DEFAULT]\nk = 1\n[s]\nj = 2\n",
     "[DEFAULT] is an ordinary section here; configparser's values for every section"),
)


def ini_read_reference(text):
    """configparser's document as {flat key: text}, or None where it refuses."""
    import configparser
    p = configparser.RawConfigParser(strict=False)
    p.optionxform = str
    try:
        p.read_string(text)
    except configparser.Error:
        return None
    out = {}
    for sec in p.sections():
        for k, v in p.items(sec, raw=True):
            out[f"{sec}.{k}"] = v if v is not None else ""
    return out


def ini_read_library(conform, text, tmp):
    """The library's reader's document as {flat key: text}, or None."""
    path = os.path.join(tmp, "doc.ini")
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(text)
    return keys_of(conform, "ini", path)


def ini_configparser(conform, wrong_out, design_out):
    """(agreed, compared): the cases with no reason to differ on which the
    two read the same; the by-design ones that no longer differ, and the
    ones that differ, go to design_out and wrong_out by name."""
    import tempfile
    good = total = 0
    with tempfile.TemporaryDirectory() as tmp:
        for name, text, why in INI_CASES:
            want = ini_read_reference(text)
            got = ini_read_library(conform, text, tmp)
            if got is not None:
                got = {k: v[1] for k, v in got.items()}
            agree = want == got
            if why is not None:
                design_out.append((name, why, agree))
                continue
            total += 1
            if agree:
                good += 1
            else:
                wrong_out.append((name, want, got))
    return good, total


# java.util.Properties.load(Reader) over UTF-8, run by scripts/check/PropsDump.java
# (JDK 11 or later, one JVM start for every case) against the library's
# `.properties` reader. As INI_CASES: small documents compared as text, the
# same keys with the same text or both refusing; a case that differs by
# design says why and is checked to still differ (D-134). A document may be
# bytes, for the one that is not UTF-8. The Unicode escape (a backslash, u
# and four hex digits) is spelt as two joined strings: the C sources never
# spell it (lib/serialize/src/properties.c).
_U = "\\" + "u"
PROPERTIES_CASES = (
    # name, document, why they differ (None: they should agree)
    ("plain", "a=1\n", None),
    ("colon", "a:1\n", None),
    ("space", "a 1\n", None),
    ("tab-separator", "a\t1\n", None),
    ("formfeed-separator", "a\f1\n", None),
    ("spaces-around-equals", "  a  =  1  \n", None),
    ("no-value", "a\n", None),
    ("empty-value", "a=\n", None),
    ("equals-in-value", "a=b=c\n", None),
    ("colon-in-value", "a:b:c\n", None),
    ("double-separator", "a==1\n", None),
    ("leading-blank-lines", "\n\n\na=1\n", None),
    ("hash-comment", "#c\na=1\n", None),
    ("bang-comment", "!c\na=1\n", None),
    ("indented-comment", "   # c\na=1\n", None),
    ("comment-not-continued", "# c \\\na=1\n", None),
    ("trailing-blanks-kept", "a=b  \n", None),
    ("leading-value-blanks-dropped", "a=   b\n", None),
    ("continuation", "a=b\\\n   c\n", None),
    ("continuation-two", "a=b\\\n   c\\\n   d\n", None),
    ("continuation-crlf", "a=b\\\r\n   c\r\n", None),
    ("continuation-cr", "a=b\\\r   c\r", None),
    ("continuation-blank-next", "a=b\\\n\nc=d\n", None),
    ("continuation-at-eof", "a=b\\", None),
    ("even-backslashes", "a=b\\\\\nc=d\n", None),
    ("three-backslashes", "a=b\\\\\\\nc\n", None),
    ("key-continued", "a\\\nb=1\n", None),
    ("escape-tab", "a=x\\ty\n", None),
    ("escape-newline", "a=x\\ny\n", None),
    ("escape-cr", "a=x\\ry\n", None),
    ("escape-formfeed", "a=x\\fy\n", None),
    ("escape-backslash", "a=x\\\\y\n", None),
    ("escape-unknown", "a=\\q\n", None),
    ("escape-equals-in-key", "a\\=b=1\n", None),
    ("escape-colon-in-key", "a\\:b=1\n", None),
    ("unicode-escape", "a=" + _U + "0041\n", None),
    ("unicode-escape-lower-hex", "a=" + _U + "00e9\n", None),
    ("surrogate-pair-escapes", "a=" + _U + "d83d" + _U + "de00\n", None),
    ("unicode-escape-short", "a=" + _U + "12\n", None),
    ("unicode-escape-bad-digit", "a=" + _U + "00zz\n", None),
    ("utf8-value", "a=é中\n", None),
    ("utf8-key", "é=1\n", None),
    ("duplicate-key", "a=1\na=2\n", None),
    ("crlf", "a=1\r\nb=2\r\n", None),
    ("lone-cr", "a=1\rb=2\r", None),
    ("mixed-endings", "a=1\nb=2\r\nc=3\rd=4\n", None),
    ("last-line-no-newline", "a=1", None),
    ("empty-document", "", None),
    ("only-comments", "# a\n! b\n", None),
    ("many-keys", "".join(f"k{i}={i}\n" for i in range(40)), None),
    ("dotted-keys", "a.b=1\na.c=2\n", None),
    ("deep-dots", "a.b.c.d=1\n", None),
    ("value-with-hash", "a=b # not a comment\n", None),
    ("value-with-bang", "a=b ! not a comment\n", None),
    ("percent-and-braces", "a=%(x)s ${y}\n", None),
    ("long-value", "a=" + "x" * 300 + "\n", None),
    ("key-with-space", "a\\ b=1\n", None),
    ("key-with-hyphen", "my-key=1\n", None),
    # The model's refusal of a table that is also a value is not the reader's:
    # `conform --keys` shows the reader's keys, which are Java's two.
    ("table-clash", "a=1\na.b=2\n", None),
    # D-108 now covers .properties: the reader refuses the byte, as Java does.
    ("invalid-utf8", b"a=\xff\n", None),
    ("empty-key-equals", "=v\n", 'the key space has no empty key (D-24); Java reads the key ""'),
    ("empty-key-colon", ":v\n", 'the key space has no empty key (D-24); Java reads the key ""'),
    ("bom-first-line", "\ufeffa=1\n",
     "a leading UTF-8 byte-order mark is skipped (D-108); Java keeps U+FEFF in the first key"),
    ("lone-surrogate-escape", "a=" + _U + "d800x\n",
     "a surrogate escape that is half a pair is refused; Java keeps a lone surrogate char"),
)


def properties_read_reference(docs, tmp, java):
    """Java's Properties.load(Reader) of each document: [{key: text} or None]."""
    paths = []
    for i, (_, text, _) in enumerate(docs):
        path = os.path.join(tmp, f"p{i}.properties")
        data = text if isinstance(text, bytes) else text.encode("utf-8")
        with open(path, "wb") as f:
            f.write(data)
        paths.append(path)
    dump = os.path.join(os.path.dirname(os.path.abspath(__file__)), "PropsDump.java")
    p = subprocess.run([java, dump] + paths, check=False, capture_output=True, timeout=120)
    if p.returncode != 0:
        raise RuntimeError("PropsDump failed: " + p.stderr.decode("utf-8", "replace")[-300:])
    out, cur = [None] * len(docs), None
    for line in p.stdout.decode("utf-8", "replace").split("\n"):
        if line.startswith("== "):
            cur = int(line[3:])
        elif line == "REFUSED":
            out[cur] = None
        elif line == "OK":
            out[cur] = {}
        elif cur is not None and out[cur] is not None and "\t" in line:
            k, v = line.split("\t", 1)
            out[cur][unescape(k)] = unescape(v)
    return out


def properties_read_library(conform, text, tmp):
    """The library's reader's document as {key: text}, or None."""
    path = os.path.join(tmp, "doc.properties")
    data = text if isinstance(text, bytes) else text.encode("utf-8")
    with open(path, "wb") as f:
        f.write(data)
    got = keys_of(conform, "properties", path, strict_status=True)
    return None if got is None else {k: v[1] for k, v in got.items()}


def properties_java(conform, wrong_out, design_out, java=None):
    """(agreed, compared) as ini_configparser, against Java's Properties;
    None where there is no java."""
    java = java or shutil.which("java")
    if java is None:
        return None
    good = total = 0
    with tempfile.TemporaryDirectory() as tmp:
        wants = properties_read_reference(PROPERTIES_CASES, tmp, java)
        for (name, text, why), want in zip(PROPERTIES_CASES, wants):
            got = properties_read_library(conform, text, tmp)
            agree = want == got
            if why is not None:
                design_out.append((name, why, agree))
                continue
            total += 1
            if agree:
                good += 1
            else:
                wrong_out.append((name, want, got))
    return good, total


def check_properties_java(conform, floor_path, java):
    """D-134's focused check; a missing tool or another difference fails."""
    wrong, design = [], []
    good, total = properties_java(conform, wrong, design, java)
    min_good, min_total = floors(floor_path)["properties-java"]
    print(f"properties-java: {good}/{total}; {len(design)} designed cases")
    if wrong or any(agree for _, _, agree in design):
        print(f"properties-java: unexpected differences: {wrong!r}; {design!r}")
        return 1
    return int(good < min_good or total < min_total)


def floors(path):
    """The floor file: "<format> <valid> <invalid>" a line."""
    out = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            words = line.split("#", 1)[0].split()
            if len(words) == 3:
                out[words[0]] = (int(words[1]), int(words[2]))
            elif len(words) == 2:
                out[words[0]] = (int(words[1]),)
    return out


def main():
    # The CBOR vectors are written as files of bytes; the detection score
    # reads them after the report, so they go when the run is over.
    tmp = tempfile.mkdtemp()
    try:
        return score(tmp)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def score(tmp):
    args = sys.argv[1:]
    floor = {}
    verbose = "--list" in args
    if "--floor" in args:
        k = args.index("--floor")
        floor = floors(args[k + 1])
        del args[k:k + 2]
    args = [a for a in args if a != "--list"]
    # The name YAML's scores go by, for a second parser behind the codec
    # (D-62): verify scores libfyaml as yaml-libfyaml, against its floor.
    yaml_name = "yaml"
    if "--yaml-name" in args:
        k = args.index("--yaml-name")
        yaml_name = args[k + 1]
        del args[k:k + 2]
    # A codec from a shared library, scored on its format's suite alone and
    # against that format's floors: --codec <library> <symbol> <format>.
    only = None
    if "--codec" in args:
        k = args.index("--codec")
        EXTRA[:] = ["--codec", args[k + 1], args[k + 2]]
        only = args[k + 3]
        del args[k:k + 4]
    if "--feed" in args:
        k = args.index("--feed")
        EXTRA.extend(["--feed", args[k + 1]])
        del args[k:k + 2]
    if args and args[0] == "--properties-java":
        return check_properties_java(*args[1:])
    if args and args[0] == "--self":
        return differential(args[1], args[2])
    conform, root = args[0], args[1]
    out = []
    json_wrong, json_good, json_all = [], 0, 0
    json5_wrong, json5_good, json5_all = [], 0, 0
    values_wrong, values_good, values_all = [], 0, 0
    yaml_wrong, yaml_good, yaml_all = [], 0, 0
    yaml_design, yaml_design_failed = [], False
    cbor_wrong, cbor_good, cbor_all = [], 0, 0
    mp_wrong, mp_good, mp_all = [], 0, 0
    mpref_wrong, mpref_good, mpref_all = [], 0, 0
    bson_wrong, bson_good, bson_all = [], 0, 0
    bsref_wrong, bsref_good, bsref_all = [], 0, 0
    ub_wrong, ub_good, ub_all = [], 0, 0
    ion_wrong, ion_good, ion_all = [], 0, 0
    be_wrong, be_good, be_all = [], 0, 0
    pl_wrong, pl_good, pl_all = [], 0, 0
    hc_wrong, hc_good, hc_all = [], 0, 0
    he_wrong, he_good, he_all = [], 0, 0
    ho_wrong, ho_good, ho_all = [], 0, 0
    ke_wrong, ke_good, ke_all = [], 0, 0
    kd_wrong, kd_good, kd_all = [], 0, 0
    av_wrong, av_good, av_all = [], 0, 0
    accepted = {}  # by report name: the format, and the valid documents it read
    v, i = json_suite(root) if only in (None, "json") else ([], [])
    if v or i:
        report("json", "json", conform, v, i, out, accepted)
        json_good, json_all = json_values(conform, v, json_wrong), len(v)
    v, i = json5_suite(root) if only in (None, "json5") else ([], [])
    if v or i:
        report("json5", "json5", conform, v, i, out, accepted)
        json5_good, json5_all = json5_values(conform, v, json5_wrong)
    v, i = toml_suite(root) if only in (None, "toml") else ([], [])
    if v or i:
        report("toml", "toml", conform, v, i, out, accepted)
        values_good, values_all = toml_values(conform, v, values_wrong), len(v)
    v, i = yaml_suite(root) if only in (None, "yaml") else ([], [])
    if v and run(conform, "yaml", v[0])[0] == 2:
        print("yaml: this build has no YAML reader (CF_WITH_YAML), skipped")
        v, i = [], []
    if v or i:
        report(yaml_name, "yaml", conform, v, i, out, accepted)
        # The designed cases are the built-in parser's (D-69); another
        # parser behind the codec is scored against the suite as it is.
        yaml_good, yaml_all = yaml_values(
            conform, v, yaml_wrong,
            YAML_DESIGNED if yaml_name == "yaml" else None, yaml_design)
        if yaml_name == "yaml" and (
            {case for case, _, _ in yaml_design} != set(YAML_DESIGNED)
        ):
            print("  YAML designed cases did not all run")
            yaml_design_failed = True
        if yaml_design:
            print(f"{yaml_name}-values: {len(yaml_design)} more differ by design, "
                  "listed in YAML_DESIGNED")
        for case, why, outcome in yaml_design:
            if outcome == "agrees":
                print(f"  BY-DESIGN CASE NOW AGREES: yaml {case} ({why}); "
                      "take it off YAML_DESIGNED")
                yaml_design_failed = True
            elif outcome != "documented":
                print(f"  BY-DESIGN CASE CHANGED UNEXPECTEDLY: yaml {case} ({why})")
                yaml_design_failed = True
            elif verbose:
                print(f"  by design: yaml {case}: {why}")
    v, i, vectors = cbor_suite(root, tmp) if only in (None, "cbor") else ([], [], {})
    if v and run(conform, "cbor", v[0])[0] == 2:
        print("cbor: this build has no CBOR reader (CF_WITH_CBOR), skipped")
        v, i = [], []
    if v or i:
        report("cbor", "cbor", conform, v, i, out, accepted)
        cbor_good, cbor_all = cbor_values(conform, v, vectors, cbor_wrong)
    v, i, vectors = msgpack_suite(root, tmp) if only in (None, "msgpack") else ([], [], {})
    if v and run(conform, "msgpack", v[0])[0] == 2:
        print("msgpack: this build has no MessagePack reader (CF_WITH_MSGPACK), skipped")
        v, i = [], []
    if v or i:
        report("msgpack", "msgpack", conform, v, i, out, accepted)
        mp_good, mp_all = msgpack_values(conform, v, vectors, mp_wrong)
        ref = msgpack_reference(conform, mpref_wrong) if only is None else None
        if ref is None:
            print("msgpack-values-reference: skipped, no msgpack package")
        else:
            mpref_good, mpref_all = ref
    v, i, vectors = bson_suite(root, tmp) if only in (None, "bson") else ([], [], {})
    if v and run(conform, "bson", v[0])[0] == 2:
        print("bson: this build has no BSON reader (CF_WITH_BSON), skipped")
        v, i = [], []
    if v or i:
        report("bson", "bson", conform, v, i, out, accepted)
        bson_good, bson_all = bson_values(conform, v, vectors, bson_wrong)
        ref = bson_reference(conform, bsref_wrong) if only is None else None
        if ref is None:
            print("bson-values-reference: skipped, no bson package")
        else:
            bsref_good, bsref_all = ref
    if only in (None, "ubjson"):
        ref = ubjson_reference(conform, ub_wrong)
        if ref is None:
            print("ubjson-values: skipped, no ubjson package")
        else:
            ub_good, ub_all = ref
    if only in (None, "bencode"):
        ref = bencode_reference(conform, be_wrong)
        if ref is None:
            print("bencode-values: skipped, no bencode.py package")
        else:
            be_good, be_all = ref
    if only in (None, "plist"):
        pl_good, pl_all = plist_reference(conform, pl_wrong)
    v, i = ion_suite(root, tmp) if only in (None, "ion") else ([], [])
    if v and run(conform, "ion", v[0])[0] == 2:
        print("ion: this build has no Ion reader (CF_WITH_ION), skipped")
        v, i = [], []
    if v or i:
        report("ion", "ion", conform, v, i, out, accepted)
        ref = ion_values(conform, v, ion_wrong)
        if ref is None:
            print("ion-values: skipped, no amazon.ion package")
        else:
            ion_good, ion_all = ref
    v, i = hcl_suite(root, tmp) if only in (None, "hcl") else ([], [])
    if v and run(conform, "hcl", v[0])[0] == 2:
        print("hcl: this build has no HCL reader (CF_WITH_HCL), skipped")
        v, i = [], []
    if v or i:
        report("hcl", "hcl", conform, v, i, out, accepted)
        hc_good, hc_all = recorded_values(conform, "hcl", hc_wrong)
    v, i, equiv = hocon_suite(root, tmp) if only in (None, "hocon") else ([], [], [])
    if v and run(conform, "hocon", v[0])[0] == 2:
        print("hocon: this build has no HOCON reader (CF_WITH_HOCON), skipped")
        v, i = [], []
    if v or i:
        report("hocon", "hocon", conform, v, i, out, accepted)
        he_good, he_all = hocon_equiv(conform, equiv, he_wrong)
        ho_good, ho_all = recorded_values(conform, "hocon", ho_wrong)
    v, i = kdl_suite(root) if only in (None, "kdl") else ([], [])
    if v and run(conform, "kdl", v[0])[0] == 2:
        print("kdl: this build has no KDL reader (CF_WITH_KDL), skipped")
        v = []
    if v:
        report("kdl", "kdl", conform, v, i, out, accepted)
        ke_good, ke_all = kdl_equiv(conform, v, ke_wrong)
        kd_good, kd_all = recorded_values(conform, "kdl", kd_wrong)
    v, i = avro_suite(tmp) if only in (None, "avro") else ([], [])
    if v and run(conform, "avro", v[0])[0] == 2:
        print("avro: this build has no Avro reader (CF_WITH_AVRO), skipped")
        v = []
    if v:
        report("avro", "avro", conform, v, i, out, accepted)
        av_good, av_all = recorded_values(conform, "avro", av_wrong)
    failed = yaml_design_failed
    # Content detection: each valid document, read with no name, is asked
    # which format it is, and counted when that is its own. A document the
    # strict formats share - valid JSON is valid JSON5 - is taken by the
    # first of them, and a lone value or a list is no configuration, so
    # these are not all 100%: the score is the floor's to keep (D-73).
    if not EXTRA:
        for name, (fmt, good) in accepted.items():
            n, total, missed = detect_score(conform, fmt, good)
            print(f"detect-{name}: read as its own format from content alone {n}/{total}")
            if verbose:
                for f in missed:
                    print(f"  not detected: {os.path.relpath(f, root)}")
            fl = floor.get("detect-" + name)
            if fl is not None and len(fl) == 2:
                if n < fl[0] or total < fl[1]:
                    print(f"  BELOW THE FLOOR {fl[0]}/{fl[1]}")
                    failed = True
                elif n > fl[0] or total > fl[1]:
                    print(f"  above the floor {fl[0]}/{fl[1]}: raise it in "
                          "tests/conformance/floor.txt")
    if only is None:
        ini_wrong, ini_design = [], []
        ini_good, ini_all = ini_configparser(conform, ini_wrong, ini_design)
        print(f"ini-configparser: read as Python's configparser reads {ini_good}/{ini_all}"
              f" ({len(ini_design)} more differ by design, listed in INI_CASES)")
        for name, want, got in ini_wrong:
            print(f"  read differently: {name}: configparser {want}, library {got}")
        for name, why, agree in ini_design:
            if agree:
                print(f"  BY-DESIGN CASE NOW AGREES: {name} ({why}); take it off the table")
                failed = True
            elif verbose:
                print(f"  by design: {name}: {why}")
        if "ini-configparser" in floor:
            fv = floor["ini-configparser"][0]
            if ini_good < fv or ini_all < floor["ini-configparser"][1]:
                print(f"  BELOW THE FLOOR {fv}/{floor['ini-configparser'][1]}")
                failed = True
            elif ini_good > fv:
                print(f"  above the floor {fv}: raise it in tests/conformance/floor.txt")
    if only is None:
        props_wrong, props_design = [], []
        pj = properties_java(conform, props_wrong, props_design)
        if pj is None:
            print("properties-java: skipped, no java")
        else:
            pj_good, pj_all = pj
            print(f"properties-java: read as Java's Properties.load reads {pj_good}/{pj_all}"
                  f" ({len(props_design)} more differ by design, listed in PROPERTIES_CASES)")
            for name, want, got in props_wrong:
                print(f"  read differently: {name}: Java {want}, library {got}")
            for name, why, agree in props_design:
                if agree:
                    print(f"  BY-DESIGN CASE NOW AGREES: {name} ({why}); take it off the table")
                    failed = True
                elif verbose:
                    print(f"  by design: {name}: {why}")
            if "properties-java" in floor:
                fv = floor["properties-java"][0]
                if pj_good < fv or pj_all < floor["properties-java"][1]:
                    print(f"  BELOW THE FLOOR {fv}/{floor['properties-java'][1]}")
                    failed = True
                elif pj_good > fv:
                    print(f"  above the floor {fv}: raise it in tests/conformance/floor.txt")
    for name, g, nv, b, ni, wv, wi, nm in out:
        extra = f" ({nm} more refused by the configuration model, by name)" if nm else ""
        print(f"{name}: valid accepted {g}/{nv}, invalid refused {b}/{ni}{extra}")
        if verbose:
            for f in wv:
                print(f"  refused a valid document: {os.path.basename(f)}")
            for f in wi:
                print(f"  accepted an invalid one:  {os.path.basename(f)}")
        if name in floor and len(floor[name]) == 2:
            fv, fi = floor[name]
            if g < fv or b < fi:
                print(f"  BELOW THE FLOOR {fv}/{fi}")
                failed = True
            elif g > fv or b > fi:
                print(f"  above the floor {fv}/{fi}: raise it in tests/conformance/floor.txt")
    # The values: not only that a valid document was accepted, but that it
    # was read as what it says - as the suite states it for TOML, and as
    # Python's json reads it for JSON.
    for name, good, total, wrong, how in (
            ("json-values", json_good, json_all, json_wrong, "Python's json reads"),
            ("json5-values", json5_good, json5_all, json5_wrong, "the json5 package reads"),
            ("toml-values", values_good, values_all, values_wrong, "toml-test states"),
            (yaml_name + "-values", yaml_good, yaml_all, yaml_wrong, "yaml-test-suite states"),
            ("cbor-values", cbor_good, cbor_all, cbor_wrong, "RFC 8949 Appendix A states"),
            ("msgpack-values", mp_good, mp_all, mp_wrong, "msgpack-test-suite states"),
            ("msgpack-reference", mpref_good, mpref_all, mpref_wrong,
             "the msgpack package writes"),
            ("bson-values", bson_good, bson_all, bson_wrong, "bson-corpus states"),
            ("bson-reference", bsref_good, bsref_all, bsref_wrong,
             "the bson package writes"),
            ("ubjson-values", ub_good, ub_all, ub_wrong, "the ubjson package writes"),
            ("ion-values", ion_good, ion_all, ion_wrong, "the amazon.ion package reads"),
            ("bencode-values", be_good, be_all, be_wrong,
             "the bencode.py package writes"),
            ("plist-values", pl_good, pl_all, pl_wrong, "Python's plistlib writes"),
            ("hcl-values", hc_good, hc_all, hc_wrong, "HashiCorp's own reader reads"),
            ("hocon-equiv", he_good, he_all, he_wrong, "the original.json beside it"),
            ("hocon-values", ho_good, ho_all, ho_wrong, "lightbend/config reads"),
            ("kdl-equiv", ke_good, ke_all, ke_wrong, "the form expected of it"),
            ("kdl-values", kd_good, kd_all, kd_wrong, "@bgotink/kdl reads"),
            ("avro-values", av_good, av_all, av_wrong, "fastavro reads")):
        if total == 0:
            continue
        print(f"{name}: read as {how} {good}/{total}")
        if verbose:
            for f in wrong:
                print(f"  read differently: {os.path.relpath(f, root)}")
        if name in floor:
            fv = floor[name][0]
            if good < fv:
                print(f"  BELOW THE FLOOR {fv}")
                failed = True
            elif good > fv:
                print(f"  above the floor {fv}: raise it in tests/conformance/floor.txt")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
