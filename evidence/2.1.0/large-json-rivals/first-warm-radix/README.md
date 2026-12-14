# First/warm parse: early JSON integers and fused TOML radix

Research only, on one AMD EPYC 9V74 x86-64 CPU, GCC/G++ 16.2,
with comparable Haswell flags, latest stable yyjson 0.13.0
as the exact JSON typed-output rival. No dev/main change, no default,
no 2.1.0 dependency. The winning reference lane remains in the
[previous mantissa study](../mantissa-cursor/README.md).

## Measurement protocol

1. Freeze binaries, take two independent master seeds, and use nine
   fresh inputs per shape per panel. Identical bytes and typed result
   for each pair; randomized reader order. One pinned CPU.
2. Each fresh process reads its input into RAM and performs **no
   parser work before the first timed parse**. The typed output audit
   is in a separate process, and normal OS page caching is deliberate.
   The first parse is not a cold disk, cache flush, or CPU-temperature
   measurement. ConfigForge's timed checked entry still validates UTF-8
   with its original precedence. yyjson produces a DOM and delivers
   the corresponding ordered outputs; implementation work is different.
3. After first parse, use at least 120 ms of untimed parsing in that
   process, followed by a measured batch (14 JSON / 8 TOML repetitions).
   Check repeat output count and bits. Record process CPU and wall time
   separately and process peak RSS after first and after hot phases.
   Thermal state, clocks and shared-host load are not controlled.
4. Report medians of paired ratios. The bands are exploratory 95%
   bootstrap percentile intervals, not release or regression gates.

## Strict JSON: return the integer from the already classified cursor

The 9-digit option exits only after consuming a complete small signed
decimal integer; the 19-digit option checks the complete bit range,
including INT64_MIN. Neither starts a speculative second scan. Point,
exponent, too-wide integers and malformed cases still use the same
path as the exact array+mantissa baseline. 31,696 exact event/type,
location, consumption and diagnostic receipts match all alternatives.

Paired CPU change versus the current array+mantissa cursor:

| Case/variant | First parse, A/B | Warm, A/B |
|---|---:|---:|
| Short signed integers, early9 | -1.15% / +0.36% | -3.61% / -3.66% |
| Wide signed 64-bit integers, early19 | **-8.43% / -7.90%** | **-6.51% / -9.80%** |
| Short signed integers, early19 | +13.25% / -3.33% | +1.87% / -4.28% |
| Plain decimals, early19 | +3.04% / ~0% | +0.76% / -0.11% |

Warm wide-i64 intervals exclude parity in both panels; one first
interval includes it. Short early9 is promising but the first and
warm consistency is not sufficient for a default. Keep earlier
decimal/scientific and short-int paths as references; retain early19
as a scoped wide-int challenger only. yyjson still leads. Integer
benchmark binary early19 gained 320 text bytes, and alignment rounded
the total stripped file by +4 KiB. No claim about a shipped binary.

## TOML 2/8/16: the big win is eliminating the second pass

The stock code validates and copies digits (minus separators), then
rereads and converts with division/multiplication checks. The shift-only
control retains the second pass. For base 2, 8, or 16, with a valid digit,
the unsigned limit quotient equals UINT64_MAX shifted right by the
radix width. The fused scanner accumulates while it checks punctuation
and underscores, without staging or rereading the digits. It defers
the overflow diagnostic until syntax has been checked, preserving
the existing capacity limit and precedence. 8,204 typed and diagnostic
receipts match baseline and shift-only, including long invalid cases.

Paired CPU change versus stock TOML for valid nondecimal arrays:

| Radix | First parse, A/B | Warm, A/B |
|---|---:|---:|
| 2 | -24.51% / -25.00% | -28.51% / -26.67% |
| 8 | -21.07% / -21.03% | -16.75% / -19.54% |
| 16 | -30.66% / -26.83% | -31.40% / -31.60% |

Shift-only yielded small and inconsistent full-path changes. Fused
binary and hex warm bands exclude parity; one octal warm band does
not. Same host, scoped arrays only, no claim about all TOML. Median
observed peak RSS is unchanged here. In the stripped benchmark
binary the fused path is the same file length, with 288 fewer text
bytes than stock. It is a candidate for broader decimal/mixed and
ARM validation, not a change to the defaults.

### Existing binary-width limit discovered and not hidden

The stock tested real-enabled build accepted 39 binary digits, then
rejected 40 and 63 as malformed even when the values are signed-i64
representable. The token staging cap is smaller than the largest
representable binary spelling. [TOML 1.0 integer grammar](https://toml.io/en/v1.0.0#integer)
permits non-negative binary values and recommends lossless acceptance
of signed 64-bit representable integers. This is an independent
compatibility limitation, reproduced before any variants; not caused
by the optimization. Keep it as a separate correctness problem.
The valid throughput lane explicitly uses binary inputs at or below
39 digits; rejection is checked separately, never counted as speed.
JSON/JSON5 grammar was not expanded. Block delivery is not included;
it needs a separate opted-in consumer contract.

Each of early9, early19, shift-only and fused radix passed six focused
upstream tests in isolated scratch builds. Run reproduce-early-radix.sh
for the source generation, probes, panels, and tests.
