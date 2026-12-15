# XML: sink copying and reader allocations

Diagnostic only; no change to the XML parser, no new optimization approved.
Exact dev `f74779ccee4a4ada01e7b74e91ede6dcbad031cb5`, GCC/G++ 14.2.0, CMake Release, Debian 13 x86-64 kernel 6.18.64, AMD EPYC 9V74 shared cloud, process pinned to one available CPU; system Expat 2.9.0.

Both sinks run the same parser and match callback counts, key/text byte counts, and a lightweight edge-byte witness. The second additionally materializes decoded key/value bytes in a transient vector. This isolates the cost of this extra sink copy, not the parser's internal string/memory costs. It is not a full output oracle or a rival comparison. The `XML_MemRealloc` wrapper counts calls made by ConfigForge, not internal calls in libexpat. Cumulative requested bytes are not allocated live bytes, peak RSS or total memory.

| Workload | Text bytes | Extra sink CPU, paired medians by seed | Sink work reservations | Reader realloc calls |
|---|---:|---:|---:|---:|
| 24 short leaves | 768 | +4.5%, +6.0% | 1 | 4 |
| 3,800 plain leaves | 364,800 | +2.2%, +5.2% | 8 | 25 |
| 2,500 entity-heavy leaves | 277,500 | +6.7%, +2.0% | 8 | 25 |
| 96 long leaves | 1,536,000 | +6.9%, +0.6% | 3 | 9 |

Two seeded fixture sets; nine pairs per cell with randomized variant order. Each subprocess warms the fixture once before timing repeated parsing. Compare paired medians and inspect [raw observations](raw.jsonl) rather than extrapolating. This extra copying alone is not an explanation for the earlier roughly 5.4x gap on a different projection. Next isolate stage-one/stage-two parsing and reader-owned buffer work before considering a production change.

Reproduce from a checkout of the exact dev SHA above (GNU/Linux, GCC and Expat dev package):
```sh
cmake -S . -B out-xml -DCMAKE_BUILD_TYPE=Release -DCF_WITH_XML=ON -DCF_BUILD_TESTING=OFF -DCF_BUILD_TOOLS=OFF -DCF_BUILD_EXAMPLES=OFF
cmake --build out-xml --target configforge_serialize -j4
g++ -std=c++17 -O3 -Iout-xml/staged/include -Iout-xml/generated evidence/2.1.0/large-json-rivals/xml-sink-copy-profile/diagnose.cpp out-xml/libconfigforge_serialize.a -Wl,--wrap=XML_MemRealloc $(pkg-config --libs expat) -lm -o out-xml/xml-copy-diagnose
python3 evidence/2.1.0/large-json-rivals/xml-sink-copy-profile/run.py out-xml out-xml/xml-copy-diagnose
```
On the exact dev checkout, copy the two harness files from this directory's research commit first; they are not included in dev.

## Parser passes, including callbacks

A second diagnostic wraps `XML_Parse` with CPU clocks. It times the complete first and second Expat call **including ConfigForge callbacks**, not Expat alone. On these fixtures the medians of sample shares of total CPU were: tiny 37.7/42.1%, plain 39.7/50.7%, entity-heavy 42.3/52.3%, long 32.2/66.4%. Medians are computed independently and need not sum exactly to the total. The long-leaf workload gives the strongest reason to target the second pass; the first pass is still substantial. No CPU or memory improvement is claimed.

[Instrumented driver](phases.cpp) uses the same build as above plus `-Wl,--wrap=XML_Parse`. Recreate fixtures with `run.py`, then run `xml-phases <fixture> 28 0` three times per seed/case, pinned to one CPU. [Raw phase rows](phase.txt) are seed, case, total CPU ns per parse, the same witness/allocation columns as raw.jsonl, then first and second parse-call CPU ns. For this phase follow-up, calls were executed serially in fixture order (not shuffled across cases); do not use them as comparable speed rankings.
