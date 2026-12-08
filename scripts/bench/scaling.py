"""Report ConfigForge benchmark scaling and per-byte outliers."""

import argparse
import json
import re
import sys
from collections import defaultdict
from fractions import Fraction
from pathlib import Path
from statistics import median

NAME = re.compile(r"[a-z0-9][a-z0-9_-]*")


def cell_name(value):
    return isinstance(value, str) and NAME.fullmatch(value)


def load(path):
    data = json.loads(path.read_text(encoding="utf-8"))
    if (
        not isinstance(data, dict)
        or type(data.get("schema")) is not int
        or data["schema"] != 1
        or not isinstance(data.get("cells"), list)
    ):
        raise ValueError("expected schema 1 with a cells list")
    speeds, counts = defaultdict(dict), defaultdict(dict)
    for cell in data["cells"]:
        if not isinstance(cell, dict):
            raise TypeError("a cell must be an object")
        mode = cell.get("mode")
        if cell.get("lib") != "configforge" or mode not in ("speed", "count"):
            continue
        fmt, doc, size = (cell.get(k) for k in ("format", "doc", "size_mib"))
        if (
            not cell_name(fmt)
            or not cell_name(doc)
            or type(size) is not int
            or size <= 0
        ):
            raise ValueError("invalid format, document, or size")
        if cell.get("accepted") is False:
            continue
        if mode == "speed":
            rate = cell.get("mib_s")
            if rate is None or size not in (1, 256):
                continue
            if type(rate) not in (int, float) or not 0 < rate < float("inf"):
                raise ValueError("invalid mib_s")
            rows, key, value = speeds[fmt, doc], size, Fraction(str(rate))
        else:
            instructions, size_bytes = cell.get("instructions"), cell.get("bytes")
            if instructions is None:
                continue
            if type(instructions) is not int or instructions <= 0:
                raise ValueError("invalid instruction count")
            if type(size_bytes) is not int or size_bytes <= 0:
                raise ValueError("invalid measured bytes")
            rows, key, value = (
                counts[doc, size],
                fmt,
                Fraction(instructions, size_bytes),
            )
        if key in rows:
            raise ValueError(f"duplicate {mode} cell for {fmt}/{doc}/{size}")
        rows[key] = value
    return speeds, counts


def flags(speeds, counts):
    for (fmt, doc), values in sorted(speeds.items()):
        if 1 in values and 256 in values:
            old, new = values[1], values[256]
            if new / old < Fraction(7, 10):
                line = f"{float(old):g} -> {float(new):g} MiB/s, {float(new / old):.3f}"
                yield f"{fmt}/{doc}", "size", line
    for (doc, size), values in sorted(counts.items()):
        if len(values) < 3:
            continue
        for fmt, value in sorted(values.items()):
            peers = {key: v for key, v in values.items() if key != fmt}
            base = median(peers.values())
            ratio = value / base
            if ratio >= 5:
                line = (
                    f"{float(value):.3f} instr/byte against a median of {float(base):.3f}"
                    f" over {', '.join(sorted(peers))} at {size} MiB, {float(ratio):.2f}x"
                )
                yield f"{fmt}/{doc}", "per-byte", line


def expected(path):
    known = set()
    if path is None:
        return known
    for n, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split(maxsplit=2)
        names = parts[0].split("/")
        if (
            len(parts) != 3
            or parts[1] not in ("size", "per-byte")
            or len(names) != 2
            or not all(cell_name(name) for name in names)
        ):
            raise ValueError(f"line {n}: expected <format>/<doc> <rule> <reason>")
        key = (parts[0], parts[1])
        if key in known:
            raise ValueError(f"line {n}: duplicate expected finding")
        known.add(key)
    return known


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("results", type=Path)
    parser.add_argument("--expected", type=Path)
    args = parser.parse_args(argv)
    path = args.results
    try:
        found = list(flags(*load(path)))
        path = args.expected
        known = expected(path)
    except (OSError, TypeError, ValueError, OverflowError) as exc:
        print(f"scaling: {path}: {exc}", file=sys.stderr)
        return 2
    for cell, rule, detail in found:
        print(f"scaling: {cell}: {rule} {detail}")
    return int(any((cell, rule) not in known for cell, rule, _ in found))


if __name__ == "__main__":
    sys.exit(main())
