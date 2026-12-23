"""Compare named modes after checking byte-exact result and error parity."""
import argparse
import csv
import json
import random
import statistics
import subprocess
import tempfile
import time
from pathlib import Path

MODES = ("dom", "sax", "select", "index", "typed", "lazy-token", "lazy-source")
METRICS = (
    "input_bytes", "read_ms", "validate_ms", "finish_ms", "first_ms",
    "warm128_ms", "retained_before_b", "retained_after_b", "file_backing_b",
    "range_reads", "consume",
)


def invoke(exe, rss, path, mode, requested):
    start = time.perf_counter_ns()
    p = subprocess.run([rss, exe, mode, str(path), requested],
                       capture_output=True, timeout=30)
    wall_ms = (time.perf_counter_ns() - start) / 1e6
    if p.returncode not in (0, 1):
        raise RuntimeError((mode, p.returncode, p.stderr[-900:]))
    metrics = {}
    for line in p.stderr.decode().splitlines():
        if line.startswith("stage "):
            metrics.update(zip(METRICS, map(float, line.split()[1:])))
        if line.startswith("peak "):
            metrics["peak_kib"] = int(line.split()[1])
    metrics["wall_ms"] = wall_ms
    if p.returncode == 0 and len(metrics) != len(METRICS) + 2:
        raise AssertionError((mode, p.stderr))
    return (p.returncode, p.stdout), metrics


def verify(exe, rss, path, data, expected, requested="both"):
    path.write_bytes(data)
    pair = None
    for mode in MODES:
        output, _ = invoke(exe, rss, path, mode, requested)
        if expected is not None and output != (0, expected):
            raise AssertionError((mode, output[0], output[1][:200], expected[:200]))
        if expected is None and (output[0] != 1 or not output[1].startswith(b"error:")):
            raise AssertionError((mode, output[0], output[1][:200]))
        if pair is not None and pair != output:
            raise AssertionError((mode, pair[1][:200], output[1][:200]))
        pair = output


def wanted(number, note, requested="both"):
    out = f"integer:{number}\n".encode()
    if requested == "both":
        b = note.encode("utf-8")
        out += f"text:{len(b)}\n".encode() + b
    return out


def suite(exe, rss, path):
    fixed = [
        (b'{}', b'missing\nmissing\n'),
        (b'{"server":[]}', b'missing\nmissing\n'),
        (b'{"server":{"port":"7","note":null}}', b'wrong\nwrong\n'),
        (b'{"server":{"port":7,"note":"x"},"server":[]}', b'missing\nmissing\n'),
        (b'{"server":{"note":"x","note":"y","port":3,"port":[]}}', b'wrong\ntext:1\ny'),
        (b'{"server":{"port":-9223372036854775808,"note":""}}', wanted(-(2**63), "")),
        (br'{"s\u0065rver":{"po\u0072t":9223372036854775807,"n\u006fte":"\u0000\uD83D\uDE00"}}',
         wanted(2**63-1, "\0😀")),
        (b'\xef\xbb\xbf{\r\n"server":{"port":2,"note":"a"}}', wanted(2, "a")),
        (b'{"server":{"note":"x"},"server":{"port":6}}', b'integer:6\nmissing\n'),
        (b'{"server":{"note":"x","note":{}},"unused":{"server":{"port":3}}}', b'missing\nwrong\n'),
        (b'{"server":{"port":7,"note":"ok"},"x":"\xff"}', None),
        (br'{"server":{"port":7,"note":"ok"},"x":"\uD800"}', None),
        (br'{"server":{"port":7,"note":"\q"}}', None),
        (b'{"server":{"port":7,"note":"ok"}} !', None),
        (b'{"server":{"port":7,"note":"ok"},"x":[1,]}', None),
        (b'{"server":{"port":7,"note":"ok"},"x":01}', None),
        (b'[]', None),
        (b'', None),
    ]
    cases = 0
    for data, expected in fixed:
        verify(exe, rss, path, data, expected)
        cases += 1
    for seed in (5339, 1861):
        rng = random.Random(seed)
        for i in range(36):
            val = rng.randrange(-(2**63), 2**63)
            note = "".join(rng.choices('azZ"\\\n\tÿ我😀\0', k=i*3))
            d = {"other": ["unused",i, {"x":note}], "server":{"port":val,"note":note}}
            b = json.dumps(d,ensure_ascii=bool(i%2)).encode()
            verify(exe,rss,path,b,wanted(val,note))
            verify(exe,rss,path,b+b"!",None)
            cases += 2
    for n in (262141,262142,262143,262145):
        note = "p"*n
        b = json.dumps({"server":{"port":7,"note":note}},separators=(",",":")).encode()
        verify(exe,rss,path,b,wanted(7,note))
        cases += 1
    print(f"{cases} cases, {cases*len(MODES)} exact executions passed", flush=True)


def build(kind, seed):
    rng = random.Random(seed)
    port = rng.randrange(1000,61000)
    escape = 'abcd"\\\r\t\n😀'
    plain = "abcd ABCD123"
    if kind == "tiny":
        note = "ready 😀"
        obj = {"server":{"port":port,"note":note},"unused":"xyz"}
        request = "both"
    elif kind == "many-plain":
        note = "ready"
        obj = {"server":{"port":port,"note":note},
               "log":["".join(rng.choices(plain,k=180)) for _ in range(13000)]}
        request = "both"
    elif kind == "escape-int":
        note = ""
        obj = {"log":["".join(rng.choices(escape,k=165)) for _ in range(11000)],
               "server":{"port":port,"note":"not requested"}}
        request = "int"
    else:
        k, filler = {"small-owned":(32000,30000),
                     "large-unused":(38000,1200000),
                     "fallback":(130000,100000)}[kind]
        note = "".join(rng.choices(escape,k=k))
        obj = {"server":{"port":port,"note":note},"plain":"p"*filler}
        request = "both"
    return (json.dumps(obj,ensure_ascii=True,separators=(",",":")).encode(),
            wanted(port,note,request), request)


def bench(exe, rss, path, rows_path):
    fields = ("kind","seed","round","order","mode","peak_kib","wall_ms",*METRICS)
    kinds = ("tiny","many-plain","escape-int","small-owned","large-unused","fallback")
    with rows_path.open("w",newline="") as f:
        out=csv.DictWriter(f,fieldnames=fields)
        out.writeheader()
        for kind in kinds:
            for seed in (2819,12287):
                rng=random.Random(seed)
                data,expected,request=build(kind,seed)
                path.write_bytes(data)
                for round_no in range(8):
                    order=[*MODES,"select-aa"]
                    rng.shuffle(order)
                    for seq,label in enumerate(order):
                        mode="select" if label=="select-aa" else label
                        actual,stats=invoke(exe,rss,path,mode,request)
                        if actual!=(0,expected):
                            raise AssertionError((kind,seed,round_no,label,actual[0]))
                        if round_no:
                            out.writerow(dict(kind=kind,seed=seed,round=round_no,order=seq,
                                              mode=label,**stats))
                f.flush()
            print(f"{kind}: 14 samples/mode verified",flush=True)


def summary(path):
    with path.open(newline="") as f:
        rows=list(csv.DictReader(f))
    for kind in dict.fromkeys(x["kind"] for x in rows):
        print(f"\n{kind}")
        picked=[x for x in rows if x["kind"]==kind]
        aa={}
        for x in picked:
            if x["mode"] in ("select","select-aa"):
                aa.setdefault((x["seed"],x["round"]),[]).append(float(x["validate_ms"]))
        print("A/A median absolute decode %:",round(statistics.median(
            100*abs(a-b)/min(a,b) for a,b in aa.values() if min(a,b)>0),2))
        for mode in MODES:
            g=[x for x in picked if x["mode"]==mode]
            med=lambda key:statistics.median(float(x[key]) for x in g)
            single=statistics.median(sum(float(x[k]) for k in ("read_ms","validate_ms","finish_ms","first_ms")) for x in g)
            batch=statistics.median(sum(float(x[k]) for k in ("read_ms","validate_ms","finish_ms","first_ms","warm128_ms")) for x in g)
            print(mode,*(f"{v:.4f}" for v in (single,batch,med("first_ms"),med("warm128_ms"),
                  med("peak_kib"),med("retained_before_b"),med("retained_after_b"),med("file_backing_b"))))


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("exe")
    parser.add_argument("rss")
    parser.add_argument("rows",type=Path)
    parser.add_argument("--test-only",action="store_true")
    a=parser.parse_args()
    with tempfile.TemporaryDirectory() as d:
        src=Path(d)/"input.json"
        suite(a.exe,a.rss,src)
        if not a.test_only:
            bench(a.exe,a.rss,src,a.rows)
            summary(a.rows)
