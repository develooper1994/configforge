# EPYC 9V74 codec profiling and 256-/512-bit experiments

Scratch-only, not a release build or code proposal. Product f74779ccee4a4ada01e7b74e91ede6dcbad031cb5, Linux x86-64 AMD EPYC 9V74, GCC 14.2.0, -O3 -march=native (znver4) -g -DNDEBUG, no LTO/PGO. Same 12,000-iteration in-process driver and executable-link-only -pg across native variants. The 256-bit candidate is a width claim, not an AVX2-only or portable artifact: native GCC uses some AVX-512 encodings even with the 256-bit intrinsics. No CPU pinning, system time and filesystem/startup costs are not included in user CPU. The tiny archive case is noisy. Fork/wait4 RSS showed no clear change but inherited process high-water limits this evidence; not a validated codec peak-memory measurement.

A full-block-only SIMD attempt improved plain long strings but regressed the actual presets file and escape-heavy input, so it was dropped. The prefix version finds the first quote/escape/control bit, consumes preceding bytes in bulk and lets the scalar logic handle the special byte. JSON5 stays scalar. Combined = 256-bit prefix + existing SWAR ASCII prefix for UTF-8 inputs >=64 bytes, portable fallback in the scratch UTF-8 function. CPU figures below are medians across seven randomized serial repetitions per variant within the same combined round. No ARM result or proof of the ultimate performance limit.

| Input | CPU ms: native baseline → 256-bit prefix → combined | Wall ms: baseline → combined |
|---|---:|---:|
| Real CMakePresets.json (12,649 B) | 574.61 → 421.59 → 336.52 | 601.81 → 385.49 |
| Held-out tests/gen/golden_contract.json (5,169 B) | 252.25 → 208.03 → 195.21 | 270.77 → 217.19 |
| Synthetic plain | 562.25 → 180.32 → 176.96 | 576.86 → 209.82 |
| Synthetic escape-heavy | 829.17 → 674.00 → 682.46 | 849.46 → 699.07 |

All six binaries gave matching status/stdout/stderr on seven functional cases (including successful JSON re-encoding, JSON5, quote/control escapes, and ordinary syntax refusal). Successful measured runs have matching output and diagnostics. A rejected strict CBOR command is recorded but not timed in the initial rounds. Stripped combined and native baseline both 271792 bytes; ELF text +2168, data +96, BSS unchanged (size utility). Not a guarantee about package, SDK or embedded binaries.

The final in-binary samples on Presets shift js_string from 0.28 s to 0.09 s; cf_text_skip from 0.11 s to 0.09 s on a 10 ms sampler. Whitespace is now roughly tied with string scanning in this workload; verify on other datasets before changing it. Prefer 256-bit prefix over the wider trial on this machine and compare against portable bulk scanning, native AArch64 NEON, additional mixed/multilingual and short input, runtime selection and tiny targets before integrating in the existing P-3 line. Do not change 2.1.0 defaults or benchmarks from this evidence.

Reproducer (scratch copies, external tools GCC, GProf via -pg when sampling, binutils, CMake, Python 3.11+, git, patch): `bash replay.sh /path/to/configforge` on a compatible CPU. Script and Python syntax checked; measurements were obtained by the staged commands reconstructed in the script (not a second complete replay).
