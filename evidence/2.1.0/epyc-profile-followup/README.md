# EPYC follow-up: whitespace variants and avoiding a redundant JSON scan

Scratch evidence, not product changes. Product f74779ccee4a4ada01e7b74e91ede6dcbad031cb5 on the EPYC 9V74 cloud environment, Linux x86-64, GCC 14.2 -O3 -march=native, no LTO or PGO. Baseline is the previous **combined 256-bit JSON prefix + SWAR UTF-8** experiment, not the unoptimized product. Begin with the earlier epyc-codec evidence driver, but change the shared repeat loop to 2400; use the earlier SWAR patch and 32-byte prefix transformation. Save that source as combined-json.c and original space.c as ref-space.c for prepare.py. Use the same build/link flags and compile measure.c separately. run.py, gated.py, copy-bench.py and repeat.py are independent matrix batches run from that scratch directory. For gated, replace the vector version's 1/2/3 space checks with 7/15/31 within the bounds guard; for onecopy restore the combined JSON and original space.c, then apply onecopy.py. Alternate case order by seeded shuffled paired blocks of 21. Timings include warm file opens; they do not measure cold disk, ARM, embedded, or a published package. Raw values and paired bootstrap script included.

**Whitespace.** Shared ASCII early-exit, strict scalar, native SIMD, and longer-run gate were compared. The guarded SIMD improved synthetic 128-character indentation from 25.348 to 15.995 ms CPU (~37%) but had no reliable broad gain: one real held-out JSON was about flat after gating and a format mixture had no gain. Do not enable it globally from this study.

**Eliminating work.** Strict JSON escapes always shorten the wire string; when validated decoded length equals wire content length, copy the string directly into the same existing NUL-terminated buffer instead of reparsing. Escaped strings and JSON5 keep the existing decode path; output ownership, storage limits and error ordering remain the same in this scratch experiment.

| Dataset | Initial baseline → one-copy CPU ms | Independent repeated round |
| --- | ---: | ---: |
| Real CMakePresets.json | 82.993 → 68.109 | 99.070 → 75.407 |
| Real held-out golden contract JSON | 51.510 → 49.462 | 55.680 → 52.822 |
| Synthetic long UTF-8 | 39.516 → 38.266 | 45.652 → 40.296 |
| Synthetic escaped JSON | 9.050 → 8.884 | not timed |
| Mixed TOML, YAML, INI, CBOR, JSON5 | 156.214 → 156.134 | not timed |

Approximate preset CPU gain 18–24% over the already optimized experiment. Held-out movement was smaller and the first paired interval crosses zero. No multi-format speedup claimed. Peak RSS came from Linux wait4 via a small independent C launcher (not from a Python fork). Typical comparable medians were 780–788 KiB; no clear footprint difference detected at this granularity. No heap/arena/stack high-water or process-tree measurement. Stripped executables both 271792 B; text +64 B for one-copy, data/BSS unchanged.

Nine differential CLI cases agreed exactly on status, stdout and stderr, including malformed JSON and JSON5, Unicode/escape cases, long text and conversion. Separately instrumented GCC build observed 72000 direct-copy hits and 7200 replay hits on the two inputs. The built-in unit.test_text_space and unit.test_json5 passed 2/2. Profile sampling over 12 runs of the real inputs: js_string 0.40 → 0.15 s, cf_text_skip 0.29 → 0.28 s; this measures in-binary samples, not all process CPU. Keep this candidate for comprehensive P-3 testing, not 2.1.0 promotion. Before product integration, test the existing format corpus, portable compiler paths, verified native ARM64, and precise memory/latency distributions.
