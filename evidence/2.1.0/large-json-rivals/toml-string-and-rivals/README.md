# TOML typed rival comparison and two bounded text optimizations

Research only. Reference is ConfigForge [#261 exact source](https://github.com/develooper1994/configforge/tree/e5da71f070667074dfeb47644cf4b62484de25be), the corrected full-width radix implementation. Rivals: [toml++ 3.5.1](https://github.com/marzer/tomlplusplus/releases/tag/v3.5.1) at `efd80e03356af65c7d4e61c56ffb326b34f8d0f4`; [toml11 4.4.0](https://github.com/ToruNiina/toml11/releases/tag/v4.4.0) at `be08ba2be2a964edcdb3d3e3ea8d100abc26f286`, explicitly configured for 1.1. Vendor suite: [toml-test 2.2.0](https://github.com/toml-lang/toml-test/releases/tag/v2.2.0) at `ce08da1ddb075d1c7596d663c7fcba9a2ae02c5c`.

## Common task and correctness

Read identical unchanged TOML into the same sorted flat scalar result: keys, types, text bytes, integers, IEEE finite double bits and signed zero. NaN payloads are canonicalized for the oracle because the language does not specify them. ConfigForge runs its public decoder with both text and duplicate-key bookkeeping workspace; rivals build their normal DOM before exporting the same rows. Exact output is compared separately from timing. All 12 generated documents in the paired rival panels matched; TOML arrays and nested tables are out of scope.

The TOML 1.1 suite lists 214 valid fixtures. The flat scalar adapter could express 84. Both rivals matched all 84 expected outputs. ConfigForge reference and probes matched 81 and parsed the other three successfully with a different type: ConfigForge deliberately preserves `inf` / `nan` as text, instead of non-finite floats. Do not score those as comparable or silently change that policy. [Vendor oracle records](vendor-oracle.jsonl) contain each exact input and expected-output digest; a nonempty last array records a deviation with its status/output digest/diagnostic.

Two fresh generated sets exercised strings, keys after strings, literal/basic/triple quotes, CRLF, continuations, UTF-8, truncation, embedded decoded NUL, and syntax refusals. Baseline / copy / word returned identical sorted typed bytes, status and diagnostic strings for **5,238** documents (4,714 read, 524 refused). The benchmark is flat-table only, not a claim of full TOML 1.1 conformance or full event-location coverage.

## What was tried

- **Copy**: after the existing measurement/validation, skip the second interpretation of a single-line unescaped string when source payload length proves it equals the decoded length. Use existing text storage and terminate it; multiline/escapes use the old path. No grammar, UTF-8, location tracking, numeric or allocation-policy change.
- **Word**: on top of copy, skip a plain prefix in bounded C89 native-word loads via memcpy. It stops on a word containing a potential delimiter, control, high byte, or basic-string backslash. The unchanged scalar path handles that word and all errors: no endian-specific lane index, no input padding, no newer ISA requirement, no separate architecture framework implementation.

Optimized build profiling (**separate** instrumented run) placed ~90% of samples in `toml_string` on the 2 MiB case and ~9% in full input UTF-8 validation. In the smaller Unicode-rich case, `scalar_utf8_valid` ~45%, `toml_string` ~18%, and per-code-point `cf_text_utf8_decode` ~16%; use this as a directional bottleneck finding, not precise timing. The pinned [toml++ reader](https://github.com/marzer/tomlplusplus/blob/efd80e03356af65c7d4e61c56ffb326b34f8d0f4/include/toml%2B%2B/impl/parser.inl) already classifies string runs and bulk-appends them; its SSE2 path is available on this x86-64 build. This prototype did not copy its source.

## Same-archive-order holdouts

AMD EPYC 9V74, GCC/G++ 14.2 Release, process pinned to one CPU, same compile options. Replace the TOML object **at the same archive position**; an initial probe linked the replacement first and showed a misleadingly different radix panel. Confirmed in two fresh seeded panels, 13 shuffled matched pairs of each case. CPU is warmed process CPU per decoded document; wall time is stored separately. Timed code materializes and sorts rows, but omits binary receipt writing (the exact receipts are checked beforehand). Peak RSS comes from a small fresh parent via wait4, not the Python driver's resident high-water.

| Case | Copy vs reference, paired median CPU | Word+copy vs reference |
| --- | ---: | ---: |
| 2 MiB ASCII | −31.3% / −28.8% | **−86.7% / −86.0%** |
| Many short strings | −23.9% / −27.5% | −25.6% / −25.2% |
| Escape-heavy | +0.9% / +0.6% | −2.7% / +0.1% |
| Wide radix | +1.0% / +2.9% | +0.5% / +2.3% |
| Mixed | −0.3% / −0.7% | +0.2% / −0.6% |

The escape, radix and mixed paired intervals cross zero; this does not prove no regression. The two long cases with baseline/copy/word have identical 7,060 KiB peak RSS. Harness ELF text is +72 B for copy and +840 B for word+copy, with data and BSS unchanged. Native target and product CLI acceptance beyond this benchmark remain open.

## Reproduction

Configure exact #261 with Release and `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`, then build `configforge_serialize`. With the pinned vendor archives unpacked:

```sh
python3 build.py /build/cf /src/tomlplusplus /src/toml11 /tmp/toml-out
python3 build-probes.py /build/cf /tmp/toml-out
cc -std=c99 -O2 child.c -o /tmp/toml-out/child
PIN="taskset -c 6" python3 run.py /tmp/toml-out /src/toml-test 557731 --only-local --candidate --word --rounds 13 --vendor
PIN="taskset -c 6" python3 run.py /tmp/toml-out /src/toml-test 765520 --only-local --candidate --word --rounds 13
python3 differential.py /tmp/toml-out 246983
```

The first independent rival panels used the initial comparison link order, so use those only as rival/reference context, not as isolated evidence about replacing a single object. The two `ordered` panels control the layout variable. Keep both optimizations as research, not release changes, until target parity and representative regression tests justify selection.

In a further **same-input five-way** panel (seed 208713), on 2 MiB ASCII
the word trial used **2.43 ms** CPU / 7,060 KiB versus **0.78 ms** /
8,936 KiB for toml++: still about **3.1× slower** but about **21% lower
peak RSS**. The copy-only variant beat toml++ on that panel's many-short
case (2.67 vs 3.79 ms); the reference wide-radix case did 1.66 vs 3.87
ms for toml++, with the word candidate taking 1.88 ms. This latter
control is reason to investigate rather than promote word+copy as a
default. Compare same-case [raw receipts](word-vs-rivals.jsonl), not a
single cross-workload ranking.

Local ASan/UBSan rechecked one full generated panel (2,619 documents),
with no findings. LeakSanitizer is disabled only in this local run
because the process environment does not support its attachment model.
No cross-target correctness or product integration is claimed.
