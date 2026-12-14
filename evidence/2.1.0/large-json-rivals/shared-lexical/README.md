# Shared strict-JSON numeric scanner: exact lexical facts and conversion

This study is an EPYC 9V74 scratch experiment, **not** dev/main, a 2.1.0
gate, a default change or a universal rival claim. Same published stable
versions as the [preceding experiment](../pair-fusion/README.md):
GCC/G++ 16.2, simdjson v5.4.1, yyjson 0.13.0 and RapidJSON v1.1.0.
Matched Haswell target for the substituted number/JSON units. The
whole-codec native build has optional AVX2 UTF-8 lanes off.

## Root cause and independent alternatives

The previous eager short probe improved a homogeneous short-number file,
but when it missed it added lexical work before original lexing and
conversion. For an observed 16,000-long-number corpus its hit count was
0; even cooldown changes did not reliably remove the slowdown. The
[state-of-the-art simdjson implementation](https://github.com/simdjson/simdjson/blob/v5.4.1/include/simdjson/generic/numberparsing.h)
and [yyjson implementation](https://github.com/ibireme/yyjson/blob/0.13.0/src/yyjson.c)
are useful because their parsers retain number facts for conversion rather
than falling back immediately to a fresh full syntax scan. No rival
source was copied into this experiment.

- **Shared scalar** retains up to 19 decimal digits, total digits and
  fractional length while the strict JSON grammar consumes the token.
  Small exponents are reconstructed from a separately bounded 1–3
  digit span. In-range integer classification (including INT64_MIN) is
  unchanged. For binary64 it first uses the existing exact short
  domain, next the exact cached power interval with an upper and lower
  rounding bound, then the existing converter on the original span if
  not provable. Above the baseline kept-digit cap, large exponent
  spellings, leading insignificant zero prefixes, and unproven fits
  never depend on truncated precision. JSON5 keeps its original reader.
- **Shared + SWAR8** changes only digit block scanning/accumulation on
  bounded complete eight-byte words. It has the same number reducer,
  field/layout semantics and fallback. Other platforms retain the
  scalar loop; no unaligned cast, out-of-span load or padding dependency.
- Negative zero, large integer classification, finite binary64,
  diagnostic precedence and source positions are part of equivalence.
  No loss of precision is permitted for speed.

Untimed uptake: of 54,000 mixed tokens, exact full magnitude 35,727,
exact prefix bounds 18,239, original fallback 34. Of 16,000 long tokens,
15,955 exact prefix intervals and only 45 original fallbacks. Different
from the eager probe's zero hits on long input: the lexical phase and
exact prefix are shared before conversion. Counters were built
separately and were never timed.

## Paired results and limits

The frozen-hash binaries use a new seed and fresh document for every
pair (9 trials per shape, two independent series). Same source
bytes for all versions in that trial. Times are not selected from only
the fastest sample. CLI validates a common compatible object subset;
it reads from disk in-process. In-memory tests produce binary64
receipts in source order; data is already buffered, UTF-8 validity is
still included in the checked lane. The first full document of each
shape is independently checked for ordered binary64 bits against
Python for each reader; every measured memory input also checks scalar
count and bit checksum. Diagrams of outputs are not claimed identical
for other APIs, object policies or arbitrary invalid documents.
RapidJSON's published stable had different ordered or aggregate bits
on mixed and long documents; logs retain the cases and omit RapidJSON
from exact typed ranking on those two shapes. Acceptance alone is
not treated as correctness equivalence.

| CLI paired median CPU savings vs hybrid | Series 1 shared | Series 2 shared | Series 2 SWAR8 |
|---|---:|---:|---:|
| Short small (1024 tokens) | -0.47% | -5.06% | +7.81% |
| Short large (208000 tokens) | +6.38% | +3.76% | -10.94% |
| Mixed (54000 tokens) | **+21.72%** | **+23.24%** | +15.58% |
| Long (16000 tokens) | **+15.55%** | **+19.19%** | +22.15% |

The aggregate CPU medians (not median of paired savings) on mixed
CLI are 8.527 -> 6.675 ms, and 9.074 -> 6.952 ms. Long is
5.300 -> 4.411 ms and 5.077 -> 4.238 ms. Pairwise and aggregate
medians can legitimately differ on noisy startup/I/O inputs; preserve
both. The large short CLI aggregate medians disagree about direction
(16.192 -> 15.423 and 15.708 -> 17.155 ms), though buffered scalar checks
improved in both seeded series; do not call the short CLI stable.
Shared SWAR8 buys a little more long-case speed but loses against
shared scalar on mixed and large-short; no universal vector default.

| Same buffered binary64 task | Shared median across series | simdjson | yyjson |
|---|---:|---:|---:|
| Mixed | 5.521 / 5.541 ms | 6.201 / 5.884 ms | 2.831 / 2.829 ms |
| Long | 3.133 / 2.983 ms | 5.063 / 4.715 ms | 1.446 / 1.373 ms |
| Short large | 13.664 / 13.880 ms | 8.892 / 8.937 ms | 8.135 / 8.047 ms |

The scalar route is ahead of simdjson for measured mixed and long
typed input only; yyjson still wins the buffered CPU comparison.
Checked parsing is compared with output count and values, not a
validation-only vs DOM-materialization speed claim. Algorithms and
internal storage still differ. First-series CLI peak RSS mixed/long:
shared 2340/2212 KiB, hybrid 2336/2208, yyjson 5412/4516 and
simdjson 4544/3520. Stripped codec 301128 -> 305224 B; text/rodata
reported 292032 -> 293303 B. Native SWAR8 text/rodata 294127 B.
These are single-host observations, not a general advantage or ARM result.

## Correctness and next target

24,064 normal/edge JSON and JSON5 documents gave identical public
error and ordered typed receipts, including integer boundaries,
signed zero, subnormal/overflow and long spellings. The shared scalar
also matched with UBSan and with the compiler 128-bit macro undefined.
53 directed strict checks, all held-out typed numeric checks and
six upstream focused tests (codec edges, Reason, TOML, JSON5, check,
convert) passed. No blanket mathematical proof claimed and no lossy
rounding added. Any deliberately approximate mode must be an
explicitly selected separate policy with stated error bounds and
separate benchmark, not a faster result in the exact ranking.

The next candidate to carry forward is shared scalar, not unconditional
SWAR8. First verify portable/ARM64 and exact cross-format regressions,
then profile remaining validated JSON grammar / event / location cost
because shared numeric facts already address the duplicated long
scan. Use independent long/short/mixed datasets and actual project
input distributions before selecting a shape-specific default.

Reproduction: restore the preceding scratch setup and original
json.c from its exact baseline + its documented text experiments.
Run fuse-shared-json.py, then shared-swar8.py if desired, and copy
numeric-shared.c to numeric-shared-swar8.c for the companion link.
Build the parent static library under GCC 16.2 Release with
LANES_ENABLE_AVX2=OFF, then use this directory's build-pairs.py,
build-swar8.py, and build-shared-rivals.sh. Raw inputs are recreated
from per-trial seeds in the JSONL logs; hashes and frozen binary
digests are included. The earlier discussion on threading remains
design only, not part of these single-threaded results.
