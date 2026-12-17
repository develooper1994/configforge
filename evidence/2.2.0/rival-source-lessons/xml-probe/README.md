# XML iteration: a third fewer hashes did not make the reader faster

Exact build baseline ConfigForge d67e2669016c18531a6ee0eff9565bdebe501352; experimental change in reuse-probe.patch. Linux x86-64 AMD EPYC 9V74, GCC 14.2, Expat 2.9.0. Independent read reference libxml2 2.9.14 forward reader. No production or default changes.

The first pass already locates a free/stale slot for a missing sibling name. The trial reuses the slot only if the index allocation has not changed and skips a redundant insertion when growth has already populated the entry. Attributes without a hint still use the ordinary path; unsuccessful workspace growth still switches to the existing linear lookup. No change to XML recognition, streaming event order, workspace reservation rules, or either Expat pass.

## Verification and measurement

- 2,160 exact baseline/variant status, output and diagnostics pairs in four modes. Repetitions, nesting, attribute collisions, late rejection, UTF-8 and UTF-16, 31/32/33 and 63/64/65 name counts, workspace caps including zero and limits around the index's initial sizes. Full original ConfigForge reader, with the diagnostic reserve-work callback only in the lab driver.
- Link-time wrapper diagnostic (not the timing run) on 16,000 unique short names: calls to cf_text_hash fell from 48,361 to 32,361. Text section of the native harness grew 192 B. Exact counts for 24 and 2,048 names are in hash-counts.txt.
- 144 uninstrumented randomized, single-core warm observations, six fixtures per size and name length. Compare only within the same shape and output. Median CPU per input:

| Shape | Baseline ms | A/A | Candidate | libxml2 |
| --- | ---: | ---: | ---: | ---: |
| 2,048 short names | 5.181 | 4.896 | 5.260 | 3.171 |
| 16,000 short names | 48.189 | 46.032 | 48.641 | 28.901 |
| 16,000 longer names | 68.474 | 70.515 | 67.196 | 33.094 |

There is no dependable speed win and the candidate is not taken. A dropped operation count is not a benchmark result. This corpus is different from the previous flat table, so do not compare absolute medians across reports.

Separate CPU-time diagnostic on simpler 16,000 short names and plain five-byte values: first Expat pass 179–197 ms and second 171–182 ms over 26 executions (25 plus one warm-up). Neither time includes all setup/teardown or general process overhead; these are similar shares of the two XML passes only. The next useful probe is reducing duplicated parsing while preserving late-error behavior: use bounded staging and fall back to existing behavior before any events escape, compare with current output diagnostics and quantify peak RAM. The phase diagnostic is not an optimization and is also not installed.

## Reproduce

With that exact ConfigForge source as cf and CMake/Ninja Release with XML enabled (and Expat development files), build cf/lib/serialize into b. Compile both native.c and modes.c once against the baseline static library, and again after independently applying reuse-probe.patch to a scratch checkout. Name the executable pairs native-base/modes-base and native-probe/modes-probe. This applies only to the artifact's custom harnesses. Files:

```sh
inc=$(find cf/lib -type d -name include -printf '-I%p ')
gcc -O3 -std=c11 $inc -Ib/generated native.c b/libconfigforge_serialize.a -lexpat -l:libxml2.so.2 -lm -o native-base
gcc -O3 -std=c11 $inc -Ib/generated modes.c b/libconfigforge_serialize.a -lexpat -lm -o modes-base
# Repeat with the candidate serializer and names ending in -probe.
python3 test_probe.py
```

For call counters link counter.c and -Wl,--wrap=cf_text_hash in each version. For phase diagnostics apply phase.patch to the unchanged baseline and use phase-counter.c in place of counter.c. Use the corresponding executable without instrumentation for time comparisons. Both diagnostics generate fixtures <doc> followed by n copies of <keyNNNNN>value</keyNNNNN> with distinct five-digit names, then </doc>; use native cf sax fixture.xml 1 xml for hashes, 25 repeats for phases. The checked-in results are measurements, not production source changes.
