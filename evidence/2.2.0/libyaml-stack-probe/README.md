# libyaml standalone format modes: stack-gate experiment

Exact source baseline: [fa61db9](https://github.com/develooper1994/configforge/tree/fa61db90a2570d1f5e19fc2675ccdb3b9fd55313), the #292 draft. The yaml.c blob fece1d2fef17a588de97fe46460b037fd23e53e2 is also identical on dev d67e2669. Results below apply to this standalone Release configuration, not all build profiles.

## Result

Linux x86-64 Intel Xeon Platinum 8573C, GCC 14.2.0, CMake 4.5.1, static libyaml 0.2.5 ([source 2c891fc](https://github.com/yaml/libyaml/tree/2c891fc7a770e8ba2fec34fc6b545c672beb37e6)). The untouched standalone libyaml build refuses **2064 B** for yaml_decode at the **2048 B** per-function gate. This is a build-time budget failure, not a runtime correctness failure. builtin hosted Linux/ARM64/macOS/Windows remained green; this is a separate backend experiment.

| Source variant | yaml_decode frame | yaml_event frame | Outcome |
|---|---:|---:|---|
| Unmodified | 2064 B | inlined | Fails unchanged 2048 B gate |
| Prevent only yaml_header_check inlining | 2064 B | inlined | Fails; rejected |
| Prevent only yaml_event inlining | 1440 B | 240 B | Passes gate and 3/3 local suites |

These are compiler-reported frames, not total call-chain stack or peak RSS. The candidate grew the linked tool's text 448 B (object: +416 B). Neither code change nor budget change is proposed. In a diagnostic-only baseline build with the gate set to 2064 B and candidate with the ordinary 2048 B gate, both passed 837 all-format executions (XML off), 837 exact CBOR pairs and 552 exact TLV pairs; 72 additional varied YAML inputs matched exit, stdout and stderr byte-for-byte. Success compares route contracts within each backend, not builtin-to-libyaml grammar or locations.

216 paired fresh-process wait4 observations, pinned to one logical CPU (two seeds; 9 trials per cohort; median CPU milliseconds per cell, A/A is a baseline duplicate; both encode and decode mode contracts are in the test suite, timing is select only):

| Seed | Cohort | Base | A/A | Candidate |
|---:|---|---:|---:|---:|
| 931 | short | .780 | .768 | .736 |
| 931 | maps | 13.462 | 13.626 | 13.837 |
| 931 | blocks | 6.773 | 7.030 | 6.932 |
| 931 | aliases | 6.045 | 6.523 | 6.492 |
| 1949 | short | .724 | .818 | .750 |
| 1949 | maps | 12.942 | 13.567 | 14.169 |
| 1949 | blocks | 6.934 | 6.665 | 6.696 |
| 1949 | aliases | 6.346 | 6.233 | 6.498 |

**Disposition:** Keep the ordinary budget and current code. The hot-event call showed no consistent speed gain, put map medians above both controls and added text. This quick sample does not establish a precise general slowdown. The next experiment should reduce simultaneous live data in the decode path without forcing a new call per event; keep full syntax, error and position parity and measure compiler frames and performance again.

## Reproduce

From the named ConfigForge checkout, build the named libyaml source separately with Release, static, an isolated install prefix and (for CMake 4.5) `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` for libyaml only. Use the installed prefix in ConfigForge's build:

```sh
cmake -S bench/format_modes -B build/ly -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/libyaml/install \
  -DCF_WITH_YAML=ON -DCF_YAML_BACKEND=libyaml -DCF_WITH_XML=OFF \
  -DCF_WITH_CBOR=ON -DCF_FORMAT_CBOR_PROJECTION_PILOT=ON \
  -DCF_FORMAT_MODES_REQUIRE_COVERAGE=ON
cmake --build build/ly
```

For a separate diagnostic baseline build, add `-DCF_STACK_BUDGET=2064`; copy its executable to `/tmp/cf-yb-baseline`. In a fresh scratch checkout apply only `static cf_bool yaml_event(...)` → `static CF_NOINLINE cf_bool yaml_event(...)` in the libyaml-only branch; build with the unmodified 2048 B limit and copy its executable to `/tmp/cf-yb-candidate`. Run `ctest --test-dir <build> -V` in both builds. Run the saved [probe](probe.py.txt) with Python 3 on Linux; [raw rows](raw.csv) are the original measurements, not CI timings. Format-mode CI source and run were not changed by this experiment.
