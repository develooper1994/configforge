#!/usr/bin/env python3
"""The lead lines of docs/Performance.md, written from the numbers (P-12, D-168).

    lead.py --cut <results>        print bench/lead.json's form of a full results file
    lead.py --write docs/Performance.md    rewrite the block between the markers
    lead.py --check docs/Performance.md    exit 1 when --write would change the file

For each format and each measure (`parse`: MiB/s of the `speed` cells; `memory`:
`peak_growth_kib`; `print`: MiB/s of the `write` cells), all of `mixed` at 16 MiB,
ConfigForge is set against the best other library of that format. Leads first,
by ratio descending, then the losses, by ratio ascending. The numbers are
bench/lead.json, a copy of the newest full results kept in the repository.

Python 3 standard library only.
"""

import decimal
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LEAD_JSON = os.path.normpath(os.path.join(HERE, "..", "..", "bench", "lead.json"))

BEGIN = "<!-- bench:lead:begin -->"
END = "<!-- bench:lead:end -->"
EMPTY = "No weekly run has finished yet; the lines appear here after the first."
TAIL = "The measurements behind these lines, with the machine and compiler, are below."
NAMES = {
    "json": "JSON",
    "yaml": "YAML",
    "toml": "TOML",
    "cbor": "CBOR",
    "msgpack": "MessagePack",
    "bson": "BSON",
    "ini": "INI",
    "xml": "XML",
}
ORDER = list(NAMES)
KEEP = (
    "lib",
    "format",
    "doc",
    "size_mib",
    "mode",
    "accepted",
    "exact",
    "mib_s",
    "peak_growth_kib",
)
# Each measure: (name, cell mode, value field, bigger is better). There is no
# ConfigForge `write` cell for a format whose encoder prints only indented
# output, and a measure with no ConfigForge cell has no line, not a wrong one.
MEASURES = (
    ("parse", "speed", "mib_s", True),
    ("memory", "memory", "peak_growth_kib", False),
    ("print", "write", "mib_s", True),
)


def wanted(c):
    return c.get("doc") == "mixed" and c.get("size_mib") == 16


def one_decimal(x):
    """x to one decimal, halves up (Python's own rounding goes to even)."""
    d = decimal.Decimal(repr(round(x, 9)))
    return str(d.quantize(decimal.Decimal("0.1"), rounding=decimal.ROUND_HALF_UP))


def lines(cells):
    """The lead and loss lines of a list of cells, in order."""
    wins, losses = [], []
    for name, mode, field, bigger in MEASURES:
        for fmt in ORDER:
            ours, others = None, []
            for c in cells:
                if (
                    not wanted(c)
                    or c.get("mode") != mode
                    or c.get("format") != fmt
                    or c.get("exact") is False
                    or c.get(field) is None
                    # A speed of 0 MiB/s is not a valid speed: missing. A memory
                    # growth of 0 KiB is a measurement (in-place readers).
                    or (bigger and c[field] <= 0)
                ):
                    continue
                if c.get("lib") == "configforge":
                    ours = c
                else:
                    others.append(c)
            if ours is None:
                continue
            others = [o for o in others if o.get("accepted") == ours.get("accepted")]
            if not others:
                continue
            pick = max if bigger else min
            best = pick(others, key=lambda o: o[field])
            fmt_name = NAMES[fmt]
            if not bigger and (ours[field] == 0 or best[field] == 0):
                # A zero on either side: no ratio, the two values instead.
                if ours[field] == best[field]:
                    continue
                if ours[field] == 0:
                    wins.append(
                        (
                            float("inf"),
                            "- **%s %s:** ConfigForge grew by 0 KiB; %s by %s KiB"
                            % (fmt_name, name, best["lib"], best[field]),
                        )
                    )
                else:
                    losses.append(
                        (
                            0.0,
                            "- %s %s: %s grew by 0 KiB; ConfigForge by %s KiB"
                            % (fmt_name, name, best["lib"], ours[field]),
                        )
                    )
                continue
            ratio = ours[field] / best[field] if bigger else best[field] / ours[field]
            if ratio >= 1.0:
                wins.append(
                    (
                        ratio,
                        "- **%s %s:** %sx %s"
                        % (fmt_name, name, one_decimal(ratio), best["lib"]),
                    )
                )
            else:
                behind = 1.0 / ratio
                losses.append(
                    (
                        behind,
                        "- %s %s: behind %s by %sx"
                        % (fmt_name, name, best["lib"], one_decimal(behind)),
                    )
                )
    wins.sort(key=lambda w: -w[0])
    losses.sort(key=lambda w: w[0])
    return [t for _, t in wins] + [t for _, t in losses]


def block(doc):
    if not doc.get("cells"):
        return EMPTY
    return "\n".join(
        lines(doc["cells"]) + ([""] if lines(doc["cells"]) else []) + [TAIL]
    )


def cut(doc):
    cells = [
        {k: c[k] for k in KEEP if k in c}
        for c in doc["cells"]
        if wanted(c) and c.get("mode") in ("speed", "memory", "write")
    ]
    # A run without the workload (other sizes chosen by hand) would cut to
    # nothing, and --write would then erase the README's lines: refused.
    if not any(c.get("lib") == "configforge" for c in cells):
        raise ValueError("no ConfigForge cell of mixed at 16 MiB: not a full run")
    # A cell without its measure would drop its README line in silence (the
    # card's "stop if"): refused, naming the cell. Zero is a measure.
    for c in cells:
        need = "peak_growth_kib" if c["mode"] == "memory" else "mib_s"
        if c.get(need) is None:
            raise ValueError(
                "%s %s %s at mixed 16 MiB has no %s"
                % (c.get("lib"), c.get("format"), c["mode"], need)
            )
    return {"schema": 1, "kind": "full", "cells": cells}


def rewritten(path, doc):
    """The page's text with the block rewritten, or None when it has no markers."""
    with open(path, encoding="utf-8") as f:
        text = f.read()
    b, e = text.find(BEGIN), text.find(END)
    if b < 0 or e < b:
        return text, None
    return text, text[: b + len(BEGIN)] + "\n" + block(doc) + "\n" + text[e:]


def load(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def main(argv):
    lead_json = LEAD_JSON
    if "--lead" in argv:
        i = argv.index("--lead")
        lead_json = argv[i + 1]
        argv = argv[:i] + argv[i + 2 :]
    if len(argv) != 2 or argv[0] not in ("--cut", "--write", "--check"):
        print(__doc__.strip().split("\n")[0])
        print("usage: lead.py --cut <results> | --write <page> | --check <page>")
        return 2
    mode, path = argv
    try:
        if mode == "--cut":
            print(json.dumps(cut(load(path)), indent=1, sort_keys=True))
            return 0
        old, new = rewritten(path, load(lead_json))
    except (OSError, ValueError, KeyError) as err:
        print("lead: %s: %s" % (path, err))
        return 2
    if new is None:
        print("lead: no markers in %s" % os.path.basename(path))
        return 2
    if mode == "--check":
        if new != old:
            print("lead: %s differs from bench/lead.json" % os.path.basename(path))
            return 1
        print("lead: %s is what lead.py writes" % os.path.basename(path))
        return 0
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(new)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
