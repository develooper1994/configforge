# Two-digit table, compact SWAR, and a fused strict JSON short-real experiment

Scratch evaluation only. No release, deploy, defaults or comparator
semantics changed. Follow the [previous exact source/toolchain recipe](../adaptive-current/README.md).
GCC/G++ 16.2, same Haswell target for number micro wrappers and compared
numeric units. x86-64 EPYC only. Native codec's general AVX2 UTF-8 lanes
are off (same setting in every ConfigForge binary in this run).
Pinned newest published stable [simdjson v5.4.1](https://github.com/simdjson/simdjson/releases/tag/v5.4.1)
e1aec421bdbb6c0c177ba2c7c8ebb353faa11f5b, [yyjson 0.13.0](https://github.com/ibireme/yyjson/releases/tag/0.13.0)
6447536015f3d600f3d65323b10976103b337ca7, and
[RapidJSON v1.1.0](https://github.com/Tencent/rapidjson/releases/tag/v1.1.0)
f54b0e47a08782a6131cc3d60f94d038fa6e0a51.
Study simdjson's separation of digit-block lexing and exact cached-power
conversion, and yyjson's decimal parser's common-case exact paths.
Do not import vendor routine implementations. Cached power
tables were already assessed separately; this round evaluates a
*digit-pair* lookup rather than retesting that old cached-power table.

## Hypotheses and actual results

1. Pair arithmetic: verify two decimal bytes then accumulate in base 100.
   Pair table: same guards, but choose the value from a 256-byte
   nibble-indexed table after both bytes are independently verified.
   SWAR4: bounds-checked four-byte ASCII mask and word arithmetic for
   little-endian, pair fallback elsewhere. These variants share the
   same 18-byte short exact kernel admission and fallback.
2. [The product number lexer](https://github.com/develooper1994/configforge/blob/392629ed6b0db3a57bf08cb5dec13270787b725b/lib/serialize/src/json.c)
   classifies strict JSON grammar and scans the number, then its
   conversion scans the token again. Probe short real tokens with a
   combined lexer/Clinger conversion (existing correctly rounded
   small-power domain, no changed precision). Full original grammar and
   error handling remain authoritative if the probe cannot prove its
   complete typed result. Do not treat integers as reals. JSON5 is
   unchanged. Cooldown tries the same exact path but skips the next
   seven probes after a failed probe; parser-local, never global.

### Matched number kernel (ns/token, median; lower is better)

| Fresh case | Scalar hybrid | Pair arithmetic | Pair LUT | SWAR4 | simdjson SIMD | simdjson SWAR | yyjson |
|---|---:|---:|---:|---:|---:|---:|---:|
| Tiny decimal | 19.30 | 17.14 | 18.33 | 21.88 | 13.73 | 11.82 | 14.32 |
| Short decimal | 18.62 | 19.76 | 21.60 | 26.28 | 13.09 | 12.78 | 16.95 |
| Longer short-domain | 30.92 | 32.38 | 35.46 | 39.17 | 18.10 | 19.56 | 20.84 |
| Mixed | 75.89 | 84.27 | 76.62 | 86.02 | 88.05 | 81.18 | 28.10 |
| Original vendor numeric lexemes | 66.45 | 65.59 | 65.62 | 67.44 | 15.70 | 15.89 | 23.23 |

13 completely new seeded corpora for each synthetic row, 1450 tokens
per corpus. Vendor row is 7 reshuffles of the *unchanged* JSON decimal
lexemes in the pinned RapidJSON fixtures (not new numbers, not
reserialized). Same input per paired round, order randomized. Timed
loop sees preloaded tokens; outside timing each result has the same
binary64 bits as the Python oracle and each timed checksum agrees.
No table default: extra address formation/load costs more than the
multiply on these longer short inputs; arithmetic's tiny win is too
narrow to turn into a global default. SWAR4's extra width and guard work
do not pay on these short tokens. These are experimentally supported
cost hypotheses; no claim of a hardware-counter attribution.

### CLI and memory measurements

| Shape | First fresh CLI series hybrid -> fused CPU ms | Separate fresh CLI series hybrid -> fused CPU ms | First series fastest rival CPU ms |
|---|---:|---:|---:|
| Short (~11 KB, 1024 tokens) | 0.761 -> 0.744 | 0.739 -> 0.695 | 1.355 (RapidJSON) |
| Short-heavy (~2.2 MB, 208000 tokens) | 17.613 -> 15.485 | 16.721 -> 15.242 | 12.192 (RapidJSON) |
| Mixed (54000 tokens) | 8.584 -> 8.849 | 8.862 -> 8.526 | 5.501 (yyjson) |
| Long (16000 tokens) | 5.226 -> 5.615 | 4.842 -> 5.395 | 3.871 (yyjson) |

9 fresh paired documents per row each series, one identical file
for all compiled readers per trial. CLI charges file load and process
launch. The ConfigForge CLI rejects outside config grammar while
the compared call validates common compatible object inputs; yyjson and
simdjson wrappers build DOM, RapidJSON uses full-precision validating
SAX. Same public acceptance and output receipt on this input *subset*;
not equivalent arbitrary typed APIs. Small-file process startup and
memory allocations are part of the measurement; no small-document
universal ranking.

Preloaded first-series large-short check: standalone UTF-8 median
1.047 ms; old raw JSON 14.270 ms, old full memory check 15.271 ms,
fused checked memory 12.978 ms. These independent operations are
not assumed to add/subtract exactly. The improvement exists inside
the parser, not only in CLI startup. Eager fusion handled 207706 of
208000 values in one independent short-heavy document, but handled 0 of
16000 long values and half the mixed values. Every long miss takes
the original parser after wasted probe work. Cooldown reduced long
attempts 16000 -> 2000 but also skipped many valuable mixed hits:
mixed 27157 -> 6155 exact shortcuts. Its overall CLI results did not
recover the loss consistently. Do not enable either fused probe globally.

At the larger short shape the fused CLI RSS is ~2980 KiB vs scalar
hybrid 2976, yyjson 9252, simdjson 8760 and RapidJSON 3712 in series 1.
Stripped fused file 305224 B vs hybrid 301128 (+4096 B);
ELF section text/read-only +1935 B. RSS and speed do not yield a single
score without defined workload weights; report them separately.

## Correctness, opt-in trade-offs and follow-up

- Numeric token test: 100016 differential cases, including all four
  digit patterns, with status/consumed length/result bits unchanged
  to the exact reference. UBSan and feature-disabled checks passed.
- JSON: 12064 structurally different documents had byte-identical
  typed receipts (bits and locations), success/failure reason,
  positions, offsets and message vs hybrid, including JSON5 and
  bad syntax. 53 directed status/diagnostic vectors, plus full
  ordered independent Python bit receipt for the first document of
  each timed shape; paired subsequent memory checks verify scalar
  counts and accumulated bits. Six existing targeted upstream tests
  passed, including JSON5/TOML and codec check/convert.
- No deliberate precision loss used. If a lossy mode is ever added it
  must have a caller-selected name, error/magnitude domain and explicit
  rounding policy; default remains exact binary64. Its error,
  throughput, and memory are a separately labeled trade-off and never
  a point in the exact leaderboard.
- Best next engineering direction: share a strict lexical state and
  exact numeric result/bounds in one traversal for both short and long,
  instead of adding a speculative second parser. Route arbitrary
  precision only when needed. Retain exact position/error precedence,
  signed zero, overflow and integer classification witnesses before
  timing. A word classifier or LUT still requires its own holdout; don't
  tune a new switch against these spent trials.

## Reproduction

Build the parent adaptive-current scratch sources and fresh pinned
archive; run pair-variants.py, fuse-short-json.py and fused-cooldown.py.
In a fresh scratch worktree build the same static codec with GCC 16.2,
Release, `LANES_ENABLE_AVX2=OFF` and validation-only experiment ON.
Set gcc.path to the exact compiler, copy its static archive to
support.a, reuse the parent speed.cpp and current rival wrapper scripts,
then build-pairs.py / build-cooldown.py. Native micro binaries and the
memory/CLI harnesses substitute only the documented numeric and/or
JSON translation units. Fresh seeds are explicit command arguments;
omit to create a new random corpus. Timing artifacts include paired
raw samples. Instrumented route counts used separate untimed binaries.
