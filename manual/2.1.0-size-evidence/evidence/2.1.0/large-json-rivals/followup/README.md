# Large JSON follow-up: rival techniques, exact math, and remaining gaps

**Numeric correction:** The scratch wide/compact bounds were wrong at full integer width. [Correction and audited remeasurement](../number-micro/README.md) supersede these numeric results for release decisions; historical observations below are retained.

Scope: a scratch ConfigForge 2.4.0 research candidate, **not** a product
branch, merge, default change or 2.1.0 gate. Follow the
[previous setup and rival pins](../README.md) on the same x86-64 AMD EPYC
9V74 with GCC 14.2 and Release -O3. ConfigForge accepts strict object
documents and implements config-specific checks; yyjson and simdjson use
validating DOM, RapidJSON uses validating full-precision SAX. The timed
process reads the same file, performs its check and prints the same
acceptance witness; no claim of identical typed results across libraries
or universal wins. The current ConfigForge variants were also checked for
byte-for-byte diagnostic and normal conversion parity separately.

## Lessons from pinned primary source

- [simdjson](https://github.com/simdjson/simdjson/blob/9c003534b1be3bc4f1322bfa7a770a7ffbf247d9/include/simdjson/generic/numberparsing.h)
  converts a fit-in-word significand with a cached power and wide product
  rather than looping through multiword long division.
  [Lemire's paper](https://arxiv.org/abs/2101.11408) explains the exact
  rounding requirement and why a floating estimate alone is insufficient.
- [yyjson](https://github.com/ibireme/yyjson/blob/6447536015f3d600f3d65323b10976103b337ca7/src/yyjson.c)
  combines a small Clinger path with a cached wide multiply, and uses its
  big integer when the cached result is ambiguous. Its string reader
  also scans ordinary bytes separately from escape decoding.
- [RapidJSON number conversion](https://github.com/Tencent/rapidjson/blob/24b5e7a8b27f42fa16b96fc70aade9106cf7102f/include/rapidjson/internal/strtod.h)
  takes fast, DiyFp and exact BigInteger paths.
  [Its string reader](https://github.com/Tencent/rapidjson/blob/24b5e7a8b27f42fa16b96fc70aade9106cf7102f/include/rapidjson/reader.h)
  recognizes simple escapes via direct indexed classification, sending
  Unicode elsewhere. The ConfigForge experiment recognizes a small
  strict-JSON set by switch, count-only; escaped Unicode, diagnostics
  and materializing output remain on the old path.

## Implemented scratch variants

1. **lazy** is the previous exact big-integer deferral with P-7 power
   batching, building on the earlier 'fused' large-string baseline.
2. **interval** keeps grammar and short exact paths. A Python integer
   generator builds a 97-entry cache for decimal exponents -48..48.
   For exponent e, a positive exact power lies in
   [lo, lo+1) * 2^scale, where lo is a normalized 64-bit floor.
   Multiplying both interval bounds by the complete <=19-digit
   significand (one unsigned 128-bit multiply and one addition)
   brackets the exact decimal value. Both must round to the same
   binary64 number, with ties to even. An interval crossing a binary
   exponent or with different rounded ends falls back. No decimal
   rounding, third-party source copy, dependency or loss of digits.
   The multiply and both endpoint results stay below 2^127 because
   the significand is <10^19; final ldexp is exact in the accepted range.
3. **interval-escape** adds only the count-only simple escape route.
   Same source cursor and capacity check as before; Unicode, JSON5,
   errors and decoded output are still handled by existing code.
4. **wide** adds coverage for exponents -343..308. Subnormal values
   are rounded directly to the 2^-1074 lattice, not rounded to a
   normal significand and then rounded a second time. Ambiguous results
   or overflow use the old path. The cache cost is assessed separately.
   All fast math is compiled out without supported 128-bit unsigned
   arithmetic and binary64. Native ARM, MSVC and portability have not
   been qualified by these runs.

## Optional user-selected decimal rounding (idea, not enabled)

Binary64 already rounds to a representable value; this proposal is a
*separate, deliberately lossy precision policy*, not a relaxed claim
about exact parsing. Defaults stay unchanged. If pursued, mode and
decimal precision must be explicit (including ties policy), retained
integers unaffected, and the entire token still validated. Keep signed
zero/overflow semantics explicit. Test max error, throughput, binary
size and reserialization separately, excluding it from all exact
rankings. Confine it initially to a caller-selected read-only analytics
path, not ConfigForge's universal config resolver, identifiers or
financial numbers that require exact decimal fidelity.

Before a lossy option, try an exact interval for long numbers: retain a
leading prefix during the lexical scan and bracket the omitted suffix.
Use a value only when **both** bounds round identically; otherwise feed
the original token to the existing exact path, including midpoint and
range behavior. This addresses the same work the opt-in idea targets
without changing default precision. Measure extra scan cost on
ambiguous paths, not just the favorable path.

## Reproduction

From the previous scratch images, keep the unmodified 'fused' executable
and the 'lazy' executable and static archive (as lazy-numeric.a). Replace
the numeric source temporarily with the output of interval.py applied
on top of the previous lazy script; build configforge_codec and save
the executable as interval and archive as interval-numeric.a. Keep
those snapshots; apply escape.py and build as interval-escape. To build
wide, restore lazy numeric source only, run wide.py, rebuild and copy
the executable as wide and archive as wide-numeric.a. Run contest.py
first, then wide-contest.py, from the parent benchmark working directory
with the same large-data input files, rival binaries/fixtures, build
compile commands and bit-probe.c. Holdout seeds, checks and hashes are
in the scripts and recorded samples. Log CPU=user+system, wall, and
wait4 peak RSS per invocation. Exclusions are labeled rather than edited
or silently removed.

## Results

All values below are medians of 21 invocations per binary and input.
Original pinned variant, vendor fixtures (including refusals), and three
original random seeds are in compact samples. The wide set adds two
new seeded numeric cohorts with heterogeneous exponent, signed, integer,
long-significand and subnormal values. These are independent of the
repeated-token corpus and mix failure-to-accelerate routes on purpose.

| Case (wide phase) | Lazy CPU ms | Compact + escape CPU ms | Wide CPU ms | Fastest rival CPU ms | Wide peak KiB | Smallest rival peak KiB |
|---|---:|---:|---:|---:|---:|---:|
| numbers-4MiB | 101.594 | 16.261 | 16.856 | 8.937 (simdjson-dom) | 4748 | 5632 |
| numeric-holdout-46719 | 201.366 | 178.244 | 54.056 | 10.684 (yyjson) | 3724 | 4608 |
| numeric-holdout-199253 | 192.411 | 173.099 | 55.466 | 11.209 (yyjson) | 3724 | 4608 |
| escaped-4MiB | 16.572 | 8.649 | 7.797 | 8.745 (rapidjson-sax) | 4748 | 5632 |
| dense-UTF8-4MiB | 11.615 | 11.867 | 11.563 | 6.886 (simdjson-dom) | 4748 | 5632 |


- In the two compact-phase escape-heavy rounds the isolated simple
  escape path was 17.041 -> 7.978 and 17.104 -> 8.105 ms CPU, in both
  rounds ahead of the fastest rival's median on this one synthetic
  workload. The wide-phase rerun shows the same direction, not a claim
  about all escaped or Unicode text.
- Dense Unicode still loses on CPU. So does materializing numbers in
  the broader held-out mixes. Very long significant decimals and
  ambiguous products still fall back; typed output, float formatting,
  end-to-end conversion throughput, tiny-object speed and other
  formats are not established by the check benchmark. Fastest-rival
  “accept” aligns only at the stated contract.
- Exact bit/status/consumption comparisons covered 114,842 tokens for
  compact and 126,892 for wide against lazy. Of those, 102,828 and
  114,038 respectively also matched Python's binary64 result.
  Each phase additionally checked 39 status/stdout/stderr observations
  and 14 successful byte-identical strict codec conversions.
- Stripped x86-64 sizes (bytes): established fused 267696; lazy 271792;
  compact 271792; compact+escape 271792; wide 279984. Wide adds 8192
  file bytes and 8928 text+read-only bytes over compact+escape, and
  12 KiB peak RSS in the measured cases. Preserve the smaller option
  on constrained targets until real input mixes and budget justify
  the larger cache. These are process RSS observations, not a heap
  attribution. Stack certificate: largest audited serialize frame
  1760 bytes, parser converter 944 bytes, 2048-byte gate passes.
- Source benchmark prioritization: extract the tested strict escape
  path first; keep compact/wide exact numeric paths separate as
  candidates. Do not promote until feature-off, scalar, ARM64 and
  cross-format equivalence tests and target budgets are verified.

Portable compile control: with GCC's 128-bit feature macro undefined,
the numeric translation unit built under the same strict C90 flags;
it contained no cached interval symbol or 128-bit multiply relocation.
This is not an actual non-x86 execution. On the wide EPYC build,
targeted upstream tests unit.test_numeric, unit.test_json5,
codec.check, and codec.convert passed (4/4).
