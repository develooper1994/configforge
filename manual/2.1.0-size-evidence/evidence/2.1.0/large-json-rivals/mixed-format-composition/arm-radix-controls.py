#!/usr/bin/env python3
"""End-to-end exact TOML integer receipts; no timing on the emulator."""
import hashlib
import json
import random
import subprocess
import sys
import tempfile
from pathlib import Path

emulator, binary = sys.argv[1:3]
extra = sys.argv[3:]
assert extra in ([], ["--word32-boundaries"]), extra
rng = random.Random(847225901)
spelling = ((2, "0b", "b"), (8, "0o", "o"), (16, "0x", "x"))
accepted = {}
rejected = []
for base, prefix, fmt in spelling:
    values = {0, 1, base - 1, base, 2**38, 2**39 - 1, 2**39, 2**40,
              2**62, 2**63 - 1} | {rng.randrange(2**63) for _ in range(40)}
    if extra:
        values.update((1 << n) + delta for n in (7, 8, 15, 16, 23, 24, 30, 31, 32, 33, 47, 48, 62)
                      for delta in (-1, 0, 1))
        values.update((hi << 32) | lo for hi in (0, 1, 0x7fff, 0x7fffffff)
                      for lo in (0, 1, 0x7fffffff, 0x80000000, 0xffffffff))
    for value in sorted(values):
        for pad in (0, 39, 127, 1024):
            digits = "0" * pad + format(value, fmt)
            for separators in (False, True):
                key = f"k{len(accepted)}"
                accepted[key] = (prefix + ("_".join(digits) if separators else digits), value)
    for digits, kind in (
        ("", "syntax"), ("_1", "syntax"), ("1_", "syntax"),
        ("1__0", "syntax"), ("1.0", "syntax"),
        (format(2**63, fmt), "range"), (format(2**64, fmt), "range"),
        ("0" * 65536 + format(2**63, fmt), "range"),
        ("1" * 65536 + "q", "syntax"),
        ("1" * 65536, "range"),
    ):
        rejected.append((prefix + digits, kind))
    accepted[f"long{base}"] = (prefix + "0" * 65536 + format(2**63 - 1, fmt), 2**63 - 1)
    accepted[f"zero{base}"] = (prefix + "0" * 65536, 0)

with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "input.toml"
    def run(text):
        path.write_text(text, encoding="ascii")
        return subprocess.run([emulator, binary, "convert", str(path), "--as", "toml",
                               "--to", "json", "--strict"], capture_output=True, text=True,
                              timeout=20)
    receipt = hashlib.sha256()
    # One file per key keeps input and memory budget orthogonal to the token checks.
    entries = list(accepted.items())
    rng.shuffle(entries)
    long = [(k, t, v) for k, (t, v) in entries if len(t) > 65536]
    short = [(k, t, v) for k, (t, v) in entries if len(t) <= 65536]
    batches = [short[i:i + 8] for i in range(0, len(short), 8)] + [[case] for case in long]
    for batch in batches:
        r = run("".join(f"{k}={t}\n" for k, t, _ in batch))
        assert r.returncode == 0, ([(k, len(t)) for k, t, _ in batch], r.returncode, r.stderr)
        result = json.loads(r.stdout)
        assert result == {k: v for k, _, v in batch}, (batch[0][0], result)
        assert all(type(n) is int for n in result.values()), result
        receipt.update(json.dumps(result, sort_keys=True).encode())
    for token, kind in rejected:
        r = run(f"v={token}\n")
        diagnostic = r.stderr.lower()
        assert r.returncode != 0 and not r.stdout, (kind, len(token), r)
        if kind == "range":
            assert "does not fit" in diagnostic or "must fit" in diagnostic, (kind, len(token), r.stderr)
        else:
            assert "malformed" in diagnostic and "does not fit" not in diagnostic, (kind, len(token), r.stderr)
    print(json.dumps(dict(accepted_exact=len(accepted), rejected=len(rejected),
                          long_exact=len(long), prefix_zeros=65536,
                          typed_output_sha256=receipt.hexdigest()), sort_keys=True))
