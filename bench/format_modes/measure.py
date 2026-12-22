"""Linux process-level CPU, wall and peak RSS; one output contract per row."""
import argparse
import csv
import os
import random
import subprocess
import tempfile
import time
from pathlib import Path

from contract import cbor_int, cbor_map, cbor_text, events, invoke, tlv


def cohorts(rng, size):
    noise = "".join(rng.choices("abcdef0123456789", k=size))
    value = rng.randrange(1, 65536)
    # Many irrelevant members followed by one selected field. Root shape is
    # intentionally not universal: use natural native syntax for each codec.
    blocks = [noise[i:i + 2048] for i in range(0, size, 2048)]
    yield "toml", ("".join(f'k{i}="{s}"\n' for i, s in enumerate(blocks))
                   + f"target={value}\n").encode()
    yield "yaml", ("".join(f'k{i}: "{s}"\n' for i, s in enumerate(blocks))
                   + f"target: {value}\n").encode()
    yield "xml", ("<doc>" + "".join(f"<k{i}>{s}</k{i}>" for i, s in enumerate(blocks))
                  + f"<target>{value}</target></doc>").encode()
    yield "ini", ("[net]\n" + "".join(f"k{i}={s}\n" for i, s in enumerate(blocks))
                  + f"target={value}\n").encode()
    # Properties supplies a fixed logical-line limit; make more records.
    yield "properties", ("".join(f"k{i // 512}={noise[i:i + 512]}\n"
                                  for i in range(0, size, 512))
                         + f"target={value}\n").encode()
    yield "json5", ("{" + "".join(f'k{i}:"{s}",' for i, s in enumerate(blocks))
                    + f"target:{value},}}").encode()
    yield "cbor", cbor_map([("noise", b"\x7f" + b"".join(cbor_text(s) for s in blocks) + b"\xff"),
                            ("target", cbor_int(value))])
    yield "tlv-be", tlv("big", [(2, b[:65535].encode()) for b in blocks] +
                        [(1, value.to_bytes(2, "big"))])


def main():
    args = argparse.ArgumentParser()
    args.add_argument("exe")
    args.add_argument("csv_path")
    args.add_argument("--size", type=int, default=524288)
    args.add_argument("--pairs", type=int, default=9)
    args.add_argument("--seed", type=int, default=20261216)
    a = args.parse_args()
    rng = random.Random(a.seed)
    exe = str(Path(a.exe).resolve())
    with tempfile.TemporaryDirectory() as d, Path(a.csv_path).open("w", newline="") as out:
        data = Path(d) / "input"
        table = csv.writer(out)
        table.writerow(("seed", "config", "format", "fixture_bytes", "round", "mode",
                        "wall_ns", "cpu_seconds", "rss_kib", "workspace_bytes",
                        "text_scratch_bytes", "result_arena_bytes", "event_slots_bytes",
                        "occurrence_bytes"))
        for run in range(-1, a.pairs):
            for fmt, payload in cohorts(rng, a.size):
                data.write_bytes(payload)
                modes = ["dom-find", "sax-find", "select", "index", "select-AA"]
                ref = invoke(exe, fmt, "sax", data, "target")
                assert ref.returncode == 0, (fmt, ref.stderr)
                selected = b"".join(line for e, line in events(ref.stdout)
                                    if e[:2] == (2, b"target"))
                assert selected, fmt
                buffers = {}
                for mode in modes[:-1]:
                    result = subprocess.run([exe, fmt, mode, data, "target"], capture_output=True,
                                            env={**os.environ, "CF_MODE_STATS": "1"}, check=True)
                    assert result.stdout == selected, (fmt, mode, result.stderr)
                    buffers[mode] = [int(x) for x in result.stderr.split()]
                    assert len(buffers[mode]) == 5
                if run < 0:
                    continue  # warm the filesystem and loader; each run is a fresh process
                rng.shuffle(modes)
                for mode in modes:
                    before = time.perf_counter_ns()
                    with subprocess.Popen([exe, fmt, mode.removesuffix("-AA"), data, "target"],
                                          stdout=subprocess.DEVNULL) as proc:
                        _, status, usage = os.wait4(proc.pid, 0)
                        proc.returncode = os.waitstatus_to_exitcode(status)
                        assert proc.returncode == 0, (fmt, mode, proc.returncode)
                    wall = time.perf_counter_ns() - before
                    table.writerow((a.seed, "full-validation", fmt, len(payload), run, mode,
                                   wall, usage.ru_utime + usage.ru_stime, usage.ru_maxrss,
                                    *buffers[mode.removesuffix("-AA")]))


if __name__ == "__main__":
    main()
