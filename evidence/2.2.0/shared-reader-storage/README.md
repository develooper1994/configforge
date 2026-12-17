# Shared document-sink capability checks

The original candidate and its measurements are documented below.
A follow-up comparison kept YAML out of the proposed refactor;
see [the narrowed candidate and timing decision](follow-up.md).

Move checks for the two optional storage callbacks into one private header.
The helpers compare the reported structure size before reading each
callback. The codecs still own when they request memory and their distinct
fallback or error when it is unavailable. This does not merge parsers,
storage allocations, or format grammars. The JSON, TOML, YAML, XML, INI,
CBOR and TLV readers, codec workspace helpers, and composed sinks use the
common checks where their contracts match.

We also reviewed sharing INI's LF scan with TOML comments. Rejected: the
TOML scan must validate its comment bytes and line rules; the INI fast
path just finds the next LF. Likewise, INI's scan to the first equals is
not a replacement for TOML's quoted/dotted key parser. The writers'
separate comparison is tracked in pull request #299.

## Evidence

- Baseline `fd655b968fded2e042e0ab26562149106e0ba09f`; both binaries had
  XML enabled, built-in YAML, and the same Release GCC 14.2.0 options
  on native AMD EPYC 9V74 Linux x86-64.
- Exact parity in 432 CLI status/output/diagnostic comparisons across
  INI, TOML, JSON, YAML, XML and CBOR. The harness checks both valid
  checks/dumps and mutated/truncated fixtures with three seeds.
- [1,836 shuffled CPU timings](reader-timings.csv): one pinned core;
  two A/A baseline processes and one A/B candidate per workload per
  repetition. [Paired medians](reader-results.txt) are A/B then A/A,
  both percent change. No general speed gain or regression conclusion;
  probe a suspected small-input or YAML change further before merge.
- CLI .text 187,030 B in both builds; total executable 289,424 B in
  both, data and BSS unchanged. This is a size comparison, not a claim of
  identical compiled instructions.
- Release 28/28 targeted tests with XML enabled, including C90
  amalgamation/layering, codecs, metadata and boundary tests. Standalone
  ASan/UBSan 4/4, with LeakSanitizer disabled because the sandbox blocks its
  tracer check. Freestanding no-file/no-emit SDK compiles. The new boundary
  cases exercise a callback one byte short, exactly present, and null.
- Retest the exact commit on hosted platforms before merging. QEMU and
  physical cross-architecture performance have not been measured.

To reproduce, build the baseline in `bbase-xml` and this branch in
`breader` (both CMake/Ninja Release with `-DCF_WITH_XML=ON`). In the
parent directory of both builds, run the
[Python harness](measure_reader.py) from its source path.
