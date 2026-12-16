"""Exact matching of native result, codec error, and two encoder paths."""
import random
import subprocess
import sys
import tempfile
from pathlib import Path

FULL = ("sax", "dom", "auto-events", "auto-tree")
FIELD = ("sax-find", "dom-find", "select", "index", "auto-field", "auto-occurrences")
READ_ONLY = {"properties", "xml", "tlv-le", "tlv-be"}


def tlv(order, fields):
    return b"".join(bytes([tag]) + len(data).to_bytes(2, order) + data
                    for tag, data in fields)


def cbor_text(text):
    raw = text.encode()
    if len(raw) < 24:
        return bytes([0x60 + len(raw)]) + raw
    if len(raw) < 256:
        return b"\x78" + bytes([len(raw)]) + raw
    return b"\x79" + len(raw).to_bytes(2, "big") + raw


def cbor_int(value):
    return b"\x19" + value.to_bytes(2, "big")


def cbor_map(fields):
    return b"\xbf" + b"".join(cbor_text(k) + data for k, data in fields) + b"\xff"


def fixture_data():
    yield "toml", b'target = 73\nnoise = """abc\ndef"""\n', True, True
    yield "toml", (b'[[row]]\ntarget = 73\n[extra]\nnoise = "foo"\n'
                   b'[[row]]\ntarget = 91\n'), True, False
    yield "toml", b'target = 73\nnoise = 1\nnoise = 2\n', False, False
    yield "yaml", b'target: 73\nnoise: [hello, world]\n', True, True
    yield "yaml", b'noise: &ignored hello\ntarget: *ignored\n', True, False
    yield "yaml", b'target: 73\nnoise: *missing\n', False, False
    yield "xml", b'<doc><target>73</target><noise>hello</noise></doc>', True, False
    yield "xml", '<doc><target>\u0130stanbul</target><n>o</n><n>p</n></doc>'.encode("utf-16"), True, False
    yield "xml", b'<doc><target>73</target><n>prefix<a/>suffix</n></doc>', False, False
    yield "ini", b'[net]\ntarget=001\nnoise[]=hello\nnoise[]=world\n', True, True
    yield "ini", b'[net]\ntarget=001\nnoise[]=a\nx=1\nnoise[]=b\n', False, False
    yield "properties", b'target=part\\\n    two\nnoise.x=hello\n', True, False
    yield "properties", b'target=73\nnoise=\\uQQQQ\n', False, False
    yield "json5", b'{target:73,noise:"hello",}', True, True
    yield "json5", b'{target:73,noise:"hello", trailing:}', False, False
    yield "cbor", cbor_map([("target", cbor_int(73)), ("noise", cbor_text("hello"))]), True, True
    yield "cbor", cbor_map([("target", cbor_int(73)), ("noise", b'\x7f\x62ab\x62cd\xff')]), True, True
    yield "cbor", cbor_map([("target", cbor_int(73)), ("noise", b'\x7f\x62ab\x61\xff\xff')]), False, False
    for order, fmt in (("little", "tlv-le"), ("big", "tlv-be")):
        fields = [(1, (73).to_bytes(2, order)), (2, b"hello\x00"), (3, b"\x01"),
                  (4, (91).to_bytes(2, "big"))]
        yield fmt, tlv(order, fields), True, False
        yield fmt, tlv(order, fields[:2] + [(3, b"\x02")]), False, False
        yield fmt, tlv(order, fields)[:-1], False, False
    for seed in (5, 73, 109, 2026):
        rng = random.Random(seed)
        value = rng.randrange(1, 65536)
        text = "".join(rng.choice("abcdefghijklmnopqrstuvwxyz") for _ in range(330))
        docs = {
            "toml": f'target = {value}\nnoise = "{text}"\n',
            "yaml": f'target: {value}\nnoise: "{text}"\n',
            "xml": f'<doc><target>{value}</target><noise>{text}</noise></doc>',
            "ini": f'[net]\ntarget={value}\nnoise={text}\n',
            "properties": f'target={value}\nnoise={text}\n',
            "json5": f'{{target:{value},noise:"{text}"}}',
        }
        for fmt, doc in docs.items():
            yield fmt, doc.encode(), True, fmt not in READ_ONLY
        yield "cbor", cbor_map([("target", cbor_int(value)), ("noise", cbor_text(text))]), True, True
        for order, fmt in (("little", "tlv-le"), ("big", "tlv-be")):
            yield fmt, tlv(order, [(1, value.to_bytes(2, order)), (2, text.encode())]), True, False


def invoke(exe, fmt, mode, path, key):
    return subprocess.run([exe, fmt, mode, str(path), key], capture_output=True, check=False)


def events(raw):
    """Decode the test transcript; names and values may contain LF or NUL."""
    pos = 0
    while pos < len(raw):
        start = pos
        pos = raw.index(b"\n", pos)
        header = list(map(int, raw[start:pos].split()))
        kind, _, named, name_size, vt, textual, _, _, _, where_size, data_size = header
        name = raw[pos + 1:pos + 1 + name_size] if named else None
        value = raw[pos + 1 + name_size + where_size:pos + 1 + name_size + where_size + data_size]
        pos += 1 + name_size + where_size + data_size
        assert raw[pos:pos + 1] == b"\n"
        pos += 1
        yield (kind, name, vt, textual, value), raw[start:pos]


def main(exe, expected_skips=None):
    executions = 0
    checked = set()
    skipped = set()
    seen = set()
    with tempfile.TemporaryDirectory() as d:
        f = Path(d) / "data"
        for fmt, data, valid, writable_case in fixture_data():
            seen.add(fmt)
            f.write_bytes(data)
            out = {m: invoke(exe, fmt, m, f, "target") for m in FULL + FIELD}
            executions += len(out)
            ref = out["sax"]
            if ref.returncode == 2 and not ref.stderr:
                skipped.add(fmt)
                continue
            assert ref.returncode == (0 if valid else 1), (fmt, ref, data[:200])
            checked.add(fmt)
            for m, v in out.items():
                assert (v.returncode, v.stderr) == (ref.returncode, ref.stderr), (fmt, m, v, ref)
            if not valid:
                assert ref.stderr, (fmt, data[:200])
                for m in ("dom", "select", "index", "auto-field"):
                    assert out[m].stdout == b"", (fmt, m)
                continue
            for m in FULL:
                assert out[m].stdout == ref.stdout, (fmt, m)
            expected = b"".join(line for event, line in events(ref.stdout)
                                if event[:2] == (2, b"target"))
            assert expected, (fmt, data[:200])
            for m in FIELD:
                assert out[m].stdout == expected, (fmt, m)
            for m in ("select", "index", "auto-field"):
                absent = invoke(exe, fmt, m, f, "absent")
                executions += 1
                assert (absent.returncode, absent.stdout, absent.stderr) == (0, b"", b""), (fmt, m)
            if writable_case or fmt in READ_ONLY:
                a, b = (invoke(exe, fmt, m, f, "target") for m in ("encode", "dom-encode"))
                executions += 2
                assert (a.returncode, a.stdout, a.stderr) == (b.returncode, b.stdout, b.stderr), (fmt, a, b)
                if fmt in READ_ONLY:
                    assert a.returncode == 3 and not a.stdout, (fmt, a)
                elif a.returncode == 3:  # configured with CF_WITH_EMIT=OFF
                    assert expected_skips is None and not a.stdout, (fmt, a)
                else:
                    assert a.returncode == 0 and a.stdout, (fmt, a)
                    f.write_bytes(a.stdout)
                    back = invoke(exe, fmt, "select", f, "target")
                    executions += 1
                    assert back.returncode == 0, (fmt, back)
                    # Native text encoders may add quotes, so the input's
                    # lexical textual flag and source positions are not an
                    # encode/decode identity contract. Type and value are.
                    assert [x[:3] + x[4:] for x, _ in events(back.stdout)] == [
                        x[:3] + x[4:] for x, _ in events(expected)
                    ], (fmt, back, expected)
    assert checked, "No codecs exercised"
    if expected_skips is not None:
        assert (skipped, checked) == (expected_skips, seen - expected_skips), (skipped, checked)
    print(f"{executions} executions; covered {', '.join(sorted(checked))}; disabled {', '.join(sorted(skipped)) or 'none'}")


if __name__ == "__main__":
    main(sys.argv[1], set(sys.argv[2].split(",")) - {""} if len(sys.argv) > 2 else None)
