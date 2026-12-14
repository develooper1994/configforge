# XML config projection pilot

ConfigForge exact dev `f74779ccee4a4ada01e7b74e91ede6dcbad031cb5` uses installed Expat 2.9.0, with its config mapping and first and second passes intact. Independent rival: [pugixml 1.16](https://pugixml.org/2026/06/16/pugixml-1.16-release.html), `c8033ce9d039e7f9d134877c363397b3cfe20816`. This is ConfigForge end-to-end versus a pugixml DOM followed by equivalent leaf projection, not an independent ranking of Expat itself.

Both read the same UTF-8 from memory and produce identical sorted, length-prefixed text records, checked exactly against an independent generator before timing. All leaf names are unique and canonical. Values cover small plain ASCII, many UTF-8 values and escaped content. The timed loop includes materializing/sorting/destroying the same output records; excludes file reads and validating the output against the oracle. The host uses GCC/G++ 14.2 and an AMD EPYC 9V74, CPU 5. Eleven shuffled paired runs per case and two independent seeds. The reported clock is warmed process CPU time in nanoseconds per document, not wall time. No allocation or peak-RSS ranking is claimed.

Not shared work: sibling array grouping, namespaces, DTD/DOCTYPE or external entities, mixed content, error positions, arbitrary XML validation and preservation of DOM metadata. No benchmark samples are chosen by fastest result. The pugixml adapter does not emulate out-of-scope ConfigForge refusal semantics.

## Reproduce

Unpack exact ConfigForge into `cf-src` and pugixml into `pugi` next to the scripts. Install Expat 2.9.0 development headers/libraries. Configure and build with:

```sh
cmake -S cf-src -B build -DCMAKE_BUILD_TYPE=Release -DCF_WITH_XML=ON -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build --target configforge_serialize --parallel 4
taskset -c 5 python3 run.py > raw.jsonl
```

Only the source harness, reproduction script and raw results are intended for publication; do not redistribute dependencies or build products.
