"""ConfigForge codec-only PGO evidence: ordinary corpus, no network or fuzz."""
import argparse
import hashlib
import json
from pathlib import Path
import random
import resource
import statistics
import subprocess
import time


def synthetic(work, split, count, seed):
    rng = random.Random(seed)
    data = {}
    text = []
    for i in range(count):
        name = f"{split}_worker_{i}"
        config = dict(name=f"{split}-{rng.randrange(100000)}", port=8000 + i % 211,
                      active=i % 3 != 0, labels=["primary", f"tier-{i % 11}"])
        data[name] = config
        text += [f"[{name}]", f"name = {json.dumps(config['name'])}",
                 f"port = {config['port']}", "active = " + str(config["active"]).lower(),
                 "labels = " + json.dumps(config["labels"]), ""]
    (work / f"{split}.json").write_text(json.dumps(data), encoding="utf-8")
    (work / f"{split}.toml").write_text("\n".join(text), encoding="utf-8")


def invocations(work, split):
    js = str(work / f"{split}.json")
    toml = str(work / f"{split}.toml")
    return [["check", toml, js],
            ["convert", toml, "--to", "json", "--strict", "--compact"],
            ["convert", js, "--to", "toml", "--strict"]]

ARCHIVED = {
    "train": ["examples/recipes/app.toml", "examples/recipes/app.yaml",
              "examples/c/flags/features.ini"],
    "heldout": ["examples/c/layers/app.toml", "examples/c/layers/conf.d/10-site.ini",
                "tests/codec/data/u16le.utf8.json"],
}


def archive_commands(src, split):
    paths = [src / p for p in ARCHIVED[split]]
    return [["check", *(str(p) for p in paths)],
            ["convert", str(paths[0 if split == "heldout" else 1]), "--to", "json",
             "--strict", "--compact"]]


def timing(path, args):
    before = resource.getrusage(resource.RUSAGE_CHILDREN)
    t = time.perf_counter_ns()
    subprocess.run([str(path), *args], check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL, timeout=25)
    duration = time.perf_counter_ns() - t
    after = resource.getrusage(resource.RUSAGE_CHILDREN)
    cpu = after.ru_utime + after.ru_stime - before.ru_utime - before.ru_stime
    return duration / 1e6, cpu * 1000


def digest(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("mode", choices=("train", "compare"))
    p.add_argument("work", type=Path)
    p.add_argument("baseline", type=Path)
    p.add_argument("--candidate", type=Path)
    p.add_argument("--source", required=True, type=Path)
    args = p.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    source = args.source.resolve()
    archive_hashes = {k: {f: digest(source / f) for f in paths} for k, paths in ARCHIVED.items()}
    if set(archive_hashes["train"].values()) & set(archive_hashes["heldout"].values()):
        raise ValueError("exact archive file content overlaps")
    if args.mode == "train":
        synthetic(args.work, "train", 480, 24680)
        for cmd in invocations(args.work, "train") + archive_commands(source, "train"):
            for _ in range(5):
                timing(args.baseline.resolve(), cmd)
        return
    if args.candidate is None:
        p.error("compare needs --candidate")
    synthetic(args.work, "heldout", 1200, 29417)
    if digest(args.work / "train.json") == digest(args.work / "heldout.json"):
        raise ValueError("training and held-out corpora cannot match")
    rng = random.Random(717)
    bins = {"lto":args.baseline.resolve(), "pgo_lto":args.candidate.resolve()}
    measurements = []
    for ordinal, cmd in enumerate(invocations(args.work, "heldout") + archive_commands(source, "heldout")):
        result = {}
        for name, path in bins.items():
            run = subprocess.run([str(path), *cmd], capture_output=True, check=True, timeout=25)
            result[name] = (run.stdout, run.stderr)
        if result["lto"] != result["pgo_lto"]:
            raise ValueError("held-out output or diagnostics changed")
        samples = {name: [] for name in bins}
        for _ in range(21):
            order = list(bins)
            rng.shuffle(order)
            for name in order:
                samples[name].append(timing(bins[name], cmd))
        measurements.append(dict(corpus="generated" if ordinal<3 else "archive",action=cmd[0], format=("check" if cmd[0] == "check" else cmd[3]),
                                 heldout_stdout_hash=hashlib.sha256(result["lto"][0]).hexdigest(),
                                 timings={name:dict(median_wall_ms=round(statistics.median(w for w,c in s),3),
                                                    median_cpu_ms=round(statistics.median(c for w,c in s),3))
                                          for name,s in samples.items()}))
    print(json.dumps(dict(executables={n:dict(bytes=f.stat().st_size,sha256=digest(f)) for n,f in bins.items()},
                          cases=measurements, archive_hashes=archive_hashes, repetitions_per_case=21, provider_requests=0),indent=2))


if __name__ == "__main__":
    main()
