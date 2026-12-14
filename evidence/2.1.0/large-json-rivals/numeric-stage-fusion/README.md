# Numeric stage gap and an additive fusion test

One x86-64 EPYC 9V74, GCC/G++ 16.2, matched Haswell translation-unit
flags, general AVX2 lanes off for every ConfigForge candidate, pinned
yyjson 0.13.0 (source hash in the earlier evidence). Nothing merged,
released, or changed in the product configuration.

## Before optimizing: measure the exact gap

Two fresh inputs per shape. Same input bytes, ordered binary64 result
against an independent oracle followed by count and checksum on every
timed parse. Separate diagnostic Linux SIGPROF sampling at two
configured periods (1.003/2.003 ms; actual delivery depends on the
OS), with instruction addresses mapped through optimized DWARF inline
frames. Raw sample histograms and mapping buckets are retained. The
sampler is off during the subsequent paired timed trials. Unresolved
system addresses and ambiguous optimized lines are not assigned to a
specific parser stage. Stage fractions are directional, not precise
elapsed component times. The yyjson checked harness builds its DOM
before reading the values; ConfigForge delivers ordered events,
byte/line locations and a separate complete encoding check. These
are matched output receipts, not identical implementation work.

The short-number sampled case used an exponent per token. shared's
digit run, remaining numeric grammar and exponent take **43–48%**
of samples across the two captures, versus **12–13%** in exact
numeric conversion. Its sampled total is 10.55–10.87 ms per file;
yyjson is 5.81–5.86 ms in the same controlled workload. yyjson also
spends much of its sampled work on lexing, not conversion. The
evidence says to prioritize the reading/control side; it does **not**
assign the whole difference to a single function. In the long case
the conversion share increases, and encoding is another real cost.
No correctness shortcut or different order of validation is accepted.

## Experimental combination

[Current yyjson's exponent routine](https://github.com/ibireme/yyjson/blob/6447536015f3d600f3d65323b10976103b337ca7/src/yyjson.c#L4140-L4161)
accumulates while it advances. ConfigForge's current shared exact
reader first scans the exponent digits, then rereads the common
one-to-three-digit exponent. Independently accumulate that bounded
common prefix once without changing the long-spelling original
fallback, overflow, diagnostics, rounding or precision policy.
Compose it with the previously measured strict array cursor, which
reuses structural state rather than constructing an index. Four
arms: shared, cursor only, exponent only, both. yyjson remains a
separate matched-output rival. The prior 4/8-mantissa experiment is
not repeated and none of its trial-specific instructions is used.

26,140 matching typed/event/location/error receipts, including
padded, signed, incomplete, extreme and long exponent spellings.
Each paired timed panel checks ordered binary64 bits for **every**
file and again checks the count and numeric checksum of timed loops.
Independent fresh seeds and binary digests are recorded. Medians
are paired ratios. Bootstrap intervals are exploratory, not release
thresholds. The separate CPU/RSS runs include the preloaded-check
program's file read/startup amortized over repeated parses.

The raw profiles are in samples-raw.jsonl.gz; their decoded SHA256
is b69a773f8f6528cc3b6a253ec9f12ca5cb8b9f5c4ba0053c0f78989102958151.
Recreate the exact parent with reproduce-gap.sh. The stripped
checked-harness files all measure 265,056 bytes; the combined
harness text is +232 bytes versus shared, +64 versus cursor.
These are profiling-harness sizes, not official CLI binaries.

## Results and selection

Paired CPU medians, percentage change; lower is better. The two
numbers are independent panels.

| Shape | Both vs shared scalar | Both vs cursor only |
|---|---:|---:|
| Short, 75% exponent | -16.81 / -17.25 | -1.16 / -3.57 |
| Short, no exponent | -19.33 / -17.19 | -1.69 / +0.15 |
| Short, pretty | -19.60 / -16.86 | **+0.77 / +4.05** |
| 12–19 digits, mixed exponent | -16.01 / -13.48 | **-5.57 / -6.34** |
| 36–88 digits, mixed exponent | -10.62 / -12.94 | -1.48 / +1.26 |

**Do not replace the cursor-only formatted winner or any scalar
default.** The combination is a scoped research candidate for
medium decimal inputs: CPU medians improve ~6% in both panels
relative to cursor only, but both exploratory intervals cross
parity (+0.62% and +10.29% upper endpoints). Buffered wall is
small/inconclusive there against cursor, and exponent-only
failed to show a separate full CPU gain. Most of the difference
versus shared already came from the cursor. A new universal
dispatch or a correctness trade-off is not warranted.

In the medium lane the combined exact check still uses ~60–68%
more CPU than yyjson on this host, while peak process RSS was
about 2.9 MiB lower than the yyjson DOM harness and effectively
unchanged versus cursor (0/-4 KiB paired medians). Do not infer
higher overall performance. To close that remaining gap, prioritize
architectural work that reduces digit/control and data movement
before spending more time on short exponent arithmetic. Encoding
and first-error/event order must be maintained in any fused design.

Both scratch candidates also passed all six focused upstream tests
(JSON5, TOML, Reason, codec edges/check/convert).
