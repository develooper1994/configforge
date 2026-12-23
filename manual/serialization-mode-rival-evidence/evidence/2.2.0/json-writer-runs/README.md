# JSON writer: classify a run before escaping it

ConfigForge baseline d67e2669016c18531a6ee0eff9565bdebe501352, RapidJSON 297637bc0a0f00dc504dbc1a47ebdaa577f8ae19. Linux x86-64 AMD EPYC 9V74, GCC/G++ 14.2, static Release -O3, one logical CPU per trial. Same preloaded flat key/value events, same default pretty bytes, same preallocated bounded buffers in the Linux test, no parsing, no file I/O in timed section. Output capacity intentionally exceeds requirement. The CSV keeps process CPU, wall and VmHWM (includes preloaded data); do not compare this to isolated parser memory.

The diagnostic -pg profile uses a 16k-entry document and 120 measured writes plus one discarded warm-up. About 66% of sampled self time lands in cf_text_escape and 24% in cf_sink_json_string, with ~129 million escape calls. Instrumentation changes throughput and sample attribution; these percentages diagnose a hotspot, not the production share or benchmark timings.

Two sweeps, each with 6 distinct seeds for each size/style: 24/2048/16000 members, plain, one escaped sequence, and dense escapes. Each engine's complete dump must match Python's independently emitted bytes before it is timed. 270 exact checks in the first sweep (648 timed rows), 216 further exact checks in the held-out sweep (540 timed rows). Timed cases also require matching output digests. A/A and shuffled ordering are included, first encode and preheated per-operation CPU are separate. No near-tie claims.

| 16k fields, warm median CPU ms | unmodified | unmodified A/A | plain runs only | runs + dedicated JSON escapes | RapidJSON |
| --- | ---: | ---: | ---: | ---: | ---: |
| Plain strings | 5.827 | 6.276 | 1.958 | 1.972 | 0.813 |
| Escaped strings | 6.237 | 6.401 | 2.370 | 2.481 | 0.825 |
| Dense escapes | 10.701 | 10.777 | 11.307 | 10.377 | 5.915 |

Runs alone lost on the large dense-escape holdout. The selected candidate checks only the special bytes, emits regular spans to the existing sink, and writes JSON's small dedicated escapes via a switch. It keeps the generic sink unchanged. A one-check capacity strategy for the generic sink plus runs was faster on sparse values in the first sweep, but grew GNU size's linked text column by 3368 B and showed no gain on dense values; not included. The chosen specialized candidate text column is +568 B and data -32 B. Process RSS did not change meaningfully here. The sparse case remains roughly 3x slower than RapidJSON.

## Reproduce

Build the exact baseline as a ConfigForge Release with Ninja/CMake, builtin YAML, default static. Build the serializer target only for this benchmark. Use the same source checkout for the driver, with the pinned RapidJSON include path. Build each independent patch on a clean scratch copy (do not stack these), with the matching binary label:

- First sweep: original writer-base; initial-span.patch -> writer-span; bounded.patch -> writer-bounded; both.patch -> writer-both.
- Held-out sweep: original writer-base; span-portable.patch -> writer-span; special.patch -> writer-special.

For each, link as in the prior bounded comparison using this directory's writer-bounded.cpp; name the resulting executable as above. Run trial.py and holdout.py separately beside their matching sets. Both scripts emit results.csv; archived files have distinct names. Profile by setting C and driver flags to -pg for a separate instrumented scratch build and running the same driver for 120 writes. These scripts and patches are measurement inputs, not installed project code.

Release regressions also cover all byte values across capacities, the preserved prefix and required length, count-only and zero-length sinks, and standard codec CLI operations. Focused ASan/UBSan tests cover the new capacity regression separately; no sanitizer timing is claimed.
