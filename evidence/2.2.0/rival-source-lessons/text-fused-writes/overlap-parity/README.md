# INI key write parity for directly supplied buffers

Exact draft #295 head `252ec23d14b6c0a778e19a743838f025a321317d`, current dev `72997647786e7c564c66969ecfda284769f41b8c`, published 2.1.0 `33b4cd4ebbd8e2ecc3f7935125a5beaca7fa040b` and earlier draft `1b361e10c2e1d0eda80cf3ddf1ac787b0862bb1c`. Fix: preserve the original sink's forward per-byte key copy even for overlapping spans, but retain one prior capacity proof for the complete key+separator when fully buffered. No format changes, no public API changes and generic fallback is intact. The standalone SDK test checks exact bytes, length, clipping, overflow status and canaries against the original sink for 120 cases: compact/pretty, distinct source/destination arrangements and capacities. Tests use only benign synthetic input.

Local exact-head 19/19 including helpers (regenerated Layout.md), API, Codemap, serialization, codec and amalgamation; standalone 4/4 including the new test. Native Linux x86-64 AMD EPYC 9V74 GCC 14.2 static Release, two fresh shuffled held-out series on one pinned CPU for medium/large, current dev A/A and same output. 1,500 observations, 240 exact complete comparisons and 16 clipping/counting transcripts on the regular input path. Paired native percentages below compare each execution with its own dev baseline. Prior draft on disjoint inputs was in the same runs; do not treat it as a semantically acceptable candidate until parity is accounted for.

| Workload (CPU) | Corrected candidate vs dev series 1 / 2 | Prior draft vs dev series 1 / 2 |
|---|---:|---:|
| 4,096 read | -1.4 / -1.4% | -0.7 / -0.3% |
| 4,096 isolated write | -29.2 / -29.8% | -26.7 / -26.3% |
| 16k read | +1.6 / -2.1% | +1.9 / -0.5% |
| 16k long isolated write | -47.7 / -48.2% | -62.1 / -61.1% |
| 16k real CLI convert | -5.8 / -6.3% | -6.9 / -7.2% |

Correctness costs some long isolated write throughput vs the previous draft but keeps most of the end-to-end gain; no general application claim, no repeatable read slowdown in tested cohorts. The normal codec executable's GNU size text rose +592 B vs dev (+320 B vs previous draft); data -24 B vs dev and BSS unchanged. Native platform/ABI checks and new hosted CI remain separate. No dev merge.

Reproduce: use exact head as pr, checkout the three pins for baseline/old draft/release with build.sh (the script assumes a pr checkout and the normal Python/CMake toolchain). Clone the same SimpleIni v4.28, toml++ v3.4.0 and RapidJSON reader 297637bc0a0f00dc504dbc1a47ebdaa577f8ae19 as previous evidence. Place evidence-branch checkout at evidence; run link.sh then bench.py for measurements. Concatenate raw-* CSV fragments in order. The overlap regression is in the standalone test source at the exact PR head; no benchmark-only injection into production.

