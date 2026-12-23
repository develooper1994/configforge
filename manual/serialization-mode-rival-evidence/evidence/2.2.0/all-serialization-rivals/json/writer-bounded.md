# JSON event writer with bounds checks on both sinks

The [first comparison](README.md) used a sufficiently preallocated but unchecked RapidJSON output adapter. This follow-up makes the RapidJSON output stream check capacity per byte and reports overflow, as ConfigForge's sink also does. Both use the default two-space pretty form with terminal LF; ConfigForge's optional compact encoding is not tested. Same preloaded ordered events and same exact bytes, not a tree- or file-I/O benchmark. The JSON5 codec uses this same strict JSON writer.

72 byte-exact output checks against a separate expected transcript, 216 shuffled first/warm observations including identical A/A. Linux x86-64 EPYC 9V74, GCC/G++ 14.2 Release, the same RapidJSON and ConfigForge pins as the reader benchmark.

| Large warm | ConfigForge CPU ms | CF A/A | RapidJSON CPU ms | CF peak KiB | RapidJSON peak KiB |
|--|--:|--:|--:|--:|--:|
| Plain | 6.124 | 6.424 | 0.813 | 5080 | 5078 |
| Escaped | 6.656 | 6.456 | 0.827 | 5268 | 5268 |

Compile following the writer command in the [README](README.md), substituting `writer-bounded.cpp` and `-o writer-bounded`, then run `python3 writer-bounded.py`. Raw measurements are `writer-bounded.csv`.
