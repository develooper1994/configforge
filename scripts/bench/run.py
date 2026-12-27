#!/usr/bin/env python3
"""The driver of the comparison (D-111): runs the cells, writes one JSON file.

    run.py --scope quick|full --build <dir> --cfbench <cf_bench>
           [--docs <dir>] [--sizes 1,16,256] [--reps N] [--out <file>]
           [--flags shipped|bare|native] [--mixed-only] [--hard] [--cold]
    run.py --check touch|probes|write --compare <cfb_compare> --cfbench <cf_bench>
           --work <dir>

`--build` is the bench/compare build directory (cfb_compare, size/size_*), and
`--cfbench` the benchmark that writes the documents (cf_bench --emit-docs). The
documents are made once, here, and every library reads the same files.

`quick` is ConfigForge alone: the `mixed`, `strings-plain`, `strings-escape`,
`whitespace` and `numbers-edge` documents of each format that has them (the
table in bench/compare/documents.json) at 4 MiB in speed (9 reps) and count,
and `mixed` at 1 MiB in speed. `full` is every library and every document (libconfig
reads only `mixed`, converted from JSON by json_to_libconfig.py):
speed and count at 1 MiB, speed at 16 and 256 MiB, memory at 16 MiB, print
speed (`write`, P-11, D-167) of the JSON adapters that have a writer on
`mixed`, `strings-plain`, `strings-escape` and `numbers-edge` at 16 MiB, the
size rows once, the probes once, the whole libraries once (D-281). A `write` cell says whether what was written
is the document it was given (`exact`, by Python's json.load).

The result, schema version 1:

    {"schema": 1, "kind": "quick"|"full", "commit": "<40 hex>",
     "committed_at": "<UTC>", "run_id": "<n>", "machine": {...},
     "compiler": {"id", "version", "flags"}, "libraries": [{name, version,
     commit}], "cells": [{lib, format, doc, size_mib, mode, ...}],
     "sizes": [{lib, bytes_added}], "probes": [...],
     "whole": [{lib, load_us, lookup_ns, peak_kib, bytes_added}]}

Python 3 standard library only.
"""

import argparse
import datetime
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import tempfile

import hard

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
COMPARE = os.path.join(ROOT, "bench", "compare")

QUICK_DOCS = ["mixed", "strings-plain", "strings-escape", "whitespace", "numbers-edge"]
# The formats that have `records` alone (D-149): counted for the gate, and in the
# page's own table timed by `cf_bench docs`.
ALONE = ["ubjson", "smile", "bencode", "bplist", "ion", "avro",
         "hcl", "hocon", "kdl", "plist"]
# The formats that the gate counts by `records` alone.
BY_RECORDS = ["msgpack", "bson"] + ALONE
WRITE_DOCS = ["mixed", "strings-plain", "strings-escape", "numbers-edge"]
SKIP_TOUCH = ("invalid-late", "yaml-aliases")  # refused by design, or expanded
COUNTERS = ["containers", "strings", "string_bytes", "numbers", "bools", "nulls"]


def load_json(name):
    with open(os.path.join(COMPARE, name), encoding="utf-8") as f:
        return json.load(f)


def sh(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, check=False, **kw)


def first_line(cmd):
    try:
        r = sh(cmd)
        out = (r.stdout or r.stderr).strip().splitlines()
        return out[0] if out else "unknown"
    except OSError:
        return "unknown"


def utc(ts=None):
    when = (datetime.datetime.now(datetime.timezone.utc) if ts is None
            else datetime.datetime.fromtimestamp(ts, datetime.timezone.utc))
    return when.strftime("%Y-%m-%dT%H:%M:%SZ")


# ---- the documents --------------------------------------------------------

def emit_docs(cfbench, docs, sizes, lookup=False, lookup_only=False, libconfig=()):
    """Writes the documents of `sizes` into `docs`; {file: (bytes, fnv)}. The
    `mixed` document of each size in `libconfig` is converted for libconfig too."""
    os.makedirs(docs, exist_ok=True)
    lines = {}
    for s in sizes:
        cmd = [cfbench, "--emit-docs", docs, "--size", str(s)]
        if lookup and s == 16:
            cmd.append("--lookup-keys")
        if lookup_only:
            cmd.extend(("--only-doc", "mixed"))
        r = sh(cmd)
        if r.returncode != 0:
            sys.exit(f"run: cf_bench --emit-docs failed: {r.stderr.strip()}")
        for ln in r.stdout.splitlines():
            name, n, fnv = ln.split()
            lines[name] = (int(n), fnv)
    if libconfig:
        convert_libconfig(docs, libconfig)
    return lines


def libconfig_sizes(args, adapters, sizes):
    """The sizes whose `mixed` document libconfig will read in this run: none
    for a quick run (ConfigForge only), when libconfig is not chosen or has no
    adapter, and none above its settings.json max_mib. The conversion of a
    256 MiB document is minutes of work no cell would use (#172)."""
    if args.scope == "quick":
        return []
    only = [x for x in (args.only or "").split(",") if x]
    skip = [x for x in (getattr(args, "skip", "") or "").split(",") if x]
    names = [a["adapter"] for a in adapters if a["lib"] == "libconfig"
             and (not only or a["lib"] in only) and a["lib"] not in skip]
    if not names:
        return []
    cap = load_json("settings.json")["libraries"].get("libconfig", {}).get("max_mib")
    return [s for s in sizes if cap is None or s <= cap]


def convert_libconfig(docs, sizes):
    """libconfig reads its own syntax (L-15b): the `mixed` JSON document of each
    size is converted to libconfig-mixed-<size>.cfg beside it, and its lookup
    keys copied without the `null` ones (libconfig has no null)."""
    for s in sizes:
        src = os.path.join(docs, "json-mixed-%d.json" % s)
        if not os.path.exists(src):
            continue
        dst = os.path.join(docs, "libconfig-mixed-%d.cfg" % s)
        # a child process: the converter's peak memory must not be this
        # process's, which every `memory` cell would inherit (ru_maxrss survives exec)
        r = sh([sys.executable, os.path.join(HERE, "json_to_libconfig.py"), src, dst])
        if r.returncode != 0:
            sys.exit("run: json_to_libconfig failed on %s: %s" % (src, r.stderr.strip()))
        if os.path.exists(src + ".keys"):
            with open(src + ".keys", encoding="utf-8", newline="") as f, \
                    open(dst + ".keys", "w", encoding="utf-8", newline="") as g:
                g.writelines(ln for ln in f if not ln.rstrip("\r\n").endswith("\tn"))


def doc_info(file):
    """('json', 'mixed', 16) from 'json-mixed-16.json' or 'json-many-tiny-1.bin'."""
    base = os.path.basename(file)
    stem, ext = base.rsplit(".", 1)
    if stem.startswith("yaml-aliases-"):  # the one document named for its format
        return "yaml", "yaml-aliases", int(stem.split("-")[-1])
    parts = stem.split("-")
    size = int(parts[-1])
    fmt = parts[0] if ext == "bin" else ("libconfig" if ext == "cfg" else ext)
    name = "-".join(parts[1:-1]) if parts[0] == fmt else "-".join(parts[:-1])
    return fmt, name, size


def adapters_of(compare, list_option="--list"):
    r = sh([compare, list_option])
    if r.returncode != 0:
        sys.exit(f"run: cfb_compare {list_option} failed")
    return [json.loads(ln) for ln in r.stdout.splitlines() if ln.strip()]


# ---- cells ----------------------------------------------------------------

def taskset():
    return ["taskset", "-c", "1"] if shutil.which("taskset") else []


def run_json(cmd, timeout=3600):
    r = sh(cmd, timeout=timeout)
    if r.returncode != 0 or not r.stdout.strip():
        return {"failed": (r.stderr or "no output").strip()[-300:]}
    return json.loads(r.stdout.strip().splitlines()[-1])


def instructions(compare, adapter, doc, workdir):
    """Instructions of one parse, from callgrind's summary line, or None."""
    if not shutil.which("valgrind"):
        return None
    out = os.path.join(workdir, "callgrind.out")
    if os.path.exists(out):
        os.remove(out)
    sh(["valgrind", "--tool=callgrind", "--collect-atstart=no",
            "--toggle-collect=cfb_cell", "--callgrind-out-file=" + out,
            compare, "--lib", adapter, "--doc", doc, "--mode", "count"], timeout=7200)
    try:
        with open(out, encoding="utf-8", errors="replace") as f:
            for ln in f:
                if ln.startswith("summary:"):
                    return int(ln.split()[1])
    except OSError:
        pass
    return None


def cell(adapter, fmt, doc, size, mode):
    return {"lib": adapter, "format": fmt, "doc": doc, "size_mib": size, "mode": mode}


def same_json(a, b):
    """Compare JSON in a child so later memory cells start with a clean peak."""
    # Decoding two large documents raises this process's resident set. A
    # later comparator can inherit that peak across exec, hiding its growth.
    cmd = [sys.executable, os.path.join(HERE, "run.py"), "--same-json", str(a), str(b)]
    return sh(cmd).returncode == 0


def compare_json_values(a, b):
    """Whether the JSON files at paths a and b hold equal values (Python's ==)."""
    try:
        with open(a, encoding="utf-8") as fa, open(b, encoding="utf-8") as fb:
            return json.load(fa) == json.load(fb)
    except (OSError, ValueError, RecursionError, MemoryError):
        return False


def run_cells(args, compare, docs, adapters, kind, lookup_adapters=(), lookup_only=False,
              write_adapters=()):
    cells = []
    work = tempfile.mkdtemp(prefix="cfb-run-")
    files = sorted(f for f in os.listdir(docs) if not f.endswith((".idx", ".keys")))
    sizes = [int(s) for s in args.sizes.split(",")]
    caps = {}
    for lib in load_json("settings.json")["libraries"].values():
        for name in lib["adapters"]:
            if lib.get("max_mib"):
                caps[name] = lib["max_mib"]
    told = set()
    for f in files:
        fmt, name, size = doc_info(f)
        if lookup_only and (size != 16 or name != "mixed"):
            continue
        if size not in sizes and not (size == 1 and name == "yaml-aliases"):
            continue
        if kind == "quick":
            if fmt in BY_RECORDS:
                ok = size == 4 and name == "records"
            else:
                ok = (size == 4 and name in QUICK_DOCS) or (size == 1 and name == "mixed")
            if not ok:
                continue
        elif args.mixed_only and name != "mixed":
            continue
        if getattr(args, "hard", False) and (fmt, name) not in hard.names():
            continue
        if fmt in ALONE and size > 16:
            continue
        path = os.path.join(docs, f)
        for ad in adapters:
            if ad["format"] != fmt:
                continue
            if kind == "quick" and ad["adapter"] != "configforge":
                continue
            if args.only and ad["lib"] not in args.only.split(","):
                continue
            if getattr(args, "skip", "") and ad["lib"] in args.skip.split(","):
                continue
            if ad["adapter"] in caps and size > caps[ad["adapter"]]:
                if (ad["adapter"], size) not in told:
                    told.add((ad["adapter"], size))
                    sys.stderr.write("run: %s is not run at %d MiB: settings.json max_mib is %d\n"
                                     % (ad["adapter"], size, caps[ad["adapter"]]))
                continue
            modes = []
            if kind == "quick":
                if fmt in BY_RECORDS:
                    modes = ["count"]
                elif size == 4:
                    modes = ["speed", "count"]
                else:
                    modes = ["speed"]
            else:
                if size == 1:
                    modes = ["speed", "count"]
                else:
                    modes = ["speed"]
                if size == 16:
                    modes.append("memory")
                if args.cold and size == 256 and name == "mixed":
                    modes.append("cold")
            if args.mixed_only:
                modes = [m for m in modes if m in ("speed", "cold")]
            if (kind == "full" and size == 16 and name == "mixed"
                    and (ad["adapter"], fmt) in lookup_adapters):
                modes.append("lookup")
            if (kind == "full" and size == 16 and name in WRITE_DOCS
                    and (ad["adapter"], fmt) in write_adapters):
                modes.append("write")
            if lookup_only:
                modes = [mode for mode in modes if mode == "lookup"]
            for mode in modes:
                c = cell(ad["adapter"], fmt, name, size, mode)
                if mode == "speed" or mode == "cold":
                    reps = args.reps or (3 if size >= 256 else 9)
                    cmd = taskset() + [compare, "--lib", ad["adapter"], "--doc", path,
                                       "--mode", "speed", "--reps", str(reps)]
                    if mode == "cold":
                        cmd.append("--cold")
                    c.update(run_json(cmd))
                elif mode == "count":
                    j = run_json([compare, "--lib", ad["adapter"], "--doc", path, "--mode", "count"])
                    c.update(j)
                    c["instructions"] = instructions(compare, ad["adapter"], path, work)
                elif mode == "memory":
                    c.update(run_json([compare, "--lib", ad["adapter"], "--doc", path, "--mode", "memory"]))
                elif mode == "write":
                    dump = os.path.join(work, "dump.json")
                    cmd = taskset() + [compare, "--lib", ad["adapter"], "--doc", path,
                                       "--mode", "write", "--reps",
                                       str(args.reps or (3 if size >= 256 else 9)),
                                       "--dump", dump]
                    c.update(run_json(cmd))
                    if c.get("accepted") is True:
                        c["exact"] = same_json(dump, path)
                    if os.path.exists(dump):
                        os.remove(dump)
                elif mode == "lookup":
                    cmd = [compare, "--lib", ad["adapter"], "--doc", path, "--mode", "lookup",
                           "--keys", path + ".keys", "--reps", str(args.reps or 9)]
                    c.update(run_json(cmd))
                c.pop("strict", None)
                c.update({"lib": ad["adapter"], "format": fmt, "doc": name, "file": f,
                          "size_mib": size, "mode": mode})
                cells.append(c)
                sys.stderr.write("run: %s %s %s %d %s\n" % (ad["adapter"], fmt, name, size, mode))
    shutil.rmtree(work, ignore_errors=True)
    return cells


def size_rows(build):
    """Bytes each program adds over the one with an empty adapter."""
    d = os.path.join(build, "size")
    empty = os.path.join(d, "size_empty")
    if not os.path.exists(empty):
        return []
    base = os.path.getsize(empty)
    rows = []
    for f in sorted(os.listdir(d)):
        p = os.path.join(d, f)
        if f.startswith("size_") and f != "size_empty" and os.path.isfile(p) and os.access(p, os.X_OK):
            rows.append({"lib": f[len("size_"):], "bytes_added": os.path.getsize(p) - base})
    return rows


def whole_rows(build):
    """The small program with each configuration library, whole (D-281): what one
    load and one lookup take, the peak's growth, and the bytes it adds over the
    program with no library. The programs hold the medians (whole.c)."""
    d = os.path.join(build, "whole")
    try:
        with open(os.path.join(d, "whole.txt"), encoding="utf-8") as f:
            programs = [ln.split() for ln in f if ln.strip()]
    except OSError:
        return []
    base = os.path.getsize(os.path.join(d, "whole_empty"))
    # Not the runner's own variables, whose number differs from one to the next.
    env = ["env", "-i"] + ["VARIABLE_%d=a value of it" % i for i in range(40)] + [
        "WHOLE_SERVER__PORT=9000", "WHOLE_LOG__LEVEL=debug",
        "WHOLE_CACHE__ENABLED=false", "WHOLE_DATABASE__BACKOFF=3.5"]
    options = ["--server.port=9001", "--cache.policy=least used"]
    rows = []
    for lib, name in programs:
        program = os.path.join(d, "whole_" + lib)
        settings = os.path.join(COMPARE, "whole", name)
        row = {"lib": lib}
        row.update(run_json(taskset() + env + [program, "--time", settings] + options))
        row.update(run_json(env + [program, "--peak", settings] + options))
        row["bytes_added"] = os.path.getsize(program) - base
        rows.append(row)
        sys.stderr.write("run: whole %s\n" % lib)
    return rows


def probes(compare):
    r = sh([compare, "--mode", "probe"])
    return [ln for ln in r.stdout.splitlines() if ln.strip()]


# ---- the machine, the compiler, the libraries ----------------------------

def machine():
    cpu = "unknown"
    try:
        with open("/proc/cpuinfo", encoding="utf-8") as f:
            for ln in f:
                if ln.startswith("model name"):
                    cpu = ln.split(":", 1)[1].strip()
                    break
    except OSError:
        pass
    gov = "unknown"
    try:
        with open("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor", encoding="utf-8") as f:
            gov = f.read().strip()
    except OSError:
        pass
    return {
        "uname": f"{platform.system()} {platform.release()}",
        "cpu": cpu,
        "cpus": os.cpu_count(),
        "libc": first_line(["ldd", "--version"]),
        "image_os": os.environ.get("ImageOS", "unknown"),
        "image_version": os.environ.get("ImageVersion", "unknown"),
        "governor": gov,
    }


def compiler_info(build, flags):
    cc = "c++"
    try:
        with open(os.path.join(build, "CMakeCache.txt"), encoding="utf-8") as f:
            for ln in f:
                if ln.startswith("CMAKE_CXX_COMPILER:"):
                    cc = ln.split("=", 1)[1].strip()
    except OSError:
        pass
    line = first_line([cc, "--version"])
    ident = "clang" if "clang" in line.lower() else "gcc"
    return {"id": ident, "version": line, "flags": flags}


def libraries(adapters):
    """The pinned versions, from bench/compare/libraries.cmake."""
    with open(os.path.join(COMPARE, "libraries.cmake"), encoding="utf-8") as f:
        text = f.read()
    pins = {}
    for m in re.finditer(r'set\(LIB_(\w+?)_(TAG|COMMIT)\s+"([^"]*)"\)', text):
        pins.setdefault(m.group(1), {})[m.group(2)] = m.group(3)
    seen = {}
    for a in adapters:
        lib = a["lib"]
        if lib in seen:
            continue
        p = pins.get(lib, {})
        seen[lib] = {"name": lib, "version": a["version"], "commit": p.get("COMMIT", "")}
    return list(seen.values())


def git(*a):
    r = sh(["git", "-C", ROOT] + list(a))
    return r.stdout.strip()


# ---- the checks ctest runs ------------------------------------------------

def check_touch(compare, cfbench, work):
    """Every adapter of a format gives ConfigForge's counters on every 1 MiB
    document it can read (bench.touch)."""
    docs = os.path.join(work, "docs1")
    adapters = adapters_of(compare)
    # libconfig's counters are checked against the JSON twin: it opts in
    emit_docs(cfbench, docs, [1],
              libconfig=[1] if any(a["lib"] == "libconfig" for a in adapters) else [])
    settings = load_json("settings.json")["libraries"]
    bad = 0
    for f in sorted(os.listdir(docs)):
        if f.endswith(".idx"):
            continue
        fmt, name, _size = doc_info(f)
        if name in SKIP_TOUCH:
            continue
        path = os.path.join(docs, f)
        got = {}
        for ad in adapters:
            if ad["format"] != fmt:
                continue
            j = run_json([compare, "--lib", ad["adapter"], "--doc", path, "--mode", "count"])
            if "touch" not in j:
                print("bench.touch: {} on {}: {}".format(ad["adapter"], f, j.get("failed")))
                bad += 1
                continue
            got[ad["adapter"]] = (ad, j)
        ref = got.get("configforge")
        if fmt == "libconfig":  # the JSON document's counters, the nulls dropped
            twin = os.path.join(docs, "json-%s-1.json" % name)
            j = run_json([compare, "--lib", "configforge", "--doc", twin, "--mode", "count"])
            ref = (None, j) if "touch" in j else None
        if ref is None:
            continue
        if not ref[1]["accepted"]:
            print(f"bench.touch: ConfigForge refuses {f}")
            bad += 1
            continue
        for ad, j in got.values():
            if ad["adapter"] == "configforge":
                continue
            st = settings.get(ad["lib"], {})
            refused_ok = any(r["doc"] == name for r in st.get("refuses", []))
            if not j["accepted"]:
                if not refused_ok:
                    print("bench.touch: {} refuses {} and settings.json does not say it may".format(ad["adapter"], f))
                    bad += 1
                continue
            exempt = set()
            for e in st.get("touch_exempt", []):
                if e["doc"] == name:
                    exempt.update(e["counters"])
            for k in COUNTERS:
                if k not in exempt and j["touch"][k] != ref[1]["touch"][k]:
                    print("bench.touch: %s on %s: %s is %d, ConfigForge's is %d"
                          % (ad["adapter"], f, k, j["touch"][k], ref[1]["touch"][k]))
                    bad += 1
                    break
    print("bench.touch: %s" % ("failed" if bad else "ok"))
    return 1 if bad else 0


def check_write(compare, cfbench, work):
    """Every JSON adapter that has a writer writes `json-mixed-1.json` as the
    same JSON (bench.write)."""
    docs = os.path.join(work, "write")  # not docs1: bench.touch may run beside it
    emit_docs(cfbench, docs, [1])
    path = os.path.join(docs, "json-mixed-1.json")
    adapters = [ad for ad in adapters_of(compare, "--list-write") if ad["format"] == "json"]
    bad = 0
    if not adapters:
        print("bench.write: no JSON adapter has a writer")
        bad += 1
    for ad in adapters:
        dump = os.path.join(docs, ad["adapter"] + ".json")
        j = run_json([compare, "--lib", ad["adapter"], "--doc", path, "--mode", "write",
                      "--reps", "1", "--dump", dump])
        if j.get("accepted") is not True:
            print("bench.write: {}: not accepted ({})".format(ad["adapter"], j.get("reason", j.get("failed"))))
            bad += 1
        elif not same_json(dump, path):
            print("bench.write: {}: what it wrote is not the document".format(ad["adapter"]))
            bad += 1
        if os.path.exists(dump):
            os.remove(dump)
    shutil.rmtree(docs, ignore_errors=True)
    print("bench.write: %s" % ("failed" if bad else "ok"))
    return 1 if bad else 0


def check_probes(compare):
    """The probe table equals bench/compare/probes.expected (bench.probes)."""
    have = probes(compare)
    path = os.path.join(COMPARE, "probes.expected")
    with open(path, encoding="utf-8") as f:
        want = [ln.rstrip("\n") for ln in f if ln.strip()]
    if have == want:
        print("bench.probes: ok")
        return 0
    for a, b in zip(have, want):
        if a != b:
            print(f"bench.probes: differs\n  have: {a}\n  want: {b}")
            break
    else:
        print("bench.probes: %d lines, expected %d" % (len(have), len(want)))
    print("If the change is meant: run.py --write-probes --compare <cfb_compare>, read it, commit it.")
    return 1


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--scope", choices=["quick", "full"])
    ap.add_argument("--check", choices=["touch", "probes", "write"])
    ap.add_argument("--write-probes", action="store_true")
    ap.add_argument("--build")
    ap.add_argument("--compare")
    ap.add_argument("--cfbench")
    ap.add_argument("--docs")
    ap.add_argument("--work")
    ap.add_argument("--sizes", default=None)
    ap.add_argument("--reps", type=int, default=0)
    ap.add_argument("--out")
    ap.add_argument("--flags", default="shipped")
    ap.add_argument("--only", default="")
    ap.add_argument("--skip", default="",
                    help="libraries not run, comma separated (the PR lookup check leaves out the slow ones)")
    ap.add_argument("--mixed-only", action="store_true")
    ap.add_argument("--hard", action="store_true",
                    help="only the documents of bench/hard.json (hard.py)")
    ap.add_argument("--lookup-only", action="store_true",
                    help="validate only typed lookup on mixed 16 MiB, without size or probe runs")
    ap.add_argument("--cold", action="store_true")
    ap.add_argument("--keep-docs", action="store_true")
    args = ap.parse_args(argv)
    if args.lookup_only:
        if args.scope != "full" or args.check or args.write_probes or args.cold:
            ap.error("--lookup-only requires --scope full without probe or cold options")
        if args.sizes not in (None, "16"):
            ap.error("--lookup-only uses exactly the mixed 16 MiB documents")
        args.sizes = "16"

    compare = args.compare or (os.path.join(args.build, "cfb_compare") if args.build else None)
    if args.write_probes:
        with open(os.path.join(COMPARE, "probes.expected"), "w", encoding="utf-8", newline="\n") as f:
            f.writelines(ln + "\n" for ln in probes(compare))
        return 0
    if args.check == "probes":
        return check_probes(compare)
    if args.check == "write":
        work = args.work or tempfile.mkdtemp(prefix="cfb-check-")
        return check_write(compare, args.cfbench, work)
    if args.check == "touch":
        work = args.work or tempfile.mkdtemp(prefix="cfb-check-")
        return check_touch(compare, args.cfbench, work)
    if not args.scope or not compare or not args.cfbench:
        ap.print_usage()
        return 2

    adapters = adapters_of(compare)
    build = args.build or os.path.dirname(compare)
    docs = args.docs or tempfile.mkdtemp(prefix="cfb-docs-")
    if args.sizes is None:
        # quick reads 1 and 4 MiB, full 1, 16 and 256 (the module comment).
        args.sizes = "1,4" if args.scope == "quick" else "1,16,256"
    sizes = [int(s) for s in args.sizes.split(",")]
    need = sorted(set(([1, 4] if args.scope == "quick" else sizes) + ([1] if args.scope == "full" else [])))
    if args.lookup_only:
        need = [16]
    emit_docs(args.cfbench, docs, need, lookup=args.scope == "full",
              lookup_only=args.lookup_only,
              libconfig=libconfig_sizes(args, adapters, need))
    lookup_adapters = (
        {(ad["adapter"], ad["format"]) for ad in adapters_of(compare, "--list-lookup")}
        if args.scope == "full" else ()
    )
    write_adapters = (
        {(ad["adapter"], ad["format"]) for ad in adapters_of(compare, "--list-write")}
        if args.scope == "full" and not args.lookup_only else ()
    )

    result = {
        "schema": 1,
        "kind": args.scope,
        "commit": git("rev-parse", "HEAD") or "0" * 40,
        "committed_at": utc(float(git("show", "-s", "--format=%ct", "HEAD") or 0) or None),
        "run_id": os.environ.get("GITHUB_RUN_ID", "0"),
        "machine": machine(),
        "compiler": compiler_info(build, args.flags),
        "libraries": libraries(adapters),
        "cells": run_cells(args, compare, docs, adapters, args.scope, lookup_adapters,
                           lookup_only=args.lookup_only, write_adapters=write_adapters),
    }
    if args.lookup_only:
        result["selection"] = "lookup-only"
    elif args.scope == "full":
        result["sizes"] = size_rows(build)
        result["probes"] = probes(compare)
        result["whole"] = whole_rows(build)
    if not args.keep_docs and not args.docs:
        shutil.rmtree(docs, ignore_errors=True)
    out = args.out or ("results-lookup.json" if args.lookup_only else f"results-{args.scope}.json")
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        json.dump(result, f, indent=1)
        f.write("\n")
    sys.stderr.write("run: wrote %s (%d cells)\n" % (out, len(result["cells"])))
    return 0


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "--same-json":
        sys.exit(0 if compare_json_values(*sys.argv[2:]) else 1)
    sys.exit(main(sys.argv[1:]))
