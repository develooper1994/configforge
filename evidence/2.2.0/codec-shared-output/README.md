# ConfigForge codec shared output

Baseline: `fd655b968fded2e042e0ab26562149106e0ba09f`. The common source
writes bytes, handles Windows binary stdout, checks write/close/flush and
reports the pre-existing I/O error with exit 2. Convert (and format)
still removes a failed named output after a successful open. Recode
still retains it and skips the zero-length fwrite. Parsing, encoding,
read path and public library APIs did not change.

On native Linux x86-64 (Intel Xeon Platinum 8573C, GCC 14.2.0, CMake
4.5.1/Ninja Release), an initial out-of-line helper saved 128 B of linked
.text but the follow-up small-convert medians were all positive (CPU
+4.22%, +5.58%, +8.73%). A/A varied, including +8.56%; this is reason to
reject that variant, not a causal attribution.

The selected variant keeps the implementation in one private C89 header
so the compiler can retain the constant command policy at each use.
On three fresh seeds, small conversion medians were -1.30%, +1.92%,
-0.15%; large conversion ranged -1.38% to +0.46%. Recode showed mixed
results, so this is a maintenance change and not a speed claim. Linked
.text stayed at 181,014 B, and total file size at 279,984 B; instructions
are not necessarily byte-identical.

- [Out-of-line follow-up](compare-repeat.log) and [selected variant summary](compare-inline.log).
- [Raw selected timings](timings-inlined.csv): 1,332 process CPU
  observations; one allowed core, two baseline measurements and one
  candidate in random order per group.
- 540 exact comparisons per variant of stdout, stderr, exit status, and
  file bytes, including failed stdout; 15/15 targeted metadata and codec
  tests. The new write-failure regression passed on baseline and selected
  candidate, including the different partial-output policies on Linux.
- Native platform evidence only. Windows binary stdout needs actual
  hosted CI before adoption.

Run [the harness](compare.py) on Linux from the parent of equivalent
Release builds named `bbase` and `binlined`:
`python3 path/to/compare.py inlined`. The output and timing files
are created in the working directory.

## Refresh against dev, 2026-12-18

Baseline: `08161c4b498bbd582dffb66a5bfc131476d82dfb`. The existing PR
was integrated with that exact dev commit; its source and tests are
unchanged. Separate Linux x86-64 builds (AMD EPYC 9V74, GCC 14.2.0,
CMake 4.5.1, Ninja Release, XML enabled) passed 540 exact comparisons
and 16/16 candidate tests, including the write-output regression, and
the format, layering, API reference, and Codemap checks. GNU size
reported identical text/data/bss totals across the two codec programs.

The [raw repeat](refresh-dev-2026-12-18.csv) comprises 1,332 observations;
variants 0 and 1 are baseline copies, 2 is candidate. Small convert
included a +8.63% candidate median in one seed (A/A +3.01% for that
seed), with negative candidate medians in the other two seeds. Large
convert and recode were mixed. This repeats the correctness result;
it does not establish either a reliable speedup or universal timing
non-regression. Windows binary stdout and independent review still
require validation for this revision.
