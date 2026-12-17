# ConfigForge XML and Java Properties: equivalent-output reader pilot

ConfigForge exact `fa61db90a2570d1f5e19fc2675ccdb3b9fd55313` (#292), standalone serialization library, XML enabled, GCC 14.2 Release. AMD EPYC 9V74 x86-64 Linux, pinned logical CPU. Direct [Expat](https://libexpat.github.io/) 2.9.0 (same XML parser backend as ConfigForge; not an independent engine), independent [libxml2 xmlTextReader](https://gnome.pages.gitlab.gnome.org/libxml2/html/xmlreader_8h.html) 2.9.14 feeding the same consumers, and [OpenJDK Properties.load(Reader)](https://docs.oracle.com/en/java/javase/21/docs/api/java.base/java/util/Properties.html#load(java.io.Reader)) 21.0.13.1. Binary links Expat and libxml2 .so files. Source-mode Java 21 keeps compiler and VM residency in process.

## Workloads and comparison boundaries

- XML: exclusive narrow intersection, a single flat document with 24 or 2,048 unique child element names, UTF-8 text and XML predefined/numeric escaping, shuffled in six deterministic seeds. No attributes, DTD, namespaces, leading/trailing blanks, nesting, repeated siblings, mixed content, or writer comparison. ConfigForge trims edge blanks; raw competitors need not, so the corpus does not claim parity on those. All three parse the complete XML; libxml2 uses its forward reader, not SAX callbacks. The four equal result contracts are (1) streamed full row visit, (2) flat DOM-equivalent owned mapping and complete visit via the same adapter, not native tree APIs, (3) full read and keep one field, (4) full read and shared materialized/sorted index plus one lookup. A duplicate-free input restriction is part of the index case.
- Properties: case-sensitive single flat string map, UTF-8 with explicit escaped spaces and unique simple keys, sorted-key full materialization and visit. Java’s native dictionary is compared against ConfigForge’s event decoder plus a materialized/sorted map. Properties.load has no corresponding native SAX, selective, indexed, or emitter comparison in this pilot; no mismatched timed cells. Duplicate Java last-wins behavior is not equivalent to a preserved event stream. JVM RSS is process memory including launcher/JIT, not parser-only allocation.
- Exact independent expected key/value bytes must match before timing. Timed digest matches within each workload+mode. Ordinary late malformed XML and invalid Properties escape must fail; diagnostics across libraries are not claimed identical. Timing after reading bytes: 100 iterations for 24 rows, 60 for 2,048, one discarded native parse or ten discarded Java parses. Whole-process CPU and wall per document plus Linux VmHWM (process peak, including input and runtime). Every engine runs warmed in a fresh process; order randomized, no A/A, no claim about noise near ties or all document structures. Java process CPU timer is coarse; use wall as the supporting metric.

## Reproduce

Build from the exact checkout above on Linux with CMake/Ninja/GCC, development Expat headers and linker, libxml2 runtime `libxml2.so.2`, Java 21 with source-file launch and Python 3. Run from this directory.

```sh
./build.sh /path/to/configforge
python3 run.py
python3 summarize.py
```

`raw.csv` lists all observations; `summary.csv` contains six-seed medians. C driver is a benchmark harness, not an XML adapter to use in production.
