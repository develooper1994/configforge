# ConfigForge: struct layout research and JSON pilot

Baseline: `ee13d7401ac5a294f229d7aca3fd62add13aeaca` (dev). All candidates
in this directory are experimental patches, not enabled code. Benchmarking
changes one private structure at a time; it does not change the public ABI,
output format, resource policy, compiler optimization level or parser rules.

## What to try, and when

| Method | Good candidate | What can go wrong |
| --- | --- | --- |
| Natural alignment / padding census | Measure actual `sizeof`, alignment, member offsets and array stride before moving fields. Reorder private fields; keep positional initializers correct. | Decreasing padding on LP64 may do nothing on ILP32; field order in a public struct is ABI even when total size stays fixed. |
| Hot-field grouping / shorter offsets | Group members read together. For x86, small displacements can shorten instructions even when the object size cannot shrink. Check assembly and named sections, then the linked package. | Different ISAs have different addressing; a shorter instruction on one ISA may not generalize. Smaller text can leave the distributed file exactly the same size. |
| Hot/cold and phase splitting | Use when profiles show normal work repeatedly crossing lines or allocating/touching fields needed only for errors, rare features or a different phase. | Extra pointer loads, calls, overlapping lifetimes or a new allocation may cancel the gain. For a stack cursor touched once per document, prefer simple reordering first. |
| Dense records, smaller indices and flags | High-cardinality arenas, lookup/index nodes and event arrays. Prove bounds and sentinels, then compare the actual stride and aggregate bytes. | Implicit widening, reallocation of borrowed pointers, offsets beyond a 32-bit arena, and extra masks/branches can cost more than saved bytes. Avoid implementation-defined bit-field layout. |
| AoS / SoA / AoSoA | AoS when consuming all fields of one event. SoA or bounded blocks when the next stage scans just one or two fields across many events. | Transposing input, separate gathers, lifetime/ownership and extra passes cost time and memory. Make the same downstream work visible in both benchmark rows. |
| Scalar replacement and code generation | Inspect GCC/Clang before introducing scratch/pointer abstractions. Compare inlining and scalar replacement with and without LTO as separate experiments. | Passing a whole struct by address may inhibit scalar replacement; manual splitting can interfere with optimization or accidentally increase stack frames. |
| Alignment for SIMD and cache lines | Use a documented align contract on internal arrays only if it pays its stride/space cost. Measure both aligned and naturally unaligned inputs. | Forced alignment inflates arrays/stack. Shared false sharing is a separate multi-threaded problem; a per-decode private scanner has no evidence of it. |
| Binary formats and host order | Explicit width and byte order at input/output boundaries. Fixed-width portable loaders, unaligned-safe copies and compile-time architecture selection where available. | Never cast arbitrary input to a native struct, serialize padding or compare semantic values via raw struct bytes. Packing is not an endian fix. |

Primary references:

- [Chilimbi, Davidson & Larus, PLDI 1999](https://www.microsoft.com/en-us/research/publication/cache-conscious-structure-definition-2/):
  reorder by temporal affinity and split when the working set warrants it;
  speedups from the paper do not transfer to ConfigForge without measurement.
- [Hagog & Tice, GCC layout research](https://research.ibm.com/publications/cache-aware-data-layout-reorganization-optimization-in-gcc):
  compiler layout transformations are profile-dependent; a paper is not
  proof that a given GCC release implicitly reorders this type.
- [LLVM SROA source](https://llvm.org/doxygen/SROA_8cpp_source.html) and
  [GCC warnings](https://gcc.gnu.org/onlinedocs/gcc/Warning-Options.html):
  use compiler/assembly evidence, not an assumption about scalarization
  or a policy of eliminating every padding warning.
- [Arm AAPCS32](https://github.com/ARM-software/abi-aa/blob/main/aapcs32/aapcs32.rst)
  and [AAPCS64](https://github.com/ARM-software/abi-aa/blob/main/aapcs64/aapcs64.rst):
  layout depends on the target ABI; byte order is independent of pointer width.
- [Linux unaligned-access guidance](https://www.kernel.org/doc/html/latest/core-api/unaligned-memory-access.html)
  and [false sharing](https://docs.kernel.org/kernel-hacking/false-sharing.html):
  use natural alignment by default. On genuinely shared structures use
  `perf c2c` and `pahole` where supported, rather than blindly adding padding.
- [Intel layout transformations](https://www.intel.com/content/www/us/en/developer/articles/technical/memory-layout-transformations.html):
  SoA can improve contiguous field-wise SIMD but is not a default for cursors.
- [simdjson tape](https://simdjson.org/api/0.4.0/md_doc_tape.html) and
  [yyjson implementation](https://github.com/ibireme/yyjson/blob/master/src/yyjson.c):
  compact logical records are worth considering for retained/batched data.
  A tape/DOM and ConfigForge's immediate events are different workloads.
  Do not allocate a tape just to reuse its layout in the SAX-style reader.

## Candidates

- JSON A: move the existing inline key buffer to the end of private
  `js_scan`. JSON5 uses the same type. The buffer is **not** classified as
  cold: it is written while decoding ordinary keys.
- JSON B: move `depth` and the format-mode flag next to tracking/output,
  with diagnostic context later and the key buffer at the tail. This is a
  co-access hypothesis from source review, not a field-access profile.
- The earlier minimal native GCC 14.2 `-O3` object probe for A was
  **15,858 → 15,698 bytes** (GNU size text class, −160 B). The struct stayed
  352 B / alignment 8, and the compiler-reported decode frame stayed 448 B
  in that build. `json5` moved from offset 348 to 92. These numbers are
  separate from the hardened CMake Release build below.

## Reproduce the JSON comparison

Use separate source copies of the baseline for `base`, `A` and `B`,
with the two patches from this directory applied only to their matching
copies (for example `git apply /absolute/path/A.patch`). For each of the
three source directories (called `D` below), use the same GCC and CMake:

```sh
cmake -S "$D" -B "$D/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCF_BUILD_TESTING=ON -DCMAKE_C_FLAGS=-fstack-usage
cmake --build "$D/build"
cc -O3 -std=c89 -pedantic-errors -I"$D/build/staged/include" "$E/probe.c" "$D/build/libconfigforge_serialize.a" -lm -o "$D/probe"
cp "$D/build/tools/bin/configforge-codec" "$D/codec"
```

`E` is this evidence directory, and the three source copies must be siblings.
Run `python3 "$E/measure.py" /path/to/the/parent > raw.csv` on a quiet native
machine (optionally use taskset to fix a CPU). Each workload gets 12 seeded
inputs; each seed uses the same bytes, same work and all three variants in
counterbalanced order. Each probe samples the first call in a fresh process
after reading the input, then four untimed warmups and repeated in-memory
decodes. This does not flush the page cache or establish cold CPU caches.
The timed event consumer counts events, while actual CLI dumps compare output
bytes, types and locations; invalid cases compare status and diagnostics
separately. No I/O or CLI output is timed in the decode comparison.

## Next steps before production

1. Use exact parity and compare independent fresh runs, wall/CPU, process
   peak RSS, emitted executable sections and file size, and constrained-target
   stack/size. Measure both key-heavy and no-key/short documents before
   promoting a candidate. Retain results that do not win.
2. Check native AArch64 plus an independent x86-64 compiler (GCC/Clang);
   verify ILP32 and actual big-endian correctness under QEMU where native
   runners are unavailable. QEMU is not evidence of native CPU time.
   Include key scratch growth and nested container tests; verify public ABI and
   on-disk bytes have not changed.
3. Inspect TOML's inline path/name arrays and high-cardinality
   `toml_node` separately; YAML inline key vs alias/level state deserves
   separate phase and end-to-end measurements. INI's cursor already fits
   in a small object, so profile string/section/parser traffic first.
   For XML compare passes and dependency costs before changing its state.
   For CBOR/TLV keep host representation independent of wire order.
   Do not automatically port a JSON field order across formats.
4. If cursor-only gains top out, measure a bounded key/event block
   (AoS vs SoA) with the same consumer and exact event order, charging
   allocations, copy cost, retained capacity and small-document latency.
   Keep the public streaming callback and byte/error contracts unchanged.

## Hardened Release results, first cohort

Linux 6.18.64, AMD EPYC 9V74 x86-64 VM, GCC 14.2.0, CPU affinity index 2.
CMake Release used `-O3` and the repository's default hardening. Python
3.12.16 generated 12 seeds starting at 77901. The first cohort shuffled
case order within each seed and rotated variant order by case position;
for exact replay add `77901 --initial-order` to the command above. The
default runner counterbalances each case exactly across all six orders.
The observed scheduler noise and short-call timer granularity limit claims.

| Measurement | Baseline | A | B |
| --- | ---: | ---: | ---: |
| JSON object, GNU size text class (B) | 16,206 | 16,110 | 16,110 |
| Linked codec executable `.text` section (B) | 180,822 | 180,694 | 180,694 |
| Stripped codec executable file (B) | 259,504 | 259,504 | 259,504 |
| GCC per-function stack report for `js_decode` (B, bounded, not peak) | 464 | 464 | 464 |

Warm CPU time, median paired change vs baseline (negative is better);
each pair uses the same input. These medians are **not** release claims.

| Input | A | B |
| --- | ---: | ---: |
| 4 MiB string | −6.4% | −3.7% |
| Small document | −1.1% | −0.5% |
| Key-heavy | +1.8% | +0.2% |
| Escape-heavy | +1.8% | +2.4% |
| Number-heavy | −0.1% | +0.1% |
| JSON5 | −0.2% | −0.7% |

For example, A's large-string warm readings varied from −21.2% to 0.0%
between the third and tenth ordered pair. First calls for very small
documents are near clock granularity and are preserved as raw observations,
not an improvement/regression judgment. All 72 successful fixture dumps
and 48 invalid-input diagnostics agreed byte for byte for A and B. The
event counters matched throughout. No peak-RSS, native ARM, or BE candidate
timing claim. Neither layout is selected for production.

## Extending beyond JSON

Independent compile-only screens using the same hardened Release flags:

| Candidate | Before: GNU size text class | After | Delta |
| --- | ---: | ---: | ---: |
| TOML: path stack / two inline name arrays at end | 31,932 B | 31,836 B | −96 B |
| YAML: inline key, level and alias-index arrays at end | 11,771 B | 11,659 B | −112 B |

The TOML/YAML patches are separate, still exploratory, and do not prove
speed, linked-file savings or that the layouts are better across targets.

Local CTest on the base, A and B: 372 passed per build, three optional recipe
tools were skipped and the same two Unix-socket checks failed in the sandbox
(`doctor.pull`, `example.serve`, local listen not permitted). All 13 targeted
TOML/YAML/codec tests also passed after applying the two format-tail experiments
together with JSON restored to baseline. That targeted run does not validate
their independent timing or every supported build profile.

To summarize the raw tables without pooling different work, run
`python3 "$E/summary.py" "$E/raw.csv" "$E/holdout.csv"`.

Stripped executable SHA-256, base/A/B respectively:

- `dc603432f36d4e2f7df408ef8937d293e44f50dc47edfbc5c20b7c9f5af9d3b9`
- `4e48fc8b3ee3e71b006c260d1d2007d70ff2853cfde6b99a93a151b383bdaebf`
- `160cf44da3db7c5fc0e0b8cef7467c1ec5fce356e8e9998ddc02fc06b10dc8a0`

## Independent holdout and decision

Twelve new seeds starting at 90141, with each workload using each of the
six variant orders exactly twice. The initial large-string warm result did
**not** reproduce: paired medians were +0.77% for A and +0.01% for B
(vs −6.4% and −3.7% initially). All holdout warm medians were within
−1.3% to +1.6%. Across both cohorts, 144 valid dumps and 96 invalid
diagnostics matched between all three variants. Keep the four patches,
sources and raw readings as evidence. Do not change the production parser
or release claims on the strength of this run. Next prefer a layout change
that reduces the stride of a high-cardinality record or the stack footprint
of a constrained target, and check it on native ARM64 as well as x86-64.
