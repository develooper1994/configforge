# JSON lexical lab: separate byte classification from value conversion

This is an isolated experiment and CI workflow. It does not change the
ConfigForge parser, its normal CI gates, flags or any release. The scanner
only compares ordered unescaped-quote and outside-string delimiter
positions, plus quote/backslash state. It is not a JSON validator:
UTF-8, grammar, escapes, numeric type, errors and depth still belong
to the actual decoder. No allocation or full structural index is
required by the timed scan; the parity test records exact offsets.

## Number idea

Eight known ASCII decimal digits fit in a 64-bit word (one byte per
character). Check all eight lanes, then merge into two-digit, four-digit,
and eight-digit values without letting carries cross a lane. This is
SWAR. The 8-byte kernel is a block size, **not a digit limit**. A parser
may consume successive complete blocks and a scalar tail, with checked
accumulation (for example, a limit check before multiplying the running
integer by 100,000,000 and adding a block). Out-of-range values must retain
the real parser's exact-type fallback or diagnostic, not silently wrap
or round. Byte order is normalized before arithmetic. For hexadecimal,
validate and map ASCII into four-bit values first, then combine with
shifts; its optimized path is not part of this experiment. Strict JSON
does not acquire hexadecimal syntax; JSON5 and TOML are separate.

The pinned test compares 52,048 decimal8 cases (including all 256 byte
values in each lane) to byte-by-byte arithmetic. This checks the output
and acceptance of the block primitive, not the real parser's numeric
conversion, decimal rounding or its arbitrary-length behavior. The latter
still needs full-document tests with bit-exact reals, signed zero, syntax
and overflow boundaries. Do not credit rejected inputs as speedups.

## Non-number experiment

[Langdale and Lemire's simdjson paper](https://arxiv.org/abs/1902.08318)
distinguishes structural byte discovery from parsing. Here, one AVX2
block classifies 32 bytes of quotes, backslashes and delimiters. Only
set bits feed the state machine. The scalar tail never reads beyond
the actual input. Cross-block runs keep the same quote/escape parity.
This shows which work may benefit from vectorization without rewriting
the decoder or copying its entire input.

Local GCC 14.2 on AMD EPYC 9V74: 24,576 structural cases, exact ordered
positions checked against a byte-wise reference using varied offsets,
lengths, and boundary backslash runs. Scalar, AVX2, and x86-64 ASan/UBSan
all passed (local leak checking unavailable); an intentional digit-output
mismatch fails. The [nine-pair pilot](timing.json) measures only the
structural scan in one process: long plain string spans used ~95% less
CPU, dense structural input was near parity in the median, and tiny
inputs cost ~6.5% more. These are synthetic stage results, not whole
JSON speedup or a result versus simdjson. Prioritize long ordinary-string
spans and measured cutoffs; keep tiny inputs and escape handling scalar
until an end-to-end test earns a change. The decimal8 path has no
timing result here.

## CI / next gate

The branch-only workflow requires actual AVX2 on x86-64 and checks the
scalar fallback and SWAR on ARM64. The sanitizer lane repeats parity.
The negative control has to reject a deliberately corrupted result.
This does not install a production gate or imply ARM NEON coverage.

Before integrating: compare full validation and exact ordered types,
bits, offsets and diagnostics with the existing ConfigForge backend.
Use the shared standards corpus and the same fresh fixtures in every
backend, including nonnumeric strings, escaped quotes/surrogates, UTF-8,
numeric sign/exponent boundaries, and alignment/tail conditions. Record
differences in documented contracts; never skip untested numbers.
Benchmark AVX2, scalar and simdjson doing equivalent validation on
pinned versions. Then use document-size and workload-specific cutoffs.
Measure other formats and their own rivals after the JSON baseline is
stable, rather than treating JSON numbers as a proxy for every codec.

The intentionally mismatching digit receipt is a check of the checker;
it must exit nonzero with the expected diagnostic on every CI runner.
