# One executable, retained JSON and fused TOML paths

Evidence-only lab integration, not a dev/main/default change and not
a ConfigForge 2.1.0 release change. One AMD EPYC 9V74 x86-64 core, GCC
16.2, common Haswell flags on the changed units, optional ConfigForge
AVX2 disabled for every arm. Same linked mixed-pipeline executable
per arm; every timed process handles both JSON and TOML. No rival
ranking here: this is an integration/negative-control comparison,
not a contest between unlike formats.

## Independent pieces and joint arms

- **ref:** the previously retained strict JSON array+mantissa cursor
  with original TOML.
- **json:** the same executable with a strictly bounded early-exit
  path only for signed decimal integer tokens with at least ten digits
  when the existing cursor has already classified the complete token.
  Short numbers, decimal, exponent, overflow fallback and JSON5 keep
  the previous behavior.
- **toml:** the fused 2/8/16 TOML scanner/accumulator, still using the
  old digit staging cap as an acceptance limit.
- **combined:** both new pieces together, with the old acceptance cap
  for controlled corpus parity.
- **capacity:** combined, plus a separate correctness change: delete
  the decimal scratch-cap from the scratch-free TOML radix scanner.
  The input document bound and arithmetic overflow checks are intact.
- **safecap:** holdout-only survivor with the previous JSON
  array+mantissa implementation and the full-width fused TOML reader;
  it does not add the speculative JSON early-exit composition.

## Correctness

The JSON early-exit candidate matched 26,752 exact typed, ordered,
location and diagnostic receipts including i64 limits and suffix
handoffs. The full-width TOML candidate produced 1,432 exact integer
receipts; 496 also accepted by the cap-preserving version, 936
additional valid width/zero-padding/underscore spellings. These
counts are spellings, not unique mathematical values. All 36
directed invalid or overflow cases were rejected. The 63-bit binary
example converted in strict CLI output to **9223372036854775807** as
an integer; the change adds no wider numeric value type. Very long
all-zero prefixes remain bounded by existing input quotas, and
invalid suffix takes precedence over an overflow diagnostic.
The separately benchmarked inputs are accepted by **all** arms, not
credited as a speed win just because another arm rejects.
End-to-end ordered output: each mixed sweep has
typed ordered bit receipts in a separate process, checked counts and
checksum for first/warm parses, and independent same-bytes paired
files. Only in-process parsing is measured for CPU; load and startup
are not included, first sweep is not a cold cache claim.

The no-cap correction is isolated from any 128-bit/BigInt work or new
non-TOML syntax. A behavior change of a formerly rejected valid radix
spelling is explicitly not equated to identical accepted-only timing.

## Outcome and practical next work

| Synthetic workload | Full combination vs reference, warm CPU A/B | Safecap vs reference, third panel |
|---|---:|---:|
| Wide JSON integers / TOML 2, 8, 16 | -24.38% / -23.22% | **-23.95%** (exploratory band -28.18% to -23.32%) |
| Mixed JSON and TOML | -11.06% / -13.44% | **-17.79%** (-22.99% to -13.80%) |
| Common short/decimal controls | +3.11% / +2.86% | +3.33% (band crosses zero: -3.07% to +15.44%) |

The TOML arm is doing most of the measurable work. The guarded JSON
early-return arm does not establish a useful incremental win in the
same mixed executable and some common controls get worse. Prefer
the **safecap** candidate for follow-up (keep previous JSON path,
retain the fused full-width TOML). The common control is still not
a no-regression verdict. Safecap's stripped benchmark executable
size is unchanged at 265,024 bytes; text is 288 bytes smaller than
reference. Median sampled peak RSS deltas were zero in these
comparisons. This is not a blanket application-memory or performance
release claim, and no default was replaced.

Six focused upstream tests passed in the combined capacity scratch
build. The next two independent tasks are a narrowly reviewed TOML
correctness change with cross-platform and no-real/portable tests,
and an **opt-in block sink** for consumers that need homogeneous
numeric output. Benchmark a block sink only under the same ordered
value contract; explicitly verify where callbacks may reject and
what that means for diagnostic ordering before trying any default.
Do not repeat this width/JSON gating experiment unchanged. Reproduce
via reproduce-combo.sh; all raw panels and exploratory intervals
are saved here.
