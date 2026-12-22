"""Test exact TLV selection parity; optionally collect paired Linux timings."""
import argparse
import csv
import os
import random
import statistics
import subprocess
import tempfile
import time
from pathlib import Path

from contract import events, invoke, tlv


def check(exe, path):
    cases = 0
    for order, fmt in (("little", "tlv-le"), ("big", "tlv-be")):
        rng = random.Random(384928)

        def n(value):
            return value.to_bytes(2, order)

        directed = [
            ([(1, n(0)), (4, b"\x01\x02")], "target"),
            ([(1, n(65535)), (1, n(7)), (1, n(42))], "target"),
            ([(4, b"\x01\x02")], "other"),
            ([(3, b"\x01")], "flag"),
            ([(2, b"ab"), (2, b"c")], "noise"),
            ([(1, n(7)), (3, b"\x00")], "absent"),
        ]
        for i in range(40):
            v = rng.randrange(65536)
            noise = [(2, b"a" * rng.randrange(1024))] * (i + 1)
            directed.append((noise + [(1, n(v))] * (1 + i % 3), "target"))
        for fields, key in directed:
            good = tlv(order, fields)
            variants = [(good, True),
                        (good + tlv(order, [(3, b"\x02")]), False),
                        (good + tlv(order, [(99, b"a")]), False),
                        (good + tlv(order, [(4, b"\xff")]), False),
                        (good + tlv(order, [(2, b"x\x00y")]), False),
                        (good + b"\x01", False)]
            for data, valid in variants:
                path.write_bytes(data)
                a, b = (invoke(exe, fmt, mode, path, key) for mode in ("select", "tlv-slot"))
                assert a.returncode == (0 if valid else 1), (fmt, key, a.stderr)
                assert (a.returncode, a.stdout, a.stderr) == (b.returncode, b.stdout, b.stderr)
                if not valid:
                    assert b.stdout == b"" and b.stderr
                elif key != "absent":
                    assert all(e[1] == key.encode() for e, _ in events(b.stdout)) and b.stdout
                cases += 1
    path.write_bytes(b"target=7\n")
    wrong_format = invoke(exe, "toml", "tlv-slot", path, "target")
    assert (wrong_format.returncode, wrong_format.stdout, wrong_format.stderr) == (2, b"", b"")
    print(f"{cases} exact paired TLV cases; excluded non-TLV route")


def measure(exe, path, csv_path, seed, pairs):
    rng = random.Random(seed)
    with open(csv_path, "w", newline="") as fp:
        writer = csv.writer(fp)
        writer.writerow(("seed", "endian", "cohort", "round", "lane", "wall_ns", "cpu_s", "rss_kib",
                         "workspace", "scratch", "arena", "slot_bytes", "index_bytes"))
        for order, fmt in (("little", "tlv-le"), ("big", "tlv-be")):
            for cohort, count, width, hits in (("tiny", 1, 8, 1), ("many", 24000, 1, 1),
                                                ("large-text", 256, 2048, 1),
                                                ("dupes", 24000, 1, 16)):
                speeds = []
                for rep in range(-1, pairs):
                    raw = bytes(rng.choices(b"abcdef0123456789", k=width))
                    selected = [(1, rng.randrange(65536).to_bytes(2, order)) for _ in range(hits)]
                    path.write_bytes(tlv(order, [(2, raw)] * (count // 2) + selected
                                         + [(2, raw)] * (count - count // 2)))
                    modes = ("select", "select-AA", "tlv-slot")
                    stats = {}
                    for mode in ("select", "tlv-slot"):
                        b = subprocess.run([exe, fmt, mode, path, "target"], capture_output=True,
                                           env={**os.environ, "CF_MODE_STATS": "1"}, check=True)
                        stats[mode] = (b.stdout, tuple(map(int, b.stderr.split())))
                    assert stats["select"][0] == stats["tlv-slot"][0]
                    if rep < 0:
                        continue
                    runs = list(modes)
                    rng.shuffle(runs)
                    cpu = {}
                    for lane in runs:
                        mode = lane.removesuffix("-AA")
                        start = time.perf_counter_ns()
                        with subprocess.Popen([exe, fmt, mode, path, "target"],
                                              stdout=subprocess.DEVNULL) as proc:
                            _, status, usage = os.wait4(proc.pid, 0)
                            proc.returncode = os.waitstatus_to_exitcode(status)
                            assert proc.returncode == 0
                            cpu[lane] = usage.ru_utime + usage.ru_stime
                        writer.writerow((seed, order, cohort, rep, lane, time.perf_counter_ns() - start,
                                         cpu[lane],
                                         usage.ru_maxrss, *stats[mode][1]))
                    speeds.append([cpu[lane] for lane in modes])
                base, aa, slot = map(statistics.median, zip(*speeds))
                print(order, cohort, f"CPU ms {base * 1000:.3f}/{aa * 1000:.3f}/{slot * 1000:.3f}",
                      "owned arena+slot",
                      sum(stats["select"][1][2:4]), sum(stats["tlv-slot"][1][2:4]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("executable")
    parser.add_argument("--csv")
    parser.add_argument("--seed", type=int, default=706124)
    parser.add_argument("--pairs", type=int, default=23)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        temp = Path(directory) / "input"
        check(args.executable, temp)
        if args.csv:
            measure(args.executable, temp, args.csv, args.seed, args.pairs)
