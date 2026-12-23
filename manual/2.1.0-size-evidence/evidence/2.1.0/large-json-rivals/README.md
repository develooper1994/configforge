# Large strict-JSON reference, rival comparison and weakness log

Scratch only. Linux x86-64 AMD EPYC 9V74, GCC/G++ 14.2 Release `-O3`,
warm file I/O included, 21 randomized paired rounds per cohort. The
comparison is within common supported strict JSON *object* documents;
matching acceptance/stdout is not proof that different libraries return
identical typed outputs for arbitrary JSON. The ConfigForge check parser
also enforces its config limits. Report denied rows rather than modifying
inputs or awarding a win. This is not a TOML/YAML/CBOR, cold I/O, Windows
or ARM64 comparison or a universal rival ranking.

Check-only = source from #259 after its manifest fix (392629ed) plus
the three C/CMake files of #258 at 09290466, rebuild Release with
`-DLANES_ENABLE_AVX2=ON -DCF_CODEC_VALIDATION_ONLY_EXPERIMENT=ON`.
Fused = same build plus `fuse.py` (shared AVX2 ASCII-prefix validator
for large input after an ISA/OS check, preserving full UTF-8 validation
and scalar fallback). No wider global compiler target. `large.py`
generates 1/4/16 MiB plain ASCII and about 4 MiB escape, multilingual
and numeric cases. Build `measure.c` with gcc -O2; CPU is user+system
and peak RSS is from wait4 via this small C launcher. Timed trials do not
include gprof instrumentation. The two cohorts use seeds 20261214 and
566127; every input has an exact digest and both configurations had
identical status/stdout/stderr on seven cases. Separate gprof sampling
observed `wide_ascii_run` in the 16 MiB path.

Check-only → fused ASCII median CPU: 4 MiB 13.804 → 10.216 ms and
10.935 → 8.776 ms (~26%, ~20%); 16 MiB 47.384 → 41.839 ms and
39.218 → 31.654 ms (~12%, ~19%). Peak RSS unchanged (4736/17024 KiB).
Stripped codec 259504 → 267696 B; text +6528 B. Dense UTF-8 and escaped
case gains not stable across initial two cohorts. Not a claim that SIMD
improves all large inputs; no new defaults or release modifications.

## Competitor pins and work charged

Use the repository pins: yyjson `6447536015f3d600f3d65323b10976103b337ca7`
(src/yyjson.c and .h), RapidJSON `24b5e7a8b27f42fa16b96fc70aade9106cf7102f`
(headers), simdjson `9c003534b1be3bc4f1322bfa7a770a7ffbf247d9`
(singleheader/simdjson.cpp and .h). Build `rival_check.cpp` with one of
`-DYY` plus the C library, default RapidJSON header-only, or `-DSIMD`
plus simdjson.cpp; use G++17 and `-O3 -DNDEBUG`. yyjson and simdjson
use validating DOM modes; RapidJSON uses SAX with encoding validation
and full precision. Each reads and allocates the file inside the timed
process; simdjson's required padding is allocated/filled within that
same timing, and parser instances are reused across file arguments.
The process reports acceptance, no value serialization. Record both
different internal work (DOM vs discard/SAX) and equal checked outcomes.
Separate open dataset copies are not committed; fetch them by these pins.

- RapidJSON original `bin/data/{sample,menu,webapp}.json`.
- yyjson original `test/data/json/test_yyjson/{long_string,long_space}.json`,
  plus `test/data/json/test_parsing/y_object_{basic,long_strings,string_unicode,with_newlines}.json`.
- Every original input included unchanged; `vendor-input-sha256.txt`.
  RapidJSON sample hit ConfigForge's depth limit; two yyjson files
  have top-level arrays outside the config-object contract. All three
  remain in raw results as not comparable, not fast failures or wins.
  The other six vendor files accepted. Their short one-process values
  include startup and are not used to rank large parser throughput.
- `compare.py` generates medium random documents at seeds 997,
  4562 and 18238 (7000 mixed rows each) and runs those and the same
  large cases through all pinned binaries. No selection by benchmark
  winner, mutation search or attacks. Compare includes only all-accept
  cases with byte-identical status output.

| Accepted case | ConfigForge fused CPU ms | Fastest rival CPU ms | ConfigForge peak KiB | Rival with lowest peak KiB |
| --- | ---: | ---: | ---: | ---: |
| ASCII 4 MiB | 7.717 | yyjson 5.940 | 4736 | RapidJSON SAX 5632 |
| ASCII 16 MiB | 29.784 | simdjson DOM 19.598 | 17024 | RapidJSON SAX 17920 |
| Escaped 4 MiB | 15.121 | RapidJSON SAX 7.520 | 4736 | RapidJSON SAX 5632 |
| Dense UTF-8 4 MiB | 10.594 | simdjson DOM 6.254 | 4736 | RapidJSON SAX 5632 |
| Numeric 4 MiB | 147.161 | simdjson DOM 9.227 | 4736 | RapidJSON SAX 5632 |

On the three random seeds, fused CPU 8.394–9.440 ms versus minimum
rivals 4.691–5.634 ms (match individual rows in raw receipts).
Fused peak RSS 1792–1920 KiB versus smallest rival 2688 KiB. These scopes
show a RAM advantage, not a speed or universal memory win.

## Ranked weaknesses and pinned code lessons

1. **Decimal conversion dominates numeric JSON.** Same-workload
   gprof sampled in-binary time ~60% in cf_text_to_f64 and ~26% in
   big_mul_u32. Current code accumulates both a 64-bit mantissa and big
   integers even for short significands, then the limited exact
   single-operation fast case sends the benchmark's exponents into
   multiprecision. The rival code, at the exact tested pins:
   [simdjson compute_float_64](https://github.com/simdjson/simdjson/blob/9c003534b1be3bc4f1322bfa7a770a7ffbf247d9/singleheader/simdjson.cpp#L15657)
   adds a cached power and wide integer multiplication path;
   [yyjson](https://github.com/ibireme/yyjson/blob/6447536015f3d600f3d65323b10976103b337ca7/src/yyjson.c#L4300)
   uses a cached rounded significand approximation and exact fallback;
   [RapidJSON](https://github.com/Tencent/rapidjson/blob/24b5e7a8b27f42fa16b96fc70aade9106cf7102f/include/rapidjson/internal/strtod.h#L229)
   tries a small fast route, then DiyFp, then a BigInteger correction.
   Do not take a permissive strtod shortcut or trust one generator.
   Compare exact binary64 bits, consumed span, signed zero, underflow,
   overflow and locale/grammar. A bounded host multiply/compact
   precomputed exponent path must preserve the portable fallback.

   Existing #238 P-7 numeric source delta alone, no benchmark/gate edits:
   **144.678 → 119.354 ms CPU** in its own 21-pair cohort. A second
   scratch variant delayed constructing the big integer until digit
   20 or conversion actually needed it: **118.298 → 93.935 ms CPU**
   in another paired cohort, peak RSS unchanged. Direct numeric-API
   differential: 30,013 bit-for-bit value/return/end matches against the
   P-7 build, including signed zero and representational boundaries.
   Still nowhere near the ~9 ms rival row and not a production decision.
2. **Escape validation decodes and encodes ignored values.** Separate
   sample: js_string, cf_text_esc_decode and cf_text_utf8_encode were
   the visible in-binary costs. Check-only can avoid encoding bytes
   that the sink never sees, but still validate escape and surrogate
   rules and preserve error offsets; keys and conversion need values.
3. **Dense Unicode is not the ASCII prefix workload.** Vector prefix
   returns to scalar at the first non-ASCII byte. Profile sample is
   sparse but includes scalar_utf8_valid and js_string. A full vector
   Unicode validator is a separate candidate; keep deterministic invalid
   byte/line/column precedence and the existing portable fallback.
4. **Respect document limits and preserve the RAM advantage.** The
   unequal depth policy belongs in a capability table, not a speed
   result. Small clean wins are useful, but do not buy them by growing
   resident buffers, silently broadening acceptance, or using a new
   dispatch path that is untested on ARM.

`numeric-trial.patch` is the test copy of #238's numeric source-only
change; `lazy.py` applies after it. `lazy-bench.py` expects the pre-lazy
P-7 archive at `p7-numeric.a`, the final archive at the ordinary CMake
build path, compile_commands.json and the two binaries. All algorithms
and rival aids here stay on the evidence branch. 2.1.0 and release
benchmarks remain unchanged.
