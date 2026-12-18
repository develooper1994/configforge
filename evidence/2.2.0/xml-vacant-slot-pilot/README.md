# XML vacant-slot reuse pilot (not selected)
Dev SHA f38331e7e4897cf5b8dd6330819ed44034e38c5b. GCC 14.2.0 `-O3`, system Expat 2.9.0, Linux AMD EPYC 9V74, one CPU pinned for measurement. No CMake build, CI, embedded or rival speed claims. Both compared binaries use the same stock source and reader event consumer; the sole change is in the private XML scan. The experiment reuses the vacant slot discovered on a child-name lookup when the table will not grow; resizing, attribute insertion, and linear fallback still take their previous paths.

There were 21 valid cases and 6 invalid cases, each compared in three workspace configurations: normal indexed, no workspace, and exhaustion after initial allocation. 81 exact candidate/baseline comparisons include callback type/order, name/value bytes, positions, and complete error code/reason/offset/line/column/message. A/A is a byte-identical copy of the baseline executable; timing order was shuffled per case; the 693 observations contain per-document CPU/wall nanoseconds and process peak RSS.

| Workload | Candidate CPU median change | A/A drift |
|--|--:|--:|
| Unique siblings 8 | +0.49% | -0.34% |
| Unique siblings 32 | -1.63% | +0.29% |
| Unique siblings 33 | -1.46% | -0.25% |
| Unique siblings 256 | -1.69% | -0.79% |
| Unique siblings 2048 | -1.97% | +0.23% |
| Nested/repeated 8 | +0.57% | -0.29% |
| Nested/repeated 2048 | -0.49% | +0.31% |

Peak RSS medians unchanged. Executable text grew 224 B (27566 → 27790). Preserve the observation but do not promote the patch: the improvement is narrow and small and does not remove either parser pass.

To reproduce: with a checkout of the pinned commit at `./src` and Expat development headers/library available, apply `candidate.patch` in a separate source or generate `xml-fast.c` beside the scripts with `patch -o xml-fast.c src/lib/serialize/src/xml.c candidate.patch`. Run `bash build.sh`, `cp base base-copy`, and `taskset -c <available-core> python run.py`.

Raw observations are in [raw.csv](raw.csv); baseline/candidate medians are in
[bench-summary.txt](bench-summary.txt). The patch is a benchmark fixture, not
a production change. Run the reproduction in a scratch directory: it overwrites
its own `raw.csv`. Negative deltas mean less CPU time per document.
