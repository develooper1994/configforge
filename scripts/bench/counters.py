#!/usr/bin/env python3
"""Why a reader is slow on a document: the processor's counters, beside a rival or
beside the build before.

    python scripts/bench/counters.py --check
    python scripts/bench/counters.py --exe build-cfb/cfb_compare
        --lib configforge,simdjson-ondemand --doc json-whitespace-4.json
    python scripts/bench/counters.py --exe old/cfb_compare --exe new/cfb_compare
        --doc json-whitespace-4.json --doc json-records-4.json

The executables are bench/compare's (docs/Performance.md, "Why a document is slow").
Every round runs each case once, one after the other and on one processor, so that a
change of the machine's speed meets all of them. For each document it prints

  - the speed, and for each byte the cycles and the instructions, instructions a cycle,
    and for 1000 bytes the branches guessed wrong and the L1 data misses;
  - the functions with the most cycles, and those with the most wrong guesses;
  - for two executables, a verdict: "faster" or "slower" only when the median of the
    rounds' ratios passes --least and nine rounds of ten agree, else "not proven".

A machine without hardware counters (most virtual ones) still gives the speed, the
verdict and the functions by time; the wrong guesses are then valgrind's model of
them, and the page says so. --check says what this machine can do and what would
disturb a measurement. Linux only. Exit 0, 1 when a case did not run, 2 for a wrong
command line; a verdict never changes it.
"""

import argparse
import glob
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

# Two runs, so that no group is larger than the counters a processor has free.
GROUPS = (
    ("cycles", "instructions", "branches", "branch-misses"),
    ("cycles", "L1-dcache-loads", "L1-dcache-load-misses", "cache-misses"),
)
AGREE = 0.9


def read(path):
    try:
        return Path(path).read_text(encoding="utf-8").strip()
    except OSError:
        return ""


def find_perf():
    """perf, or the one of another kernel's package: the counting is the same."""
    found = [shutil.which("perf"), *sorted(glob.glob("/usr/lib/linux-tools*/*/perf"))]
    for exe in found:
        if not exe:
            continue
        r = subprocess.run([exe, "--version"], capture_output=True, check=False)
        if r.returncode == 0:
            return exe
    return None


def parse_stat(text):
    """perf stat -x, by event: None for one not counted. A processor with two kinds of
    core names an event for each, cpu_core/cycles/u; those that counted are added."""
    out = {}
    for line in text.splitlines():
        cells = line.split(",")
        if len(cells) < 3 or line.startswith("#"):
            continue
        name = re.sub(r"^cpu_\w+/(.*)/u?$", r"\1", cells[2])
        name = re.sub(r":u$", "", name)
        try:
            out[name] = (out.get(name) or 0) + int(cells[0])
        except ValueError:
            out.setdefault(name, None)
    return out


def parse_report(text):
    """(share, function) of perf report --stdio --sort symbol."""
    rows = re.findall(
        r"^\s*([0-9.]+)%\s+\[.\]\s+(.+?)(?:\s+-)*\s*$", text, re.MULTILINE
    )
    return [(float(share), short(name)) for share, name in rows]


def short(name):
    """A C++ name without its arguments, its templates' and its namespaces."""
    name = name.replace("(anonymous namespace)::", "")
    while re.search(r"<[^<>]*>", name):
        name = re.sub(r"<[^<>]*>", "", name)
    return re.sub(r"\(.*", "", name).split(" ")[-1].split("::")[-1] or name


def parse_annotate(text, event):
    """(share, function) of one event of callgrind_annotate."""
    order = re.search(r"^Events shown:\s*(.*)$", text, re.MULTILINE)
    names = order.group(1).split() if order else []
    if event not in names:
        return []
    rows = {}
    for line in text.splitlines():
        cells = re.findall(r"([\d,]+) \(\s*([\d.]+)%\)|(?<=\s)(\.)(?=\s)", line)
        m = re.search(r"\s(\S*:\S.*?)(?: \[[^]]*\])?$", line)
        if m and len(cells) == len(names) and cells[names.index(event)][1]:
            func = m.group(1).split(":", 1)[1]
            # one function has a row for each file that is inlined in it
            key = short(func)
            rows[key] = rows.get(key, 0) + float(cells[names.index(event)][1])
    return sorted(((v, k) for k, v in rows.items()), reverse=True)


def verdict(old, new, least):
    """(median ratio, share of the rounds that agree with it, word) of speeds."""
    ratios = [b / a for a, b in zip(old, new)]
    mid = statistics.median(ratios)
    agree = sum((r > 1) == (mid > 1) for r in ratios) / len(ratios)
    if abs(mid - 1) < least or agree < AGREE:
        return mid, agree, "not proven"
    return mid, agree, "faster" if mid > 1 else "slower"


def best_cpu():
    """The fastest processor this program may run on, and not the first, which takes
    the interrupts: a core for speed where there are two kinds."""

    def speed(n):
        text = read(f"/sys/devices/system/cpu/cpu{n}/cpufreq/cpuinfo_max_freq")
        return int(text) if text.isdigit() else 0

    allowed = sorted(os.sched_getaffinity(0))
    return max(allowed, key=lambda n: (speed(n), n != allowed[0], -n))


def counted(perf):
    if not perf:
        return False
    r = subprocess.run(
        [perf, "stat", "-x,", "-e", "cycles:u,branch-misses:u", "true"],
        capture_output=True, text=True, check=False,
    )  # fmt: skip
    got = parse_stat(r.stderr)
    return bool(got.get("cycles")) and got.get("branch-misses") is not None


def fitness(perf, cpu):
    """(what was looked at, what it is, what to do or "")."""
    info = read("/proc/cpuinfo")
    model = re.search(r"model name\s*:\s*(.*)", info)
    base = f"/sys/devices/system/cpu/cpu{cpu}"
    governor = read(f"{base}/cpufreq/scaling_governor")
    paranoid = read("/proc/sys/kernel/perf_event_paranoid")
    no_turbo = read("/sys/devices/system/cpu/intel_pstate/no_turbo")
    boost = read("/sys/devices/system/cpu/cpufreq/boost")
    load = os.getloadavg()[0]
    supply = [read(p) for p in glob.glob("/sys/class/power_supply/A*/online")]
    hard = counted(perf)
    rows = [
        ("processor", model.group(1) if model else "?", ""),
        ("pinned to", f"processor {cpu}", ""),
        ("perf", perf or "none", "" if perf else "install linux-tools for this kernel (Debian: linux-perf)"),
        ("hardware counters", "yes" if hard else "no",
         "" if hard else
         "sudo sysctl kernel.perf_event_paranoid=2" if paranoid.lstrip("-").isdigit() and int(paranoid) > 2 else
         "a virtual machine gives none unless its host passes them on" if "hypervisor" in info else
         "see `perf stat true`"),
        ("load", f"{load:.2f}", "close other programs: it is to be under 0.5" if load >= 0.5 else ""),
        ("governor", governor or "not shown",
         "sudo cpupower frequency-set -g performance" if governor not in ("", "performance") else ""),
        ("turbo", "on" if no_turbo == "0" or boost == "1" else "off" if no_turbo or boost else "not shown",
         "MiB/s moves with the heat; cycles do not" if no_turbo == "0" or boost == "1" else ""),
    ]  # fmt: skip
    if supply and "1" not in supply:
        rows.append(("power", "battery", "plug it in"))
    return rows, hard


def run_case(prefix, case, doc, reps):
    """The speed line of one run, and the bytes it read in all."""
    exe, lib = case
    r = subprocess.run(
        [*prefix, exe, "--lib", lib, "--doc", doc, "--mode", "speed", "--reps", str(reps)],
        capture_output=True, text=True, check=False,
    )  # fmt: skip
    try:
        got = json.loads(r.stdout.strip().splitlines()[-1])
    except (IndexError, ValueError):
        raise RuntimeError(
            (r.stderr or r.stdout or "no output").strip()[-200:]
        ) from None
    # one parse to warm up, then `reps` times `inner`
    return got, got["bytes"] * (1 + got["inner"] * got["reps"]), r.stderr


def measure(cases, doc, args, perf, hard, pin):
    data = {c: {"speed": [], "per": []} for c in cases}
    for _ in range(args.rounds):
        for case in cases:
            per = {}
            for group in GROUPS if hard else ((),):
                pre = list(pin)
                if group:
                    pre += [
                        perf,
                        "stat",
                        "-x,",
                        "-e",
                        ",".join(e + ":u" for e in group),
                        "--",
                    ]
                got, read_bytes, err = run_case(pre, case, doc, 1)
                if group:
                    counts = parse_stat(err)
                    per.update({k: v / read_bytes for k, v in counts.items()
                                if v is not None and k not in per})  # fmt: skip
                if group in ((), GROUPS[0]):
                    data[case]["speed"].append(got["mib_s"])
                data[case]["reads"] = bool(got.get("accepted"))
            data[case]["per"].append(per)
    if len({d["reads"] for d in data.values()}) > 1:
        refuse = ", ".join(name(c, cases) for c in cases if not data[c]["reads"])
        raise RuntimeError(
            f"refused by {refuse}: a refusal has no speed beside a reading"
        )
    for d in data.values():
        keys = set().union(*d["per"])
        d["per"] = {
            k: statistics.median([p[k] for p in d["per"] if k in p]) for k in keys
        }
    return data


def kept(args, tmp, case, doc, title):
    """Where perf's file goes: thrown away, or into --keep by its case."""
    if not args.keep:
        return os.path.join(tmp, "perf.data")
    Path(args.keep).mkdir(parents=True, exist_ok=True)
    parts = [str(args.exe.index(case[0]) + 1), case[1], Path(doc).stem, title]
    return os.path.join(args.keep, "-".join(parts).replace(" ", "-") + ".data")


def functions(case, doc, args, perf, hard, pin, tmp):
    """[(title, rows)]: where the time is, and where the wrong guesses are."""
    out = []
    exe, lib = case
    events = [("cpu-clock:u", "time")]
    if hard:
        events = [("cycles:u", "cycles"), ("branch-misses:u", "wrong guesses")]
    if perf:
        for event, title in events:
            file = kept(args, tmp, case, doc, title)
            rate = ["-F", "4000"] if event != "branch-misses:u" else ["-c", "1009"]
            run_case(
                [*pin, perf, "record", "-q", "-e", event, *rate, "-o", file, "--"],
                case,
                doc,
                5,
            )
            r = subprocess.run([perf, "report", "-i", file, "--stdio", "--sort", "symbol"],
                               capture_output=True, text=True, check=False)  # fmt: skip
            out.append((title, parse_report(r.stdout)))
    if not hard and shutil.which("valgrind"):
        file = os.path.join(tmp, "cg.out")
        subprocess.run(
            ["valgrind", "-q", "--tool=callgrind", "--branch-sim=yes", "--collect-atstart=no",
             "--toggle-collect=cfb_cell", "--callgrind-out-file=" + file,
             exe, "--lib", lib, "--doc", doc, "--mode", "count"],
            capture_output=True, check=False)  # fmt: skip
        r = subprocess.run(["callgrind_annotate", "--threshold=100", "--auto=no", "--inclusive=no", file],
                           capture_output=True, text=True, check=False)  # fmt: skip
        out.append(("instructions (valgrind)", parse_annotate(r.stdout, "Ir")))
        out.append(
            ("wrong guesses (valgrind's model)", parse_annotate(r.stdout, "Bcm"))
        )
    return out


def number(per, key, times=1.0, digits=2):
    return f"{per[key] * times:.{digits}f}" if key in per else "-"


def page(doc, cases, data, tops, args):
    lines = [f"## {os.path.basename(doc)}", "",
             "| case | MiB/s | spread | cycles/B | instr/B | instr/cycle | wrong guesses/kB | their cycles, about | L1d misses/kB |",
             "| ---- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |"]  # fmt: skip
    for c in cases:
        d, per = data[c], data[c]["per"]
        mid = statistics.median(d["speed"])
        spread = (max(d["speed"]) - min(d["speed"])) / mid
        ipc = cost = "-"
        if per.get("cycles") and "instructions" in per:
            ipc = f"{per['instructions'] / per['cycles']:.2f}"
        if per.get("cycles") and "branch-misses" in per:
            cost = f"{100 * per['branch-misses'] * args.penalty / per['cycles']:.0f}%"
        lines.append(
            f"| {name(c, cases)} | {mid:.0f} | {100 * spread:.0f}% | {number(per, 'cycles')} | "
            f"{number(per, 'instructions')} | {ipc} | {number(per, 'branch-misses', 1000)} | {cost} | "
            f"{number(per, 'L1-dcache-load-misses', 1000)} |"
        )
    if not all(data[c]["reads"] for c in cases):
        lines += ["", "Every case refuses this document: the speeds are the refusal's."]
    if len(args.exe) == 2:
        for lib in args.lib:
            old, new = data[args.exe[0], lib]["speed"], data[args.exe[1], lib]["speed"]
            mid, agree, word = verdict(old, new, args.least)
            lines += ["", f"{lib}: the second is **{word}**, {100 * (mid - 1):+.1f}%"]
            lines[-1] += f" ({100 * agree:.0f}% of {len(old)} rounds agree)."
    for c in cases:
        for title, rows in tops.get(c, ()):
            some = ", ".join(f"`{n}` {s:.0f}%" for s, n in rows[: args.top] if s >= 1)
            lines += ["", f"{name(c, cases)}, by {title}: {some or 'nothing found'}"]
    return "\n".join(lines) + "\n"


def name(case, cases):
    exe, lib = case
    exes = list(dict.fromkeys(e for e, _ in cases))
    return lib if len(exes) == 1 else f"{lib}, {('first', 'second')[exes.index(exe)]}"


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n", maxsplit=1)[0])
    ap.add_argument("--check", action="store_true", help="say what this machine can do")
    ap.add_argument(
        "--exe", action="append", default=[], help="cfb_compare; twice to compare two"
    )
    ap.add_argument("--lib", default="configforge", help="names, with commas")
    ap.add_argument("--doc", action="append", default=[])
    ap.add_argument("--rounds", type=int, default=10)
    ap.add_argument(
        "--least", type=float, default=0.01, help="the smallest change to call one"
    )
    ap.add_argument(
        "--penalty", type=float, default=15.0, help="cycles of one wrong guess"
    )
    ap.add_argument("--top", type=int, default=6, help="functions of each list")
    ap.add_argument("--cpu", type=int, help="the processor to run on")
    ap.add_argument("--no-functions", action="store_true")
    ap.add_argument("--keep", help="a directory for perf's files, for perf annotate")
    ap.add_argument("--out", help="the page, as well as on the screen")
    args = ap.parse_args(argv)
    if sys.platform != "linux":
        ap.error("Linux only (on Windows: WSL, or scripts/work/profile.py --windows)")
    if not args.check and (
        not args.doc or not 1 <= len(args.exe) <= 2 or args.rounds < 1
    ):
        ap.error("give one or two --exe, a --doc and at least one round, or --check")
    args.lib = args.lib.split(",")
    args.exe = [os.path.abspath(e) for e in args.exe]
    perf = find_perf()
    cpu = best_cpu() if args.cpu is None else args.cpu
    rows, hard = fitness(perf, cpu)
    text = "# Counters\n\n| | | |\n| --- | --- | --- |\n"
    text += "".join(f"| {a} | {b} | {c} |\n" for a, b, c in rows) + "\n"
    print(text, flush=True)
    pin = ["taskset", "-c", str(cpu)] if shutil.which("taskset") else []
    cases = [(e, lib) for lib in args.lib for e in args.exe]
    bad = 0
    with tempfile.TemporaryDirectory() as tmp:
        for doc in () if args.check else args.doc:
            try:
                data = measure(cases, doc, args, perf, hard, pin)
                tops = {} if args.no_functions else {
                    c: functions(c, doc, args, perf, hard, pin, tmp) for c in cases}  # fmt: skip
                part = page(doc, cases, data, tops, args)
            except (OSError, RuntimeError) as e:
                part, bad = f"## {os.path.basename(doc)}\n\nnot measured: {e}\n", 1
            print(part, flush=True)
            text += part + "\n"
    if args.out:
        Path(args.out).write_text(text, encoding="utf-8", newline="\n")
    return bad


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
