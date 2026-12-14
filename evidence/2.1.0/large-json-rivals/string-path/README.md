# Strict JSON string path: copy versus AVX2 versus both

This experiment starts at parent revision `f30b5e6cb3513a8259618f58b1cc834ef30f6281`. It changes no shipped code or defaults. The previous [lexical lab](../json-lexical-lab/) only timed delimiter discovery; this trial calls the actual `cf_codec_decode`, including its UTF-8 validation, grammar, sink calls and string materialization. It excludes file reads from the warmed per-document clock. The stock source and all tuning receive the same compiler flags. This is not a rival comparison.

## What changes

- **Copy** removes the second interpretation of an already validated, unescaped strict JSON value. Every legal escape in strict JSON consumes more source bytes than it emits; equality of raw and decoded lengths proves no escape. Copy and terminate through existing sink storage. JSON5 keeps its original path.
- **AVX2** finds the first strict-JSON quote, backslash or ASCII control within a bounded span of 32-byte vectors. Existing parser logic still handles escapes, errors and the scalar tail. No input padding, extra index, or new allocation. ISA checked once per document; non-x86 builds keep the scalar path, not NEON.
- **Both** combines these independently. All modes still validate UTF-8 and materialize text; a sink size/exhaustion refusal retains the original event and error.

## Results

Two randomized 11-pair warm panels, AMD EPYC 9V74, GCC 14.2.0 Release, pinned CPU. Median paired elapsed time changes (negative is better), in panels A/B:

| Input | Copy | AVX2 | Both |
| --- | ---: | ---: | ---: |
| ~4 MiB ASCII | −50.1% / −51.1% | −83.9% / −84.5% | −83.9% / −84.4% |
| Multi-MiB UTF-8 | −47.6% / −46.5% | −82.0% / −82.4% | −83.4% / −84.0% |
| Escape-heavy | +1.2% / +0.4% | −29.7% / −30.8% | −29.8% / −30.9% |
| Many short strings | −36.9% / −39.2% | −35.5% / −31.9% | −57.8% / −59.6% |
| Numeric control | +1.1% / +0.8% | +2.3% / +0.6% | +2.1% / −0.2% |
| Tiny control | −10.3% / −8.3% | −4.9% / −4.7% | −3.8% / −5.0% |

Inspect paired bootstrap intervals in the JSONL, not just medians. AVX2-alone escape-heavy panel B crosses zero. Every numeric control crosses zero; this is not proof of no regression. Each variant retained the same buffer ownership; process peak RSS had no consistent growth (median difference ≤32 KiB across panels). ELF text delta: copy +64 B, AVX2 +6600 B and both +6664 B; stripped harness sizes 224656/224656/228752/232848 B respectively. Alignment makes the last metric stepwise. The largest ASCII case took about 13.0 ms baseline and 2.1 ms with AVX2. These shapes don't establish the same ratio for typical user configurations or against a prior specialized discard-only mode.

The two seeds cover **22,486** generated documents total and 12 timed inputs checked against full exact receipts separately from timing. Check ordered key/type events, decoded bytes and trailing NUL, numeric bits, locations, reservation calls, return status, and error reason, line, column, byte offset and message. No approximation. Cases include short/long text, escaped NUL, surrogate pairs, malformed escapes, JSON5, and absent/exhausted workspace. CI runs exact tests under ASan/UBSan on x86-64 and AArch64. Generated seeds are not a substitute for vendor corpus and target acceptance.

**Decision:** the scalar copy-only path is the simpler release candidate, but verify actual release source, aliasing contract and broad target controls before promoting. Keep AVX2 separate until its size/performance tradeoff and dispatch are tested on more workload shapes and hardware. The experiment does not supersede prior numeric winners. Next non-JSON lane: TOML 1.1 with pinned toml++ / toml11 and the official toml-test fixtures; match typed output on the shared capability intersection before comparing CPU, time and peak RAM.

## Reproduce

Configure Release with `CMAKE_EXPORT_COMPILE_COMMANDS=ON`, build target
`configforge_serialize`, then run:

```sh
python3 variant.py /absolute/build /absolute/out
PIN="taskset -c 3" python3 run.py /absolute/out 914386
PIN="taskset -c 3" python3 run.py /absolute/out 452093
```

`PIN` is optional. Use `--exact-only` for differential validation, not timing.
[trial-a.jsonl](trial-a.jsonl) and [trial-b.jsonl](trial-b.jsonl) retain every
sample, seed and exact input/output digest. First-use process cost cannot be
inferred from the warmed decode timer; the adjacent CPU/RSS figures include
process startup, loading, and one untimed decode.
