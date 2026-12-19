# Strict JSON: validation without materializing discarded string values

An opt-in experiment for the 2.4.0 P-3 plan. Configure a **static** build
with `-DCF_CODEC_VALIDATION_ONLY_EXPERIMENT=ON`. Default remains OFF.
It affects only strict JSON through `configforge-codec check`. The
whole-file UTF-8 precheck, same decoder/escapes/keys/numbers/top-level shape,
and same diagnostics remain. Values that the CLI sink ignores no longer need
a decoded buffer or second scan; allocation failures for storage now not
needed do not occur. Normal decode, conversion, JSON5 and other formats keep
their paths, and the optional hook is not present in the OFF binary.

## Updated against the shared JSON projection hook

The CLI remains a separate opt-in consumer for the planned experiment.
On dev `d67e2669016c18531a6ee0eff9565bdebe501352`, it now reuses the
single private projection hook from #291 instead of adding a second
decoder branch for ignored strings. It requests no integer-position
observations. The JSON benchmark option is not required to enable the
CLI experiment. Both options default OFF; shared builds must reject the
CLI experiment when explicitly enabled.

```sh
cmake -S . -B build-discard -DCMAKE_BUILD_TYPE=Release \
  -DCF_CODEC_VALIDATION_ONLY_EXPERIMENT=ON
cmake --build build-discard --target configforge_codec codec_pairs
ctest --test-dir build-discard -R '^codec\.' --output-on-failure
python3 bench/json-check-pilot/check-shared-hook.py \
  "$PWD/build-plain/tools/bin/configforge-codec" \
  "$PWD/build-discard/tools/bin/configforge-codec"
```

The paired test checks status and both output streams for normal JSON,
late syntax/encoding errors, explicit stdin, JSON5, TOML, and a dump
control. The tests compare the same paths and exact output; they do not
model allocation failure in buffers that are deliberately no longer
allocated. The performance data below are historical, not measurements of
this integration. Recheck runtime, allocation and native platform gates
before any future production promotion.

## Reproduction and acceptance

Use `f74779ccee4a4ada01e7b74e91ede6dcbad031cb5` as the unmodified product
baseline. Build both source trees with GCC 14.2 / Release, no LTO or PGO.
In a temporary work directory put `baseline`, `candidate`, and an original
source checkout as `src`; compile `gcc -O2 measure.c -o measure`.
Run `python3 bench.py` and `python3 bench.py --seed 73037`. The raw
receipts below 5 workloads include two independently shuffled rounds with
21 paired repetitions, warmed local filesystem, AMD EPYC 9V74.
Peak RSS is Linux wait4 from a small compiled launcher, not a sampled
Python parent's value. Not an ARM/Windows result or a rival benchmark.

| Workload | CPU median ms, A baseline → candidate | CPU median ms, B baseline → candidate |
| --- | ---: | ---: |
| 700 tiny JSON documents | 3.084 → 3.065 | 3.166 → 2.787 |
| Two real JSON files repeated in a 96-file batch | 4.745 → 4.136 | 4.724 → 4.017 |
| Long plain strings (2.35 MB) | 14.044 → 7.052 | 15.313 → 6.576 |
| Long escaped strings (0.49 MB) | 5.909 → 3.598 | 6.007 → 3.274 |
| Mixed non-JSON/JSON5 control | 1.427 → 1.582 | 1.439 → 1.465 |

Long plain peak RSS dropped from 6016 to 2944 KiB in both rounds;
long escaped 1408 → 1152 KiB. The 700-file result is not yet a stable
small-file gain. No non-JSON improvement claimed; the small control changes
are unresolved. Stripped binary remained 259504 B; candidate text grew
264 B with data and BSS unchanged.

Separate GNU malloc/free wrapping tracks allocations made through the
linked objects, not libc internal allocations; do not use these binaries
for timing. With build directories `build0` and `build1`, run
`gcc -O2 -c allocations.c && python3 audit-link.py`. The plain workload
went from 752 to 2 calls and from 5,445,496 to 2,349,496 peak live requested
bytes; the escaped workload from 62 to 2 calls and 741,024 to 493,344
bytes. No tracked allocation remained live at exit. A separate GCC coverage
build counted 2151 executions through the discard branch, zero through the
materializing replay, across the two large JSON examples and one small proof.

11/11 existing codec tests passed with the option on and off. The check
test covers a rejected escape after a long fragment. 22 differential
cases matched status/stdout/stderr, including encoding error precedence,
valid escapes, other formats, conversion and stdin.

The bounded two-block arena reuse experiment was independent and was **not
kept**: tiny-file median CPU 3.188 → 3.207 ms in the scratch comparison.
Reuse scripts and the receipt are included for repeatability, not called or
shipped. A 20% advantage over the fastest equivalent rival remains a
research target, not a threshold for accepting smaller repeatable benefits.
This draft changes neither the 2.1.0 candidate nor benchmark baselines.
