# Strict JSON array cursor: bounded evolutionary trial

Evidence only. No product default, feature threshold, CI gate, release
artifact or target branch is changed. The direct parent is the
[combined strict-trivia/ready-value experiment](../evolution-lexer/README.md);
shared lexical is the broader baseline. All three have the identical
exact numeric implementation.

## Profiling and one design change

On an untimed, separate GCC 16.2 `-pg` probe, the combined baseline
processed 45 million values per layout. The flat sampler mapped
57–58% of samples to the compiled `js_value_ready` region (including
inlined work), 14–17% to scalar UTF-8 and 3–6% to `js_space`. The
instrumented profile is directional and its symbol/call attribution
cannot split inlined lexing, array control and callback delivery; do
not use its timing or individual inlined call counts as release data.
The source trace shows that `js_between` tests the first/separator
state, returns `done` separately, and dispatches generic space before
and after a comma. That's existing work the parser can narrow without
scanning the file twice.

In current [yyjson 0.13.0 source](https://github.com/ibireme/yyjson/blob/6447536015f3d600f3d65323b10976103b337ca7/src/yyjson.c#L5456-L5548),
array element entry and separator handling are different states. This
trial independently implements one cursor with a first-value phase,
followed by a value/separator loop. There is no pre-scan, structural
index, copy, new allocation, speculative batch, or threading.
The same cursor handles whitespace and exact LF accounting before each
relevant byte. Strict JSON checks the dialect once per array; JSON5
keeps its original work, error precedence and trailing-comma behavior.
Value readers and event delivery stay on the existing path. In
particular UTF-8 validation still precedes all events. A broad tape
or format-wide architecture replacement is not justified by this
one profile.

## Controls

- AMD EPYC 9V74, one pinned CPU, GCC/G++ 16.2, C90 strict translation
  units, matched `-O3 -march=haswell` for JSON/number comparisons.
  ConfigForge optional AVX2 probe is off for **all** variants; simdjson
  uses its compiled runtime paths. Scope is one x86-64 host, not ARM.
- Fresh independent master seeds for both panels, nine pairs per shape,
  binary digests frozen before generation, same bytes within each pair.
  All timed files are audited for ordered exact binary64 bits/output
  count, and every timed repeat checks count and aggregate bits.
  Wall/CPU/RSS of CLI and buffered checked wall are separate.
  RapidJSON stable fails the exact-bit requirement on some mixed/long
  values, so its validation-only CLI results never count as exact wins.
- 24,304 differential typed/event/error receipts against shared,
  including 240 directed array boundary and trivia cases. Scalar
  locations, error locations/offsets, types, signed zero, event order,
  JSON5 and malformed inputs are covered by the references.
  Six focused product tests passed in the scratch build.
- Stripped executable 305,224 bytes for all three; `size` text
  293,303 shared / 292,767 combined / 293,471 cursor bytes. Median
  observed CLI RSS of cursor matches shared, is 156 KiB above combined
  in these panels. No mechanism for that process-level delta was
  established; do not say the cursor reduces memory.

Use the original evidence directories for strict source reconstruction
and the pinned rival checkout. `reproduce-cursor.sh` reruns the trial;
`profile-cursor.py` is separate from the timed binaries. Two raw JSONL
panels and their exploratory paired scorecard retain negative results.

## Results and disposition

Paired median percent change (negative is faster), two independently
seeded panels. A slash separates panels, not numerator/denominator.

| Input | Buffered vs shared | Buffered vs combined | CLI CPU vs combined |
|---|---:|---:|---:|
| Large formatted short numbers | **-20.73 / -20.99** | -5.85 / -5.65 | -4.59 / -18.11 |
| Large compact short numbers | -14.39 / -17.21 | -6.22 / -10.21 | -4.85 / -5.80 |
| Mixed numbers | -11.16 / -17.12 | -4.00 / -17.60 | -6.67 / **+8.73** |
| Long numbers | -2.35 / -3.98 | -3.38 / -1.38 | -2.75 / -2.09 |
| Small short-number file | -40.27 / -28.38 | -16.22 / -13.43 | -10.57 / -0.14 |

The clearest large result is buffered formatted arrays: two bands
exclude parity versus broader shared, and medians improve another
~5.6–5.9% against combined (one exploratory interval still crosses
parity for this incremental change). No blanket CPU win: the mixed
CLI turns around, small CLI is startup-sensitive, and several
exploratory bands cross parity. The previously winning formatted
combined implementation stays the fallback/direct comparator.
**Retain this cursor as a scoped candidate, not the default.**

Exact typed rival receipts on large formatted: cursor 7.40/7.27 ms,
yyjson 6.54/6.39 ms, simdjson 4.84/5.04 ms, RapidJSON 5.88/6.11 ms.
No overall rival win. The apparent gain on small buffered checks
does not transfer to small CLI or beat the rivals in buffered work.
This does not yet motivate a whole-document structural index:
the next distinct algorithm should target the evidenced deeper
hot path and not add a scan or memory structure without an ablation.
