# Strict JSON check: resolve the fast-path format once

Linux x86-64, AMD EPYC 9V74, GCC 14.2, Release/static, XML on.
Current dev `08161c4b498bbd582dffb66a5bfc131476d82dfb` merged locally
onto #258 `0a40ffdf480dcaeca0192ac3e2049dfd434231e9`. The OFF control
and each ON build use that same source and settings except for the
experiment and the dispatch implementation listed below.

Both named and detected formats resolve to built-in descriptors in this
CLI. The revised ON build resolves the strict JSON descriptor once
before the file loop, then compares identity. It does not change JSON5,
conversion, UTF-8 prechecking, sink callbacks, or validation. OFF builds
do not include the experiment. An explicitly enabled shared build was
refused with the expected configure diagnostic.

| Median total CPU, ms off → on | Seed 34875, pointer | Seed 81573, pointer |
|---|---:|---:|
| 700 tiny JSON files | 2.944 → 3.025 | 3.246 → 3.280 |
| Real JSON batch | 4.397 → 3.897 | 4.659 → 4.162 |
| Long plain JSON | 9.499 → 7.287 | 8.880 → 7.739 |
| Long escaped JSON | 6.784 → 4.090 | 6.279 → 3.450 |
| Non-JSON/JSON5 control | 1.681 → 1.683 | 1.676 → 1.680 |

The original name comparison had an unexplained +9.3% and +15.2%
non-JSON control difference. The descriptor version showed +0.1% and
+0.2% in its two rounds (OFF/OFF control +0.8%). Separate rounds and
changed code layout prevent assigning the entire difference to
`strcmp`. Tiny files show no clear win. A/A differences ranged from
+0.8% to +12.6% across workloads, so do not treat single digits or the
real-file batch estimates as portable speed claims. The strongest repeat
is long escaped text, with 40–45% less CPU. Long plain RSS was 6016 to
2944 KiB; long escaped 1408 to 1152 KiB. Executable text increased by
352 bytes relative to OFF and fell by 64 bytes versus name comparison.

Each raw JSONL contains 21 randomized process pairs per workload, with
wall, total CPU and peak RSS plus matching status/stdout/stderr hashes.
`ab-*` is original name comparison; `pointer-*` is revised ON;
`aa-*` compares OFF to itself. Reproduce using the existing
[`bench.py`](../../../bench/json-check-pilot/bench.py) instructions in
`bench/json-check-pilot/README.md`.

`codec.*` passed 11/11 with each final setting. The shared-hook
differential run matched 361 exit status, stdout and stderr pairs.
These are local measurements. Keep OFF as the default and retain the
2.4.0 experimental scope; exact hosted checks are still required.
