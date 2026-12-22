"""Equal-output CBOR projection tests and optional paired Linux measurements."""
import argparse
import csv
import os
from pathlib import Path
import random
import statistics
import subprocess
import tempfile
import time

from contract import cbor_int, cbor_map, cbor_text, invoke


def chunks(parts):
    return b"\x7f" + b"".join(cbor_text(p) for p in parts) + b"\xff"


def check(exe, path):
    seeded = random.Random(441022)
    cases = 0
    for i in range(64):
        parts = [seeded.choice(["a", "é", "𝄞", "\0"]) * seeded.randint(0, 350)
                 for _ in range(1 + i % 7)]
        value = chunks(parts)
        items = [("target", cbor_int(seeded.randrange(65536))), ("unused", value)]
        good = cbor_map(items)
        malformed = [
            b"\x7f\x61\xc3\x61\xa9\xff",  # valid together, invalid chunks
            b"\x7f\x78\xffshort\xff",      # truncated
            b"\x7f\x41x\xff",              # wrong chunk major
            b"\x7f\x7f\xff\xff",          # nested indefinite chunk
        ]
        fixtures = [(good, "target", True), (good, "unused", True),
                    (good, "absent", True), (good + b"\x00", "target", False)]
        fixtures += [(cbor_map(items[:1] + [("unused", m)]), "target", False)
                     for m in malformed]
        fixtures += [(b"\xbf" + chunks(["tar", "get"]) + value + b"\xff", "target", True),
                     (cbor_map(items + [("target", value)]), "target", True),
                     (cbor_map(items[:1] + [("unused", b"\xc0" + value)]), "target", True),
                     (cbor_map(items[:1] + [("unused", b"\xc1" + value)]), "target", False),
                     (cbor_map(items[:1] + [("arr", b"\x81" + value)]), "target", True)]
        for raw, key, valid in fixtures:
            path.write_bytes(raw)
            a, b = [invoke(exe, "cbor", m, path, key) for m in ("select", "cbor-chunks")]
            assert a.returncode == (0 if valid else 1), (i, key, a.stderr)
            assert (a.returncode, a.stdout, a.stderr) == (b.returncode, b.stdout, b.stderr)
            if not valid:
                assert not b.stdout and b.stderr
            elif key != "absent":
                assert b.stdout
            cases += 1
    for n in (0, 255, 256, 257, 700):
        path.write_bytes(cbor_map([("target", cbor_int(875)), ("unused", chunks(["a" * n]))]))
        a, b = [invoke(exe, "cbor", m, path, "target") for m in
                ("select-256", "cbor-chunks-256")]
        assert a.returncode == (0 if n < 256 else 1)
        assert (a.returncode, a.stdout, a.stderr) == (b.returncode, b.stdout, b.stderr)
        cases += 1
    print(f"{cases} exact CBOR projection pairs")


def measure(exe, path, output):
    with open(output, "w", newline="") as out:
        writer = csv.writer(out, lineterminator="\n")
        writer.writerow(("seed", "cohort", "round", "lane", "wall_ns", "cpu_s", "rss_kib",
                         "scratch_bytes"))
        for seed in (832561, 57417):
            rng = random.Random(seed)
            for cohort in ("skipped", "selected", "definite", "small"):
                medians = []
                for rep in range(-1, 23):
                    if cohort == "small":
                        v = chunks(["é", "three", ""])
                    else:
                        parts = ["".join(rng.choices("aéğ𝄞", k=2048)) for _ in range(127)]
                        v = chunks(parts) if cohort != "definite" else b""
                        if cohort == "definite":
                            # One definite unrelated value; chunked text is not eligible.
                            raw = "".join(parts).encode()
                            v = b"\x7a" + len(raw).to_bytes(4, "big") + raw
                    field = "payload" if cohort == "selected" else "target"
                    path.write_bytes(cbor_map([("payload", v),
                                               ("target", cbor_int(rng.randrange(65536)))]))
                    modes = ["select", "select-AA", "cbor-chunks"]
                    ref = {}
                    for mode in ("select", "cbor-chunks"):
                        b = subprocess.run([exe, "cbor", mode, path, field], capture_output=True,
                                           env={**os.environ, "CF_MODE_STATS": "1"}, check=True)
                        ref[mode] = (b.stdout, int(b.stderr.split()[1]))
                    assert ref["select"][0] == ref["cbor-chunks"][0] and ref["select"][0]
                    if rep < 0:
                        continue
                    rng.shuffle(modes)
                    cpu = {}
                    for lane in modes:
                        mode = lane.removesuffix("-AA")
                        start = time.perf_counter_ns()
                        with subprocess.Popen([exe, "cbor", mode, path, field],
                                              stdout=subprocess.DEVNULL) as proc:
                            _, status, usage = os.wait4(proc.pid, 0)
                            proc.returncode = os.waitstatus_to_exitcode(status)
                            assert proc.returncode == 0
                            cpu[lane] = usage.ru_utime + usage.ru_stime
                        writer.writerow((seed, cohort, rep, lane, time.perf_counter_ns() - start,
                                         cpu[lane], usage.ru_maxrss, ref[mode][1]))
                    medians.append([cpu[k] for k in ("select", "select-AA", "cbor-chunks")])
                print(seed, cohort, [round(statistics.median(v)*1000,3) for v in zip(*medians)],
                      [ref[k][1] for k in ("select", "cbor-chunks")])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("exe")
    parser.add_argument("--csv")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        temp = Path(work) / "fixture"
        check(args.exe, temp)
        if args.csv:
            measure(args.exe, temp, args.csv)
