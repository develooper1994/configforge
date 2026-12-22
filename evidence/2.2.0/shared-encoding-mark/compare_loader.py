"""Pair real config source ingestion in the old and new builds."""
from pathlib import Path
import random
import subprocess

variants = set()
marks = (b"", b"\xff", b"\xfe", b"\xff\xfe", b"\xfe\xff", b"\xef\xbb\xbf",
         b"\xff\xfe\x00\x00", b"\x00\x00\xfe\xff",
         b"\xff\xfe\x00", b"\x00\x00\xfe")
rng = random.Random(225151)
for prefix in marks:
    variants.add(prefix)
    for j in range(7):
        variants.add(prefix + bytes(rng.choice((0, 1, 10, 123, 125, 128, 255))
                                    for _ in range(j + 1)))
utf = '{"key": "Türkçe"}'
variants.update((utf.encode(), b"\xff\xfe" + utf.encode("utf-16le"),
                 b"\xfe\xff" + utf.encode("utf-16be"),
                 b"\xef\xbb\xbf" + utf.encode()))
xml = '<?xml version="1.0" encoding="UTF-16"?><doc><key>Türkçe</key></doc>'
variants.update((b"\xff\xfe" + xml.encode("utf-16le"),
                 b"\xfe\xff" + xml.encode("utf-16be")))
work = Path("file-fixtures").resolve()
work.mkdir(exist_ok=True)
probes = [Path("probe-" + n).resolve() for n in ("base", "new")]
count = 0
for payload in sorted(variants):
    (work / "input.dat").write_bytes(payload)
    for fmt in ("auto", "json", "xml"):
        for enc in ("auto", "utf-16le", "windows-1254"):
            result = []
            for probe in probes:
                r = subprocess.run([probe, "input.dat", fmt, enc], cwd=work,
                                   capture_output=True, check=False)
                result.append((r.returncode, r.stdout, r.stderr))
            assert result[0] == result[1], (payload.hex(), fmt, enc, result)
            assert result[0][0] in (0, 1), (payload.hex(), fmt, enc, result)
            count += 1
print("Exact file-ingestion results/errors/locations:", count)
