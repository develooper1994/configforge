# Compact the YAML replay tag, not the scalar text

Experimental working patch on ConfigForge `fa61db90a2570d1f5e19fc2675ccdb3b9fd55313`, libyaml 0.2.5 `2c891fc7a770e8ba2fec34fc6b545c672beb37e6`, Linux x86-64 AMD EPYC 9V74 / GCC 14.2 Release. This does not modify code on either the PR or dev.

Only replay uses the smaller array: aliases refer to completed recordings, whose mapping, sequence and scalar tags have passed `yaml_known_tag` during `yaml_handle`. Accepted strings are no tag, non-specific `!`, or the core prefix plus an allowed suffix. `float` is the longest allowed suffix. The copy still exists because the backing pool can move while recording an enclosing anchor. The unvalidated parser tag is unaffected, scalar text may coexist with the tag, common buffers are not unioned, and allocation strategy, pool storage accounting, limits and validation order are unchanged. A future longer accepted tag must update the replay array bound and add a regression.

## Results

- Unchanged baseline decoder frame **2064 B**, candidate **1840 B** (224 B less), normal **2048 B** candidate gate passed at Release/O3. No inlining split, no compiler optimization level change; these are per-function numbers, not full-call-chain high water. GNU size text column of linked pilot **274584 → 274648 B**, data and BSS unchanged.
- Diagnostic baseline libyaml (2064 limit for observation), compact libyaml, and compact builtin all pass **3/3** standalone tests: 837 format mode executions (XML excluded), 837 CBOR and 552 TLV pairs. Compact libyaml ASan/UBSan also passes 3/3 with instrumentation-only 4096 limit, LeakSanitizer disabled; no sanitized timing claim.
- 60 seeded YAML documents, 240 input/mode combinations, 480 exact status/stdout/stderr comparisons, and 720 fresh process CPU/RSS observations with one-core affinity and isolated A/A runs. Cases include nested aliases with both text and tags, tagged collections/scalars, varied text sizes around 255/256/257, plus ordinary rejected tag diagnostics.
- No reproducible overall speed gain. E.g. plain map SAX 3.030/2.984/3.083 ms medians (A/A/candidate), nested alias SAX 1.263/1.263/1.250 ms, tagged alias select 0.740/0.742/0.772 ms. Treat this as a local stack-budget candidate. Run a focused accepted-tag boundary test and cross-platform stack/behavior checks before adoption; do not change the default backend or automatically merge.

## Reproduce

Use the previous compiler-options reproduction and build the unchanged diagnostic checkout as `base` at 2064 B. Apply `replay-tag.patch` and build again as `compact` using ordinary O3 Release, same backend and options, default 2048 B limit. Run both CTests and then `python3 replay.py` beside the build roots. `replay.csv` is the measured trial. For the supported alternate check set `CF_YAML_BACKEND=builtin`; for sanitizer use `-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie` in compiler flags, `-fsanitize=address,undefined -no-pie` in executable link flags and `ASAN_OPTIONS=detect_leaks=0`.
