# JSON5 comparative pilot

- ConfigForge: exact dev `f74779ccee4a4ada01e7b74e91ede6dcbad031cb5`, built-in Release serialization archive.
- [json5cpp](https://github.com/mqnc/json5cpp) `eb26b26bbd1ca6aa961703f9f7abefb946456d43`; no tagged release, tested the published source revision. GCC emitted the existing `Parser::peek` non-void fallthrough warning; neither source nor warning settings were changed.
- [JSON5 JS](https://github.com/json5/json5/releases/tag/v2.2.3) 2.2.3 `c3a75242772a5026a49c4017a16d9b3543b62776`, Node 24.24.0, correctness only.
- GCC/G++ 14.2, C++17 adapter at -O3 -DNDEBUG, AMD EPYC 9V74, CPU 8. 11 shuffled paired warmed runs per input. Process CPU in ns per decode; input read and stdout excluded, export/sort/counter included.

Same UTF-8 bytes in memory, flat root object, booleans/null/exact text and IEEE double wire-number bits. For this common subset all integers fit exactly in a double. No claim that the runtimes' integer types match; integer and real values are intentionally normalized to common JSON5 numbers. ConfigForge visits its normal decoder and materializes sorted rows in the adapter; json5cpp builds its normal DOM then exports the same rows. Duplicate member policies, nested containers, wide/exact integers over 2^53, and special floats are excluded from timing; the policy file records selected illustrative observations, not a full conformance ranking. In particular the adapter intentionally only accepts a scalar object, so array failure is not evidence of intrinsic rival parser behavior.

Unpack the pinned rival sources to `native` and `reference`. Configure ConfigForge in Release with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`, then build `configforge_serialize`. Run:

```sh
python3 build.py /path/to/configforge-build
taskset -c 8 python3 run.py > results.jsonl
python3 policy.py > policy.jsonl
```

Raw paired CPU samples, seed, input SHA256, output SHA256 for all three, and status are in results.jsonl. Timing is gated on exact 3-way canonical output. Results do not establish peak memory, nested/strict JSON, cross-target performance, or a general parser ranking.

| Shared case | ConfigForge | json5cpp |
|---|---:|---:|
| 20 mixed fields | 5.97–5.98 µs | 30.77–34.89 µs |
| 512 mixed fields | 0.197–0.221 ms | 10.11–14.49 ms |
| 260 long string fields | 0.376–0.385 ms | 6.81–6.97 ms |

All six cases matched the JS reference and both native outputs byte-for-byte. The time gap is not generic: [the pinned json5cpp insertion path](https://github.com/mqnc/json5cpp/blob/eb26b26bbd1ca6aa961703f9f7abefb946456d43/src/parse.hpp#L1028) calls [a by-value type predicate](https://github.com/mqnc/json5cpp/blob/eb26b26bbd1ca6aa961703f9f7abefb946456d43/src/jsonvalue.hpp#L36) on the growing parent. This implies a possible scaling cost; no isolated attribution or competitor mutation run was made. Policy probes document that ConfigForge emits Infinity/NaN as text and normalizes integer -0 to zero, while the other parsers preserve numeric forms; these are not timing wins. The wide integer probe deliberately normalizes to binary64 as a demonstrator and is ineligible for precision claims. The final bounded run reduces the row counts relative to an exploratory pilot; medians use only these final recorded inputs and do not depend on the exploratory measurements.
