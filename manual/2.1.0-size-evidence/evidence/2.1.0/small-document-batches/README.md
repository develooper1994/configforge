# Tiny mixed-document checking (2026-12-14)

Evidence only. ConfigForge f74779ccee4a4ada01e7b74e91ede6dcbad031cb5; Linux x86-64 AMD EPYC 9V74, GCC 14.2, Release build, local warm filesystem. Corpus: 700 generated files, 14,340 bytes payload in total, evenly distributed across JSON, JSON5, TOML, YAML, INI, Java properties and CBOR. This is a deliberately tiny-document test, not production throughput. Run `benchmark.py` from a scratch directory after building `base` from the pinned tree and `candidate` from the same tree with `fstat-experiment.patch` applied. The patch is a throwaway Linux-only comparison (regular file size hint instead of end/start seeks), not a change proposal. `verify_batch.py` reuses the benchmark corpus and the unmodified base.

| Mode, 700 files | Median elapsed ms |
| --- | ---: |
| Existing CLI, one process per file | 989.574 |
| Existing CLI, groups of 64 | 18.259 |
| Existing CLI, one invocation with 700 paths | 3.627 |
| fstat variant, one invocation with 700 paths | 3.684 |
| Scratch streamed manifest wrapper, groups of 64 | 64.700 |

11 repetitions each, randomized within benchmark cohort; wrapper cohort separate. CPU (user+system) 3.259 vs 3.099 ms for single batched baseline vs prototype with overlapping ranges; no repeatable end-to-end improvement established by fstat. Stripped sizes both 259504 bytes; text +392 B in prototype. No hardware counters; syscall tracing blocked by the sandbox, no claimed call-count measurement. Stdout, stderr and return code match on 709 mixed valid/invalid/missing/boundary cases; stdin was separately checked for both binaries. Bytes otherwise read the same way. No claim of cold I/O/storage or ARM performance.

The NUL-manifest Python adapter proves bounded streaming, not a product feature or a proposed dependency: 64 files and 48 KiB argv per child, 4096 path bytes, 100,000 names, and a per-child deadline. It passes six grouped checks, holding order and outcomes on valid/mixed inputs, filenames with spaces, newlines and option-like names, and rejecting malformed manifests. It starts one codec process per group, not a single codec process for the whole manifest. If a later malformed record is detected, earlier committed groups may have completed. Production direction: a bounded native manifest reader inside the single executable with no helper subprocess, ordinary argv retained, no cached document contents, and measured parity/benefit. For manageable argument lists, use the **already available** `configforge-codec check file1 file2 ...`; no new flag is needed. The option and optimization tracks stay outside the 2.1.0 release gates.
