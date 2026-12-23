# Number-only kernels, matched ISA plus strict JSON smoke

This is an isolated 2.4 research branch. No parser option, production PR,
status gate, precision change, 2.1.0 action or universal rival win is
implied. Earlier wide/compact exploratory timings used an incorrect
native-width bound and must not be used as release evidence.

## Correction and experiments

- A full product may occupy all 128 bits. Do not shift by 128 in the
  binade test (there can be no crossing beyond the full type width).
  In the subnormal path, a requested shift of exactly 128 falls back;
  only a shift strictly greater than 128 can round the entire enclosure
  to zero. Both endpoints fit: value <= 10^19 and normalized power's
  rounded-up bound <= 2^64, so their product is below 2^128.
- In the prefix experiment, keep the leading 19 significant digits
  and count the remaining digits. For a positive complete token, the
  magnitude lies between the prefix and prefix+1, at the adjusted
  exponent. Use the result if both exact-rounded bounds agree; if not,
  replay the original token through the existing multiword calculation.
  Values that lost nonzero digits past the legacy limit do not take this
  route. No changed rounding policy. This is not the proposed opt-in
  lossy decimal mode.
- An additional word-at-a-time route uses SWAR to classify eight digits
  after the prefix is full. It reads only inside the span; it does not
  parse or round multiple numbers at once and is not SIMD. It helps
  only the long cohort and costs time in the mixed microbenchmark.
  Keep it experimental rather than applying it everywhere.

## Like-for-like scope

All readers parse identical preloaded decimal tokens into binary64,
and emit an accepted/bit pattern receipt verified against Python
outside timing; timed sums and rejection counts are also checked.
RapidJSON originals are 410 untouched numeric spellings extracted
from upstream JSON through parse_float, not reserialized values.
No JSON traversal, I/O, formatting, allocation of inputs or startup
inside timed loop. 13 shuffled paired rounds, one pinned EPYC 9V74
CPU for the harness, eight seeded/fixture cohorts, GCC/G++ 14.2,
same -O3 -march=haswell for the matched numeric translation units.
The production-compiler diagnostic cohort is labeled separately.

- [simdjson pin](https://github.com/simdjson/simdjson/blob/9c003534b1be3bc4f1322bfa7a770a7ffbf247d9/include/simdjson/generic/numberparsing.h):
  Haswell padded number routine (native SIMD digit kernel), same
  library's padded fallback routine (SWAR), and Haswell bounded
  routine as a separate scalar control. Padded input is provided to
  all; accepted corpus is checked for bit equality, not a statement
  that unbounded and bounded APIs have identical error contracts.
- [yyjson pin](https://github.com/ibireme/yyjson/blob/6447536015f3d600f3d65323b10976103b337ca7/src/yyjson.c):
  official number routine, not array/DOM traversal. No claim about
  its SIMD dispatch from the measured result.
- [RapidJSON pin](https://github.com/Tencent/rapidjson/blob/24b5e7a8b27f42fa16b96fc70aade9106cf7102f/include/rapidjson/reader.h):
  one root number, full-precision SAX; keeps root scanner/handler,
  so treat as broader workload, not a pure number-kernel ranking.
- Untimed on 6144 long-41–110 inputs: ConfigForge SWAR processed
  40,822 eight-digit blocks; simdjson SIMD and SWAR each dispatched
  54,708 times; the bounded simdjson routine dispatched 0. These
  counters are separate binaries, never the basis of elapsed results.
  The algorithms perform different work per digit-block call.

## Results: matched ISA, ns/token (lower is better)

| Corpus | ConfigForge lazy | Exact prefix | Prefix + SWAR | simdjson SIMD | simdjson SWAR | yyjson |
|---|---:|---:|---:|---:|---:|---:|
| Short decimal | 35.17 | 32.03 | 39.99 | 19.55 | 19.52 | 20.12 |
| 15–19 significant digits | 646.51 | 68.87 | 90.56 | 21.22 | 25.27 | 29.99 |
| 20–40 digits | 1070.96 | 95.13 | 116.07 | 109.00 | 110.35 | 40.56 |
| 41–110 digits | 2476.64 | 156.29 | 141.60 | 179.47 | 191.52 | 62.53 |
| Mixed | 1462.20 | 88.90 | 102.99 | 85.40 | 89.81 | 40.82 |

Seven cohorts of 6144 plus 410 original numeric spellings: 43,418
observations per variant matched Python (including some duplicate
spellings in the fixture). A separate 60,896-token suite compares
ConfigForge status, consumption and bit patterns against lazy.
Numeric translation unit also passed that suite with UBSan enabled
and in the compile-time no-128-bit build. Four targeted repository
tests passed (numeric, JSON5, check, convert). These are not ARM
qualifications or full release tests.

Targeted same-codec strict JSON: CPU 103.910 -> 12.013 ms with exact
prefix, then 10.225 ms with SWAR in the long cohort; mixed
63.445 -> 7.151 -> 7.006 ms. Equal check status and stdout/stderr.
Peak RSS 3584 -> 3596 KiB long and 1920 -> 1932 KiB mixed. Stripped
executable 271792 -> 279984 bytes; wide table explains the
step, with no further increase for prefix/SWAR in this build. This
is a directional local smoke, not a full benchmark or a rival ranking.

## What to do next

1. Advance the exact prefix experiment first; it accounts for most
   of the win and has no loss of precision. Test Linux ARM64/MSVC and
   x86 feature-off paths with the same I/O/limits and full suites
   before promoting. Evaluate collapsing both interval bounds into one
   multiplication and reducing wide cached table cost independently
   (split hot/rare powers), preserving exact behavior.
2. Short numbers/fixtures and mixed inputs still favor yyjson. Profile
   lexical accumulation and small-exponent dispatch, then measure a
   short-digit block parser separately. Keep retrospective counters
   for which path runs and compare SIMD with SIMD, SWAR with SWAR;
   report even if gains are inconsistent. Do not enable unconditional
   SWAR. Try moving entry to word-at-a-time code behind a length/span
   signal and test an independent holdout before default selection.
3. Before a universal/full throughput comparison, pair equal typed
   work, equivalent strict validation and memory accounting in each
   reader; compare all formats separately on supported architectures.
   Delay lossy rounding: the bulk of this improvement was possible
   without it, and changed precision cannot compete in the exact lane.

## Reproduction

Recover the source setup in the parent records. Beginning with the same
lazy+CMake+escape source, snapshot numeric-lazy.c and lazy-codec plus
lazy-numeric.a. Apply the **corrected** wide.py (calls interval.py) and
save numeric-wide-fixed.c, wide-fixed-codec and wide-fixed.a. Apply
prefix.py and snapshot numeric-prefix.c, prefix-codec and prefix.a.
Apply digits-swar.py and snapshot digits-codec and digits.a. Copy
bit-probe.c and measure.c from parent; put pinned competitor sources in
rival/{yyjson.c,yyjson.h,simd,rapid}. Build the compiled-config/portable/
UBSan runner via cf-micro-build.py and rivals with build-rivals.sh.
Run micro.py for product flags, then matched-build.py and micro.py for
the shared target. count-paths.py and numeric-json-smoke.py are
separate executions. Counter build may annotate simdjson locally; no
modified source enters timed binaries or the repository.

## Rotating blind inputs

After freezing all reader binaries and ConfigForge source variants
(recorded SHA-256), a cryptographically chosen master seed yields 39
different input files (13 rounds each for short, long, mixed; 1,600
fresh tokens per file). Every reader receives that round's identical
file. Every value is checked independently against Python before timing;
no mismatch in the finite lane. Each timed order is randomized, inputs
are loaded before timing, and tokens/second are not mixed with I/O.
The checked seed and file digests permit an exact audit; omit the seed on
subsequent runs to get a new corpus. No source or binary was changed
between the first random run and the accepted finite lane.

| Rotating corpus | ConfigForge exact scalar prefix | ConfigForge prefix + SWAR | simdjson SIMD | simdjson SWAR | yyjson |
|---|---:|---:|---:|---:|---:|
| Short | 27.98 | 40.76 | 14.06 | 15.11 | 16.14 |
| Long, 36–128 digits | 196.97 | 142.34 | 299.80 | 327.73 | 83.50 |
| Mixed | 118.09 | 131.79 | 163.23 | 153.65 | 38.97 |

All values ns/token (13-round medians). On the first fresh long
paired file, untimed counters verified 11,568 ConfigForge SWAR
and 7,851 each simdjson SIMD and SWAR paths; bounded simdjson 0,
all identical checked checksum. The scalar ConfigForge prefix has no
SWAR routine and disassembly of its numeric path showed no packed
vector arithmetic; scalar floating ABI instructions are not SIMD
parallel parsing. It beats the measured simdjson lanes in this
fresh long data, not yyjson, and loses to simdjson on the fresh short
data. In the fixed mixed cohort it did not beat simdjson SIMD, so
do not generalize the rotating mixed win.

The first run stopped correctly when its mixed generator exceeded the
finite binary64 range while the independent oracle treated infinity as
a value. On a separate untimed control **all eight readers rejected
all 10 overflow candidates**. This was a harness contract mismatch,
not a parse failure. The original seed, partial outcomes, aborted
check and rejected samples are retained; the new finite performance
lane bounds exponent via the chosen decimal-point position before
running any reader. The correction does not depend on relative speed.
