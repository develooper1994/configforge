# Codec CPU sampling and SWAR pilot (2026-12-14)

Product reference f74779ccee4a4ada01e7b74e91ede6dcbad031cb5, tree 3b3151ed7df2b0fd3586b40c976d34516e95158c. Linux x86-64, AMD EPYC 9V74, GCC 14.2.0, Release -O3 -g -DNDEBUG, no PGO/LTO, -pg on the executable link only for gprof user-space sampling (not per-function mcount). A scratch driver repeats the unchanged codec command body 12,000 times in a single process; each check reads cached files again. Not representative of whole-process CLI startup or full production workloads. Hardware counters and native ARM results are absent; no peak-RSS claim.

The baseline retains the product scalar UTF-8 validator (the rest of the codec is not asserted scalar). The scratch SWAR variant's only difference beyond the shared driver: in cf_text_utf8_valid, if n >= 64 and lanes_swar() is available, take ascii_run over the start of the input once and feed the remainder to the scalar validator. Tiny buffers and unavailable backends stay scalar. This is not the full P-3 proposal, and no SIMD backend was added or timed.

The held-out PGO archive check reuses examples/c/layers/app.toml, examples/c/layers/conf.d/10-site.ini and tests/codec/data/u16le.utf8.json, 242 bytes combined. The conversion uses the 152-byte TOML alone with convert FILE --to json --strict --compact. The larger real repository input is CMakePresets.json (12,649 bytes), check. Byte-identical stdout/stderr and zero status for all three tested pairs. 11 serial deterministic shuffled baseline/candidate pairs per workload (random.Random(219)); timings exclude the initial correctness/profile run. CPU below is user mode, not end-to-end throughput.

| Workload | User CPU median ms (range), scalar → SWAR | Wall median ms, scalar → SWAR |
|---|---:|---:|
| Archive check | 45.19 (31.55–74.89) → 50.19 (31.58–69.64) | 114.46 → 114.43 |
| Archive TOML to JSON | 47.97 (32.22–72.72) → 49.88 (41.26–131.28) | 114.41 → 114.39 |
| Presets JSON check | 579.87 (531.87–703.75) → 507.20 (478.27–643.03) | 618.39 → 566.80 |

The small archive samples were too sparse to rank functions reliably. Two baseline samples for Presets attributed roughly 58–62% of **in-binary sampled** time to js_string and 19–21% to cf_text_skip; scalar_utf8_valid reached about 10% in one capture. Shared libraries, kernel and unsampled portions are not in those shares. Overlapping timing ranges show a useful larger-JSON lead, not a universal gain. Stripped experimental executables: 259504 → 263600 bytes (+4096, +1.58%); not package/SDK/embedded size.

Do not land this scratch variant in 2.1.0. Use existing P-3 plan and retain its backend-selection, parser diagnostic and release constraints. Prioritize the JSON ordinary-string run; compare scalar bulk-copy before SWAR, then the same primitive on optional AVX2 and AArch64 NEON only if end-to-end gains justify code size and dispatch. Test representative UTF-8, escape-dense, short and long workloads with GCC and Clang and unchanged outputs/error positions. Keep the portable scalar fallback and do not change baselines for this study.
