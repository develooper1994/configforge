# Bounded 4- and 8-digit scalar decimal loops

Evidence-only ConfigForge research on one AMD EPYC 9V74 x86-64 host,
GCC/G++ 16.2, and matched Haswell flags for the JSON/number
translation units. Both widths read only inside the remaining
19-digit prefix budget. This is scalar, not SWAR/SIMD. The exact
conversion and fallback, integer types, exponent grammar, signed zero
and error precedence are unchanged; JSON5 is unchanged.

The inspiration is [yyjson 0.13.0's unrolled integer/fraction
reader](https://github.com/ibireme/yyjson/blob/6447536015f3d600f3d65323b10976103b337ca7/src/yyjson.c#L3725-L3775).
The independent candidate uses guarded short spans rather than its
full layout. The unroll0 control skips rechecking the known delimiter
without adding unrolling; shared is the existing exact scalar reference.
All four perform the same observable work.

## Correctness and experimental controls

- **27,571** matching typed, event-order, location and error receipts,
  including run-width and 19-digit prefix limits, malformed suffixes
  and strict C90 compilation. The digit-run microbench separately
  checks all its sampled outputs against an independent accumulation
  oracle. Both document panels audit ordered binary64 outputs on each
  file and count/aggregate checks in timed batches.
- Runtime flags and latest-stable [rival pins](../array-cursor/cursor-environment.txt)
  match the previous checked comparison. Stable RapidJSON is excluded
  when exact output bits differ. CLI validation and checked in-memory
  typed output are distinct contracts, not a cross-ranking.
- Each full panel uses one pinned CPU, nine fresh paired files per
  shape, randomized measured order, binary hashes frozen before
  inputs, and identical bytes in each pair. Raw timings, peak RSS and
  output checks are archived. The microbench has nine independent
  pairs per width class and does not time the CLI or file reading.
- All stripped files are 305,224 bytes. The size tool's text metric
  grows **344 bytes** for 4 and **528 bytes** for 8 vs shared. The
  scalar delimiter control has no text change. Median observed
  CLI peak RSS is unchanged in the measured pair groups. This
  says nothing about ARM or released packages.

## Isolated digit runs

Median ns/run, low is better. Real JSON numbers can have two shorter
runs separated by a decimal point, before exponent and conversion.

| Contiguous digits | shared | scalar control | unroll 4 | unroll 8 |
|---|---:|---:|---:|---:|
| 1–3 | 5.33 | **3.58** | 5.89 | 5.65 |
| 4–8 | 10.07 | 8.94 | **7.37** | 9.47 |
| 9–19 | 16.93 | 16.83 | 16.67 | **13.67** |
| 20–128 | 39.22 | 39.85 | 38.89 | 39.29 |

The long row is practically similar, not an established win. Relative
to the scalar delimiter control, 4 on 4–8 saves ~18%, and 8 on 9–19
saves ~19%; on 1–3, avoiding the redundant byte check is better than
expanding the loop.

## Whole-document result

No width establishes a broad improvement on held-out documents.
Against shared, on 12–19 significant digit documents the paired
buffered medians are -2.23% / -0.87% for 4 and -5.24% / -1.95%
for 8, but exploratory intervals include parity. For large short
compact inputs, 4 gives +4.61% / +0.02% and 8 +0.21% / -1.32%.
CLI short-file comparisons are startup-sensitive, and the large
short compact CLI result for 8 reverses between rounds. The
delimiter-only control looks interesting on large short inputs
(CLI CPU -9.08% / -6.23% by paired medians), but it loses in the
buffered long lane (second round +8.13%). It is not a general
replacement either. Keep both scoped historical winners intact.

For the exact medium buffered workflow, yyjson and simdjson are still
faster than all candidates. No optimization admitted to the product
or to the numerical fast path. Do not repeat these widths unchanged
hoping for a lucky panel. A structural preclassification that knows
a contiguous span without repeated lookahead could revisit this
idea, but first demonstrate a removed pass or enough contiguous work.

The regenerated file SHA256s match the timed files. In the two large
short compact panels, ~66.5% of contiguous retained digit runs are
shorter than four and only ~3.8% reach eight. A number with eight
digits split at its decimal point need not have an eight-digit run.
This explains why a narrow microbenchmark win need not carry into
a short-decimal parser; it is not by itself a cycle-cost attribution.

Both four- and eight-step scratch builds passed six focused product
tests apiece (JSON5, TOML, Reason, codec edges/check/convert).
The source and evidence can be reproduced with reproduce-unroll.sh;
run-shapes.py checks the digest for each reconstructed file.
