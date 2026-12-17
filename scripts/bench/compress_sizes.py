#!/usr/bin/env python3
"""Compression measured on this repository's own configuration files (Y-48).

usage: compress_sizes.py --codec <configforge-codec> [--zstd <zstd>] [--root <dir>]

The corpus is `git ls-files` in the root: the names ending .toml, .yaml,
.yml, .json, .ini, .properties or .xml, from 1 byte to 64 KiB, in path
order. For each size class of the text (under 128 bytes, 128 to 1,023,
1,024 to 8,191, 8,192 and more) and for all files, it prints the sum of
the bytes as text, gzip -9, zstd 3, zstd 19, zstd 19 with a dictionary
trained on the other four fifths of the files, CBOR and CBOR with zstd 3,
each with its share of the text. A tool that is missing leaves its
columns "not measured"; the exit status is 0 then too. The same files and
the same tools give the same table.
"""

import argparse
import datetime
import hashlib
import os
import subprocess
import sys
import tempfile
import zlib

SUFFIXES = (".toml", ".yaml", ".yml", ".json", ".ini", ".properties", ".xml")
LARGEST = 64 * 1024
CLASSES = ("under 128", "128 to 1,023", "1,024 to 8,191", "8,192 and more")
FOLDS = 5
DICT_SIZE = 4096


def corpus(root, listing=None):
    """[(path, bytes)] of the tracked configuration files, in path order."""
    if listing is None:
        done = subprocess.run(
            ["git", "ls-files", "-z"], cwd=root, capture_output=True, check=True
        )
        listing = os.fsdecode(done.stdout).split("\0")
    files = []
    for path in sorted(listing):
        if not path.endswith(SUFFIXES):
            continue
        full = os.path.join(root, path)
        if os.path.islink(full) or not os.path.isfile(full):
            continue
        with open(full, "rb") as handle:
            data = handle.read(LARGEST + 1)
        if 1 <= len(data) <= LARGEST:
            files.append((path, data))
    return files


def size_class(n):
    return 0 if n < 128 else 1 if n < 1024 else 2 if n < 8192 else 3


def percent(part, whole):
    return "-" if whole == 0 else f"{part * 100.0 / whole:.1f}"


def gzip_size(data):
    """gzip -9 as Python's zlib writes it: the 10-byte header and the trailer."""
    c = zlib.compressobj(9, zlib.DEFLATED, 31)
    return len(c.compress(data) + c.flush())


def run_size(command):
    """The length of a command's standard output, or None when it fails."""
    try:
        done = subprocess.run(command, capture_output=True, check=False, timeout=30)
    except (OSError, subprocess.TimeoutExpired):
        return None
    return len(done.stdout) if done.returncode == 0 else None


def zstd_size(zstd, path, level, dictionary=None):
    command = [zstd, f"-{level}", "-q", "-c"]
    if dictionary is not None:
        command += ["-D", dictionary]
    return run_size(command + [path])


def have_tool(path):
    try:
        done = subprocess.run([path, "--version"], capture_output=True, check=False, timeout=5)
    except (OSError, subprocess.TimeoutExpired):
        return False
    return done.returncode == 0


def fold_files(files, fold):
    """Keep path-based folds, but exclude test content from training by bytes."""
    held_out = [(path, data) for i, (path, data) in enumerate(files) if i % FOLDS == fold]
    held_out_bytes = {data for _, data in held_out}
    train = [path for i, (path, data) in enumerate(files)
             if i % FOLDS != fold and data not in held_out_bytes]
    return train, [path for path, _ in held_out]


def dictionary_sizes(zstd, snapshot, files, work):
    """{path: size} of zstd 19 with a dictionary that never saw the file,
    and the refusals of zstd --train, one line a fold that was refused."""
    sizes, refused = {}, []
    for fold in range(FOLDS):
        train, mine = fold_files(files, fold)
        if not mine:
            continue
        if not train:
            refused.append(f"fold {fold}: training refused: no distinct training content")
            continue
        dictionary = os.path.join(work, f"fold{fold}.dict")
        file_list = os.path.join(work, f"fold{fold}.txt")
        with open(file_list, "wb") as handle:
            handle.writelines(os.fsencode(snapshot[name]) + b"\n" for name in train)
        try:
            done = subprocess.run(
                [zstd, "-q", "--train", "--filelist", file_list,
                 f"--maxdict={DICT_SIZE}", "-o", dictionary],
                capture_output=True,
                text=True,
                check=False,
                timeout=120,
            )
        except (OSError, subprocess.TimeoutExpired) as exc:
            refused.append(f"fold {fold}: training refused: {type(exc).__name__}")
            continue
        if done.returncode != 0 or not os.path.exists(dictionary):
            message = (done.stderr or done.stdout).strip().splitlines()
            refused.append(
                "fold {}: training refused: {}".format(fold, message[0] if message else "no message")
            )
            continue
        for path in mine:
            sizes[path] = zstd_size(zstd, snapshot[path], 19, dictionary)
    return sizes, refused


def cbor_bytes(codec, path, work):
    """The file as CBOR, made by configforge-codec, or None when it refuses."""
    out = os.path.join(work, "doc.cbor")
    if os.path.exists(out):
        os.remove(out)
    try:
        done = subprocess.run(
            [codec, "convert", path, "--to", "cbor", "--strict", "--out", out],
            capture_output=True,
            check=False,
            timeout=30,
        )
    except (OSError, subprocess.TimeoutExpired):
        return None
    if done.returncode != 0 or not os.path.exists(out):
        return None
    with open(out, "rb") as handle:
        return handle.read()


def cell(total, text):
    if text == 0:
        return "not measured"
    return f"{total:,} ({percent(total, text)}%)"


def measure(files, zstd, codec, work):
    """One dict a file of every column's size; None where not measured."""
    has_zstd = zstd is not None and have_tool(zstd)
    has_codec = codec is not None and have_tool(codec)
    # Every executable sees the same saved bytes, not a changed working tree.
    snapshot = {}
    if has_zstd or has_codec:
        for i, (path, data) in enumerate(files):
            full = os.path.join(work, f"source-{i}{os.path.splitext(path)[1]}")
            with open(full, "wb") as handle:
                handle.write(data)
            snapshot[path] = full
    dsizes, refused = ({}, [])
    if has_zstd:
        dsizes, refused = dictionary_sizes(zstd, snapshot, files, work)
    rows = []
    for path, data in files:
        full = snapshot.get(path)
        row = {"path": path, "text": len(data), "gzip": gzip_size(data)}
        row["z3"] = zstd_size(zstd, full, 3) if has_zstd else None
        row["z19"] = zstd_size(zstd, full, 19) if has_zstd else None
        row["dict"] = dsizes.get(path) if has_zstd else None
        cbor = cbor_bytes(codec, full, work) if has_codec else None
        row["cbor"] = len(cbor) if cbor is not None else None
        row["cborz"] = None
        if cbor is not None and has_zstd:
            blob = os.path.join(work, "doc.cbor")
            row["cborz"] = zstd_size(zstd, blob, 3)
        rows.append(row)
    return rows, has_zstd, has_codec, refused


def sum_of(rows, key):
    got = [r[key] for r in rows if r[key] is not None]
    return sum(got), len(got)


def table(rows, has_zstd, has_codec):
    lines = [
        "| Class | Files | text | gzip -9 | zstd 3 | zstd 19 | zstd 19 + dict | CBOR | CBOR + zstd 3 |",
        "|---|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    groups = [(CLASSES[c], [r for r in rows if size_class(r["text"]) == c]) for c in range(4)]
    groups = [g for g in groups if g[1]] + [("all", rows)]
    for name, group in groups:
        text = sum(r["text"] for r in group)
        cells = [name, str(len(group)), cell(text, text), cell(sum(r["gzip"] for r in group), text)]
        for key in ("z3", "z19", "dict"):
            if not has_zstd:
                cells.append("not measured: no zstd")
                continue
            total, n = sum_of(group, key)
            part_text = sum(r["text"] for r in group if r[key] is not None)
            c = cell(total, part_text)
            cells.append(c if n == len(group) else f"{c}, {n} of {len(group)} files")
        same = [r for r in group if r["cbor"] is not None]
        for key, needs_zstd in (("cbor", False), ("cborz", True)):
            if not has_codec:
                cells.append("not measured: no codec")
            elif needs_zstd and not has_zstd:
                cells.append("not measured: no zstd")
            else:
                total, n = sum_of(group, key)
                part_text = sum(r["text"] for r in group if r[key] is not None)
                cells.append(f"{cell(total, part_text)}, {n} of {len(group)} files")
        lines.append("| " + " | ".join(cells) + " |")
        cohorts = []
        if 0 < len(same) < len(group):
            cohorts.append(("CBOR", same))
        same_cborz = [r for r in group if r["cborz"] is not None]
        if 0 < len(same_cborz) < len(same):
            cohorts.append(("CBOR + zstd 3", same_cborz))
        for label, same in cohorts:
            text_same = sum(r["text"] for r in same)
            extra = [f"({label}: the same {len(same)} files)", str(len(same)),
                     cell(text_same, text_same), cell(sum(r["gzip"] for r in same), text_same)]
            for key in ("z3", "z19", "dict"):
                if has_zstd:
                    total, n = sum_of(same, key)
                    result = cell(total, sum(r["text"] for r in same if r[key] is not None))
                    extra.append(result if n == len(same) else f"{result}, {n} of {len(same)} files")
                else:
                    extra.append("not measured: no zstd")
            extra += ["", ""]
            lines.append("| " + " | ".join(extra) + " |")
    return lines


def main(argv, listing=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    parser.add_argument("--codec")
    parser.add_argument("--zstd", default="zstd")
    parser.add_argument("--root", default=os.path.dirname(os.path.dirname(os.path.dirname(
        os.path.abspath(__file__)))))
    args = parser.parse_args(argv[1:])
    files = corpus(args.root, listing)
    print("{} files, {:,} bytes (git ls-files: {})".format(
        len(files), sum(len(d) for _, d in files), ", ".join(SUFFIXES)))
    fingerprint = hashlib.sha256()
    for path, data in files:
        fingerprint.update(os.fsencode(path) + b"\0")
        fingerprint.update(hashlib.sha256(data).digest())
    print(f"Corpus SHA-256: {fingerprint.hexdigest()}")
    print()
    with tempfile.TemporaryDirectory() as work:
        rows, has_zstd, has_codec, refused = measure(files, args.zstd, args.codec, work)
    for line in table(rows, has_zstd, has_codec):
        print(line)
    print()
    for line in refused:
        print(line)
    version = "no zstd"
    if has_zstd:
        done = subprocess.run([args.zstd, "--version"], capture_output=True, text=True, check=False, timeout=5)
        version = done.stdout.strip().splitlines()[0] if done.stdout.strip() else "zstd"
    print("Dictionary bytes are excluded. CBOR is a format conversion, not lossless text compression.")
    print(f"zstd: {version}; zlib: {zlib.ZLIB_RUNTIME_VERSION}; day: {datetime.datetime.now(datetime.timezone.utc).date().isoformat()}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
