# Read the benchmarked path, not the library's feature list

2026-12-17, ConfigForge serialization rival follow-up. Reuse the exact [mode matrix](../all-serialization-rivals/README.md) and the [JSON profiling and first experiments](../json-writer-runs/README.md). Observations from source are not measured causal shares.

## RapidJSON: what actually explains the experiment to pursue

- The measured program instantiated PrettyWriter over the small bounded custom output stream, not RapidJSON StringBuffer. [PrettyWriter's String](https://github.com/Tencent/rapidjson/blob/297637bc0a0f00dc504dbc1a47ebdaa577f8ae19/include/rapidjson/prettywriter.h#L111-L115) forwards into [the templated WriteString](https://github.com/Tencent/rapidjson/blob/297637bc0a0f00dc504dbc1a47ebdaa577f8ae19/include/rapidjson/writer.h#L383-L459), which uses a 256-byte scalar classification table and output operations the compiler can inline. The [SSE/NEON run loops](https://github.com/Tencent/rapidjson/blob/297637bc0a0f00dc504dbc1a47ebdaa577f8ae19/include/rapidjson/writer.h#L584-L653) specialize Writer<StringBuffer>, not the measured stream. [Generic PutReserve is a no-op and PutUnsafe forwards to Put](https://github.com/Tencent/rapidjson/blob/297637bc0a0f00dc504dbc1a47ebdaa577f8ae19/include/rapidjson/stream.h#L82-L101). Do not credit this measured gap to SIMD or an unchecked sink.
- The benchmark reader also set validation; [the reader's optional scan/copy branch](https://github.com/Tencent/rapidjson/blob/297637bc0a0f00dc504dbc1a47ebdaa577f8ae19/include/rapidjson/reader.h#L988-L1009) is gated off when encoding validation is requested. Do not disable verification to pursue the same slope.
- Transferrable idea, experimentally separated here: prove output room once for a string, then run a direct write cursor. Retain the existing #294 path for insufficient worst-case space or a counting sink. The proof uses subtraction and division, not a potentially wrapping 6*n. This is an independent ConfigForge implementation, not transplanted rival code; fixed capacity, size-only and clipping semantics remain requirements.

## yyjson: fast path plus a different ownership model

[read_str_opt](https://github.com/ibireme/yyjson/blob/6447536015f3d600f3d65323b10976103b337ca7/src/yyjson.c#L4794-L4864) unrolls ASCII scanning, then dispatches Unicode/escape handling. Ordinary [yyjson_read_opts](https://github.com/ibireme/yyjson/blob/6447536015f3d600f3d65323b10976103b337ca7/src/yyjson.c#L6255-L6324) allocates, copies, and zero-pads its private input unless the caller opts into in-situ processing. Our JSON5 benchmark passed YYJSON_READ_JSON5 only. No-escape strings point into the owned mutable source copy; there is no copy per string. The [DOM value arena growth](https://github.com/ibireme/yyjson/blob/6447536015f3d600f3d65323b10976103b337ca7/src/yyjson.c#L5371-L5387) keeps values compact and restores offsets if the allocation moves. This suggests a compact owned DOM experiment, not a license to read past an arbitrary ConfigForge blob, mutate borrowed input or change error positions. Test bounded bytes and materialization separately.

## The one-capacity-check experiment

Standalone static Release GCC/G++ 14.2, x86-64 EPYC 9V74 Linux, one logical CPU, baseline #294 a46f9013bac9df1d99b8bf9e8db0536f121e1476. Same bounded RapidJSON adapter for reference. 24/2048/16000 string-only flat fields; shuffled unique keys; plain, mixed escapes and escape-dense values; six seeds each. Both loose preallocation and exact document byte count plus one for the reserved terminator. Input/precount outside timing, warmed repeated writes, randomized run order and identical A/A. 324 byte-exact independently expected JSON outputs and 432 timed samples. Median process CPU ms per document:

| Case | baseline | A/A | one-check | RapidJSON |
|---|---:|---:|---:|---:|
| 16k mixed, loose | 2.570 | 2.582 | 1.692 | 1.008 |
| 16k mixed, exact-fit | 2.548 | 2.444 | 1.538 | 0.982 |
| 24 dense, loose | 0.0048 | 0.0051 | 0.0057 | 0.0021 |
| 24 dense, exact-fit | 0.0050 | 0.0052 | 0.0054 | 0.0019 |

+624 B in GNU size's linked text column, unchanged data/BSS. Large savings reproduced in both capacity treatments, not proof of a win for every string or target. Small escape-dense work went the other way. **Experiment only; no default change and not included in #294.** Next isolate sparse versus dense dispatch cost with independent length/escape mixes and verify clipping, count-only, adjacent buffers, unsigned arithmetic boundaries and ARM portability before any promotion.

Reproduce with the pinned #294 base and prior bounded writer instructions: build baseline static standalone, link writer.cpp as writer-baseline, apply reserve.patch to a separate scratch checkout and rebuild/relink as writer-reserve. Run measure.py beside both. reserve-results.csv keeps raw CPU, wall and RSS; relative labels are same executable A/A for baseline.

## Other methods and our own errors

- [XML code trail](xml.md): two Expat passes in ConfigForge are real extra work. First measure duplicated sibling-name probes rather than remove the validation pass; the rival cursor and the ConfigForge sibling/late-error contracts differ.
- [CBOR code trail](cbor.md): libcbor emits width-specific heads into an already-bounded destination; CF stages a head and invokes a general sink. Benchmark one change at a time. The tested DOM representation advantages do not prove general DOM superiority.
- Earlier all-byte JSON escaping rechecked the common case at every byte. The opposite overreaction (rewrite the generic sink) grew the linked code by 3368 B and did not establish a dense-escape win. Span batching alone looked good on sparse inputs but regressed a dense holdout. Preserve the slow path and test the data that takes it.
- Earlier libfyaml default DOM rejected repeated keys while our codec retained them. Those were different jobs. The published YAML comparison uses repeat-preserving semantics and an explicit parity check.
- The first #294 CI red was an omitted generated docs gate: three API implementation line anchors became stale after moving source code. Regenerate both API and Codemap and run their gates **before** pushing source movement. Canceled Windows/macOS jobs are not test evidence.
