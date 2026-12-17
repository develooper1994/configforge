# Fusing adjacent writes in INI, TOML and JSON

Exact baseline ConfigForge dev 72997647786e7c564c66969ecfda284769f41b8c. This is a scratch experiment; no dev or production changes. Linux x86-64 AMD EPYC 9V74, GCC/G++ 14.2, static Release, one pinned CPU, warm-up, 11 randomized seeds per cohort, two independent sets on 16,000 rows, with duplicate A/A baseline. Compare complete output bytes and the same preallocated destination capacity. Construction of the source rows and the rival DOM/state is excluded from timing; each reference uses its regular public serializer. Timings are writer-only, not claims about reading, whole programs or all dialects.

* **INI and TOML:** combine key and equals separator inside one proven fit/write/cursor advance. Copy key bytes once; original logic remains for clipping and counting. INI arrays use original branch. TOML keeps path fragments, tables, inline arrays and pending headers in place. A/A and exact controls keep required work unchanged.
* **JSON:** share the existing one-pass escaper and write final quote/colon as one short span, preserving the string-value wrapper behavior and no new scan. This is a distinct candidate, not a wholesale bounded writer.

## Result

1,584 CPU/wall/RSS observations and 1,188 full-output comparisons against baseline including A/A. Also 48 full clipping/count-only transcripts: pretty/compact, flat/nested, small/long keys, all capacities through required+2 and canaries. No OSS competitor is ranked for clipped behavior; overflow contract differs.

Selected 16k, ample-buffer, second-seed results (CPU ms, same serialized bytes):

| Format/keys | Baseline | Candidate | Rival |
| --- | ---: | ---: | ---: |
| INI, short | 0.518 | 0.397 | 5.240 SimpleIni |
| INI, long | 1.383 | 0.542 | 9.770 SimpleIni |
| TOML, short | 0.508 | 0.440 | 1.505 toml++ |
| TOML, long | 1.451 | 0.539 | 7.216 toml++ |
| JSON, short | 0.623 | 0.683 | 0.245 RapidJSON |
| JSON, long with escapes | 2.372 | 2.146 | 0.900 RapidJSON |

For 16k, paired medians relative to baseline were lower by 20.6–31.1% INI short, 57.1–61.1% INI long; 14.0–23.6% TOML short, 56.0–59.9% TOML long. A/A varies and some short-vs-long result differences reflect fixture shape and environment. JSON escaped-long paired 5.3–10.1% lower but short flat ranges from 5.0% lower to 4.8% higher amid noise; no robust broad JSON win and RapidJSON remains ahead. Keep JSON experiment non-default. INI/TOML sample writer result superior to these peers, not all INI/TOML software. Linked text +760 B INI+TOML together (GNU object text +336/+384 B), +144 B JSON test executable; data/BSS unchanged. Whole-process peak RSS for before/after is broadly similar, not a proven memory reduction; rivals retain different representation. Normal 2 KiB build frame gate passes. Native ARM, big-endian and fuller format corpus pending before adopting.

References: [SimpleIni 4.28](https://github.com/brofield/simpleini/blob/2b09bcb4fe08e8677b023f31bed1259ee076ee05/SimpleIni.h) uses Save(OutputWriter) and in timed work sorts keys into load order and handles conversion. [toml++ 3.4.0](https://github.com/marzer/tomlplusplus/tree/30172438cee64926dc41fdd9c11fb3ba5b2ba9de) formats a prebuilt table into a bounded ostream adapter; adapter appends the required terminal newline only when omitted. [RapidJSON 1.1.0](https://github.com/Tencent/rapidjson/tree/f54b0e47a08782a6131cc3d60f94d038fa6e0a51) uses a bounded compact Writer for identical key/int calls, no tree. No parsing, file I/O, or buffer growth timed; no reordering or ignored output bytes.

## Reproduce

Use pinned checkouts named cf, simpleini, tomlpp, rj. Fetch the pinned dev commit into cf, place cmake/ninja on PATH (or tools/bin) and run bash build.sh then python3 run.py. For JSON, extract that same dev with git archive into jsonfused, run python3 json-fuse.py, and build its lib/serialize in b-jsonfused with the same CMake flags. Compile writer-json.cpp against each corresponding archive (base/jsonfused) with the same project include paths, generated headers, rj/include, -O3 -std=c++17 and -lm; name the programs json-base and json-jsonfused. Run python3 run-json.py. Assemble alphabetical files text-* and json-* separately for the CSV datasets; each group has a single leading header.

