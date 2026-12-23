# Local mantissa cursor, with separate numeric type lanes

ConfigForge research only; no runtime/default, release, main or dev
change. Verified GCC/G++ 16.2 and pinned yyjson 0.13.0 on one AMD
EPYC 9V74 x86-64 host. The shared stage profile and previous one-pass
exponent challenger are [separate recorded evidence](../numeric-stage-fusion/README.md).

## Design and correctness

The old exact reader calls the retained-digit helper once for the
integer part and again for the fraction. Both calls do independent
prefix/scan bookkeeping. This variant uses one local byte pointer
and one bounded 19-digit magnitude prefix through both parts.
The decimal point extends the byte bound by one without increasing
the digit budget. Once the retained prefix is full, we only
advance to the boundary and keep the full token length. The token
selection, exact rounding, integer limits, signed zero, exponent
reader, JSON5 grammar, and the old full-span fallback are unchanged.
No approximation, table, SIMD, or speculative repeat of the 4/8
digit experiment. A four-arm comparison keeps shared, previous
array cursor, mantissa-only, and array + mantissa. A separate fresh
comparison also includes the previous array + exponent candidate.

30,255 exact typed/location/event/error cases matched, including
the 18/19/20-digit transitions, leading/negative zero, malformed
fraction, exponent boundaries, JSON5 and long numeric fallback.
Both variants pass all six focused tests. Every balanced timed
panel uses disjoint generated file digests, the same bytes per
reader, ordered exact outputs plus checksum and count before/while
timing. Integers are compared as signed-64 outputs, preserving the
exact mathematical result; yyjson's distinct unsigned-tag storage
is normalized only for positive values representable in int64.
The floating lanes check exact IEEE-754 binary64 bit receipts.

## Main factorial experiment

Percent paired CPU change, includes amortized process startup and
file read, then the same ordered typed processing. The two numbers
are independent panels; a lower value is better.

| Shape | Array+mantissa vs shared | Array+mantissa vs cursor |
|---|---:|---:|
| Short, 75% exponent | -17.59 / -17.30 | -3.02 / -7.08 |
| Short, no exponent | **-22.25 / -29.44** | **-6.79 / -5.36** |
| Short formatted | -17.80 / -19.82 | -1.01 / -3.50 |
| Medium mixed exponent | -16.24 / -14.33 | -3.96 / -6.23 |
| Long mixed exponent | -5.74 / -11.64 | -3.97 / -0.29 |

The strongest scoped result, short decimals with no exponent,
also beat cursor-only by 4.76% CPU in the third holdout (paired
exploratory interval -11.49% to -0.52%) and the older array+exponent
by 8.12% (-11.88% to -3.28%). The two earlier panels had -6.79% and
-5.36%, but only one exploratory band excluded an increase. Keep
the new combined parser as a scoped candidate; retain all previous
defaults and comparator routes. The previous combined exponent
candidate is not clearly overtaken for formatted and medium inputs.
YY still takes less CPU on every measured family. In these direct
checks the candidate uses lower process peak RSS than the yy DOM
harness, which does not imply a general memory advantage or
identical data structures.

Both combined stripped **benchmark executables** are compared under
the same flags: array-only 265,056 bytes and array+mantissa 260,960
bytes. The text metric drops 480 bytes. This is not a new release
binary size claim. Process peak RSS roughly unchanged versus array
cursor for the short-noexponent case.

## Split by the user's number classes

Two separate seeded panels per category, not a pooled score. CPU
improvement relative to the previous array cursor:

| Type lane | Change, panel A / B | Disposition |
|---|---:|---|
| Short signed decimal integers | -3.84% / -3.34% | Direction is encouraging; both intervals cross parity |
| Mixed-width signed 64-bit integers including limits | +0.14% / -3.95% | Inconclusive; no integer-wide win |
| Short decimals without exponent | -6.79% / -5.36% | Narrowest surviving lane; independent holdout -4.76% |
| Only scientific notation, short | +1.63% / -3.74% | No repeatable signed CPU advantage |
| Only scientific notation, 12–19 digits | -4.18% / -2.46% | Both intervals cross parity; no win vs prior fused candidate |

The intended numeric taxonomy is **value kind** (signed integer,
binary64) plus **spelling** (fixed decimal, scientific, radix).
A token written with an exponent is scientifically spelled even if
its mathematical value is integral. Do not mix signed 64-bit integer
counts with binary64 comparison. Separate overflow and rejection
tests from throughput on accepted inputs.

### Non-decimal bases are format-gated

Eleven end-to-end codec controls passed. In JSON5, hexadecimal
positive and negative values return the correct integer while octal
and binary forms are refused. In TOML, tested 2/8/16 prefixes and
binary digit separators return the expected ordinary integer.
Strict JSON rejects all three prefixes. This follows
[RFC 8259 §6](https://www.rfc-editor.org/rfc/rfc8259#section-6),
[JSON5 §6](https://spec.json5.org/#numbers), and
[TOML integer grammar](https://toml.io/en/v1.0.0#integer).
This is a verified capability matrix, **not** a radix performance
claim and not an extension of JSON. Any speed experiment should
separate radix and syntax and preserve rejection, integer limits,
and full typed values before adding a specialized kernel.

Reproduce the main experiment and prior holdout with mant-setup.sh.
Then run typed-int-build.py, typed-int-trials.py and its generated
script for two independent panels. Run pure-scientific.py and
its generated script for two independent scientific panels.
The subgroup scorer and base-controls.py record separate outcomes.
