"""Compare ConfigForge codec recode across BOM, explicit-codepage and file/stdout cases."""
from pathlib import Path
import random
import subprocess

base = Path("bbase/tools/bin/configforge-codec").resolve()
candidate = Path("bnew/tools/bin/configforge-codec").resolve()
work = Path("bom-fixtures").resolve()
work.mkdir(exist_ok=True)
rng = random.Random(382764)
seeds = [b"", b"\xff", b"\xfe", b"\xff\xfe", b"\xfe\xff",
         b"\xff\xfe\x00", b"\x00\x00\xfe", b"\xef\xbb\xbf",
         b"\xff\xfe\x00\x00", b"\x00\x00\xfe\xff", b"\xff\xfe\x00\x01"]
variants = set(seeds)
for head in seeds:
    for _ in range(10):
        variants.add(head + bytes(rng.choice((0, 1, 10, 123, 125, 128, 255))
                                  for _ in range(rng.randrange(0, 16))))
variants.update((b"\xff\xfe" + "Türkçe\n".encode("utf-16le"),
                 b"\xfe\xff" + "Türkçe\n".encode("utf-16be"),
                 b"\xef\xbb\xbf" + "Türkçe\n".encode("utf-8")))
commands = (["--check"], [], ["--from", "windows-1254"],
            ["--from", "utf-16le"], ["--from", "utf-16be"],
            ["--from", "windows-1254", "--out", "converted.txt"],
            ["--out", "converted.txt"])
counts = {}
for data in sorted(variants):
    (work / "prefix.dat").write_bytes(data)
    for args in commands:
        result = []
        for v in (base, candidate):
            out = work / "converted.txt"
            out.unlink(missing_ok=True)
            run = subprocess.run([v, "recode", "prefix.dat", *args], cwd=work,
                                 capture_output=True, check=False)
            result.append((run.returncode, run.stdout, run.stderr,
                           out.read_bytes() if out.exists() else None))
        assert result[0] == result[1], (args, data.hex(), result)
        rc = result[0][0]
        counts[rc] = counts.get(rc, 0) + 1
print("Exact status/stdout/stderr/output-file comparisons:", sum(counts.values()), counts)
