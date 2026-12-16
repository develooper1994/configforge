import os, pathlib, random, re, shutil, statistics, subprocess
root = pathlib.Path.cwd()
build = root / "build-perf"
target = root / "lib/config/tests/test_serialize.c"
base = target.read_text()
assert base.count('static char              buf[512];') == 1
base = base.replace('static char              buf[512];', 'char                     buf[512];')
assert base.count("static cf_bool decode(") == 1
assert base.count("int main(void) {") == 1
assert base.count("    test_sink();") == 1
base = base.replace("int main(void) {", (root / ".github/mingw-verify.inc").read_text() + "\nint main(void) {")
base = base.replace("    test_sink();", '    if (getenv("CF_VERIFY_STACK") != NULL || getenv("CF_VERIFY_TIME") != NULL) {\n        cf_arena_free(ar);\n        return bench_windows();\n    }\n    test_sink();')
variants = {"A": base, "B": base.replace("static cf_bool decode(", "static __attribute__((noinline)) cf_bool decode(")}
progs = {}
for key, code in variants.items():
    target.write_text(code, newline="\n")
    subprocess.run(["cmake", "--build", str(build), "--target", "test_serialize", "--parallel", "4"], check=True)
    for path in build.rglob("test_serialize*.su"):
        for row in path.read_text().splitlines():
            if re.search(r"test_ini_roundtrip|decode(?:\.constprop)?\s", row):
                print("FRAME", key, row)
    for path in build.rglob("test_serialize*.inline"):
        for row in path.read_text(errors="replace").splitlines():
            if "optimized:  Inlined decode" in row and "into test_ini_roundtrip" in row:
                print("INLINE", key, row)
    obj = next(build.rglob("test_serialize.exe"))
    progs[key] = obj.with_name(f"cf-verify-{key}.exe")
    shutil.copy2(obj, progs[key])
    p = subprocess.run([str(progs[key])], cwd=root, text=True, capture_output=True, check=True)
    print("PARITY", key, p.stdout.strip())
    p = subprocess.run([str(progs[key])], cwd=root, env={**os.environ, "CF_VERIFY_STACK": "1"}, text=True, capture_output=True, check=True)
    print("WATERMARK", key, p.stdout.strip(), flush=True)
progs["A2"] = progs["A"].with_name("cf-verify-A2.exe")
shutil.copy2(progs["A"], progs["A2"])
rng = random.Random(43469)
design = [(pair, i) for pair in [("A", "B"), ("A", "A2")] for i in range(21)]
rng.shuffle(design)
relative = {"AB": [], "AA": []}
for pair, i in design:
    order = list(pair)
    rng.shuffle(order)
    values, totals = {}, {}
    for key in order:
        out = subprocess.run([str(progs[key])], cwd=root, env={**os.environ, "CF_VERIFY_TIME": "1"}, text=True, capture_output=True, check=True).stdout.strip()
        tag, ns, checks, fail = out.split(",")
        assert tag == "TIME" and int(fail) == 0
        values[key], totals[key] = float(ns), int(checks)
    assert len(set(totals.values())) == 1
    label = "AB" if pair[1] == "B" else "AA"
    pct = 100.0 * (values[pair[1]] / values["A"] - 1.0)
    relative[label].append(pct)
    print("PAIR", label, i, "/".join(order), values["A"], values[pair[1]], pct, totals["A"], flush=True)
for label, rows in relative.items():
    dist = sorted(statistics.median(rng.choices(rows, k=len(rows))) for _ in range(4000))
    print("SUMMARY", label, "n", len(rows), "median", statistics.median(rows), "CI95", dist[100], dist[3899], "median_abs", statistics.median(map(abs, rows)))
