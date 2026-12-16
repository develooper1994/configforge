# Remove repeated YAML alias budget work

Baseline ConfigForge dev `ee13d7401ac5a294f229d7aca3fd62add13aeaca`.
This evidence records an isolated candidate, not a dev merge. It follows the
successful earlier approach of eliminating a redundant pass rather than
making redundant work faster.

## Repeated work and functional constraints

Before emitting any alias events, the decoder must check two cumulative
budgets: number of emitted events and total copied scalar bytes. The latter
previously rescanned each completed anchor's record array for every alias.
The patch lazily caches **only the immutable byte total**, never permission
to replay it. Both budget checks remain in their original order and still
apply on each alias before any event is emitted. An anchor redefinition
overwrites the old phase state and receives a fresh total. An open (cyclic)
anchor still refuses replay. The first replay and the following emit pass
are unchanged apart from a small state check/update.

A YAML recording is immutable after closing even though replay can append
to a different open recording and grow the array. No alias pointer is
retained across that growth. Reuse the existing per-anchor depth slot once
the anchor closes (plain C union of native fields, not wire encoding).
Keep a non-caching fallback if the computed size cannot roundtrip through
the 32-bit field. No new heap allocation, new limit, or public ABI change.

In the wide alias fixture, a 4,200-element sequence plus its open/end
events is visited 18 times by the old budget pass. The candidate visits
the immutable record range once: **71,434 redundant record visits**
removed per decode (4,202 × 17). It does not skip validation or emission.

## Evidence

Native AMD EPYC 9V74 x86-64 VM, GCC 14.2, CMake Release, default built-in YAML.
Each median pairs the same seed/document and identical in-memory consume
work; two independent cohorts with 12 seeds each, variant order alternated.
Negative means less CPU time. The hardware performance counters were not
available on this host; Cachegrind statistics below are a separate model.

| Fixture | First cohort | Independent cohort |
| --- | ---: | ---: |
| Large anchor, repeated | −6.06% | −4.15% |
| Tiny anchor, repeated | −3.31% | −2.38% |
| One alias | −0.60% | −1.67% |
| No alias | +2.99% | +0.22% |

The signs/magnitude on graph controls are not a regression/no-regression
proof. On the independent large case, the third and tenth ordered paired
deltas were −5.56% and −3.22%. Requested storage and event counts agreed on
every fixture. Two cohorts matched 96 full CLI dumps plus 120 paired
redefinition/nested alias and rejection checks (2 valid, 3 invalid per
seed). Built-in YAML and selected codec checks passed. Linked executable
`.text` grew 128 B; the stripped file stayed 259,504 B. Native anchor and
scanner sizes are in `anchor-size.txt`.

### Cache model: where misses appear, and where they do not

Valgrind 3.24.0 Cachegrind, 64-byte lines, I1 32 KiB/8 ways, D1 32 or
64 KiB/8 ways, LL 8 MiB/16 ways. Instrumented only the measured decode,
not I/O or warmup, using identical seed 97351 on both variants.

- Large repeated anchor, 32 KiB D1: simulated **D1 read misses
  93,661 → 62,221 (−33.6%)**; data reads 5,482,528 → 5,411,113; instruction
  refs 20,789,513 → 20,218,034. I1 misses 354 → 355; simulated LL data read
  misses remained 1,487.
- 64 KiB D1: same large case D1 read misses 93,100 → 61,666.
- Tiny anchor: D1 read misses unchanged at 75, even while instructions
  decreased. The no-alias control was identical in simulated counters.
- This is a model of the tested workload, not a measurement of the actual
  processor or a claim that all YAML workloads lose one third of misses.

## Reproduce / retain

Build `configforge_codec`, `test_yaml`, and `configforge_serialize` in
separate `base` and `git` source copies of the baseline. Apply
`lazy-yaml-alias-budget.patch` only to the latter. Use identical flags.
Compile `probe.c` with GCC `-O2 -std=c89 -pedantic-errors` against each
staged header tree and its static serialization archive with `-lm`;
name binaries `probe` and copy the codec as `codec` into each source root.
Run `python3 measure.py /path/to/parent 28817` and again with `43501`.

For cache simulation use `fixtures.py sim 97351` and compile
`cache-probe.c` likewise, adding the Valgrind include root, as
`probe-cache`. Run each once under Cachegrind with
`--instr-at-start=no --cache-sim=yes --I1=32768,8,64 --D1=32768,8,64 --LL=8388608,16,64`;
repeat with D1=65536,8,64. Save outputs `sim/<case>-<D1_bytes>-<base|git>.cg`
and extract with `summarize_cache.py sim`.

Before promoting, rerun exact correctness on alternate YAML backends,
ILP32 and BE; use native counter-enabled runners for hardware evidence
when possible. If the extra branch hurts single/no-alias workloads
consistently, do not merge. For other formats and core parser arenas,
instrument repeated scan visits, allocated capacity by growth generation,
copied bytes and final live bytes separately. Never remove a validation
pass until the observable diagnostics and bounds are proven unchanged.
