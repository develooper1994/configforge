"""Compare matching ConfigForge codec builds with XML enabled."""
import csv
import json
import os
import random
import resource
import statistics
import subprocess
from pathlib import Path

base = Path("bbase-xml/tools/bin/configforge-codec").resolve()
cand = Path("breader/tools/bin/configforge-codec").resolve()
outdir = Path("fixtures-reader")
outdir.mkdir(exist_ok=True)
if hasattr(os, "sched_setaffinity"):
    os.sched_setaffinity(0, {max(os.sched_getaffinity(0))})


def head(major, n):
    if n < 24:
        return bytes([(major << 5) | n])
    if n < 256:
        return bytes([(major << 5) | 24, n])
    return bytes([(major << 5) | 25]) + n.to_bytes(2, "big")


def encoded(fmt, data):
    if fmt == "json":
        return json.dumps(dict(data), separators=(",", ":")).encode()
    if fmt == "xml":
        return ("<root>" + "".join(f"<{k}>{v}</{k}>" for k, v in data) + "</root>").encode()
    if fmt == "cbor":
        return head(5, len(data)) + b"".join(
            head(3, len(k)) + k.encode() + head(3, len(v)) + v.encode()
            for k, v in data
        )
    sep = ": " if fmt == "yaml" else " = "
    return "".join(f"{k}{sep}{json.dumps(v)}\n" for k, v in data).encode()


def result(exe, command, path):
    r = subprocess.run([exe, command, path], capture_output=True, check=False)
    return r.returncode, r.stdout, r.stderr


def cpu(exe, path):
    a = resource.getrusage(resource.RUSAGE_CHILDREN)
    r = subprocess.run([exe, "check", path], stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, check=False)
    b = resource.getrusage(resource.RUSAGE_CHILDREN)
    assert r.returncode == 0, path
    return round((b.ru_utime + b.ru_stime - a.ru_utime - a.ru_stime) * 1e6)


cases = []
parity = 0
for seed in (283791, 623851, 952117):
    rng = random.Random(seed)
    for fmt in ("ini", "toml", "json", "yaml", "xml", "cbor"):
        for kind, n in (("small", 6), ("large", 2400)):
            data = [(f"config_{i}", f"value_{rng.randrange(10**10)}")
                    for i in range(n)]
            bin_doc = encoded(fmt, data)
            p = outdir / f"{seed}-{fmt}-{kind}.{fmt}"
            p.write_bytes(bin_doc)
            for command in ("check", "dump"):
                a = result(base, command, p)
                b = result(cand, command, p)
                assert a == b and a[0] == 0, (p, command, a[0], a[2], b[0], b[2])
                parity += 1
            for variant in range(10):
                bad = outdir / f"{seed}-{fmt}-{kind}-edge-{variant}.{fmt}"
                suffix = rng.choice([b"", b"=", b"\r\n", b"#", b"\t", b'"'])
                prefix = bin_doc[:rng.randrange(1, len(bin_doc))]
                bad.write_bytes(prefix + suffix)
                assert result(base, "check", bad) == result(cand, "check", bad), bad
                parity += 1
            cases.append((seed, fmt, kind, p))
for seed in (283791, 623851, 952117):
    rng = random.Random(seed)
    for kind, n in (("small", 6), ("large", 1000)):
        for shape in ("json-escaped", "yaml-anchor"):
            if shape == "json-escaped":
                p = outdir / f"{seed}-{shape}-{kind}.json"
                p.write_text(json.dumps({
                    f"k{i}": f"İ𝄞\t\n{rng.randrange(10**8)}"
                    for i in range(n)
                }, ensure_ascii=True, separators=(",", ":")), encoding="utf-8")
            else:
                p = outdir / f"{seed}-{shape}-{kind}.yaml"
                value = rng.randrange(100000)
                p.write_text(f"root: &shared [alpha, {value}, beta]\n" +
                             "".join(f"k{i}: *shared\n" for i in range(n)),
                             encoding="utf-8")
            for command in ("check", "dump"):
                a = result(base, command, p)
                b = result(cand, command, p)
                assert a == b and a[0] == 0, (p, command, a[0], a[2], b[0], b[2])
                parity += 1
            cases.append((seed, shape, kind, p))
print("exact CLI comparisons", parity, flush=True)

rng = random.Random(974021)
for *_, p in cases:
    cpu(base, p)
    cpu(cand, p)
groups = {}
with open("reader-timings.csv", "w", newline="") as f:
    out = csv.writer(f, lineterminator="\n")
    out.writerow(("seed", "format", "kind", "trial", "implementation", "cpu_us", "position"))
    for rep in range(31):
        rng.shuffle(cases)
        for seed, fmt, kind, p in cases:
            order = [0, 1, 2]
            rng.shuffle(order)
            rows = {}
            for pos, variant in enumerate(order):
                us = cpu(cand if variant == 2 else base, p)
                out.writerow((seed, fmt, kind, rep, variant, us, pos))
                rows[variant] = us
            groups.setdefault((fmt, kind, seed), []).append(
                ((rows[2] - rows[0]) / rows[0] * 100, (rows[1] - rows[0]) / rows[0] * 100)
            )
for key, g in sorted(groups.items()):
    print(*key, *(round(statistics.median(values), 2) for values in zip(*g)))
