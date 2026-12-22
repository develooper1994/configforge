# Shared UTF-16/32 byte-order prefix classification

Only the byte classifier is shared. Config-file loading still decides
whether an explicitly named encoding or a format such as XML owns the
bytes. The CLI still decides how `--check`, an explicit encoding
and a mark interact, with its existing exit status and diagnostics.
The separate handling of a UTF-8 BOM is unchanged. UTF-32 still takes
precedence over its two-byte UTF-16LE-like prefix and is refused.

The private header takes a byte pointer and length, not a document
or configuration object. It adds no exported function, target link,
or installed header. Native global symbol sets of both libraries
were unchanged, and the single-file amalgamation compiles.

## Evidence

Base: `20754b5fff5d88edd1705142a22d7f973b1ecdcf`. Native Linux
x86-64 on Intel Xeon Platinum 8573C, GCC 14.2.0, CMake 4.5.1 and
Ninja, Release, XML enabled. Representative prefixes are not a proof
over every possible byte string, or a substitute for platform CI.

- 37,449 representative 0–5 byte prefixes match the old classifier on
  its decision, encoding and skipped bytes. The main test suite also
  contains 11 explicit boundary cases.
- 847 exact CLI comparisons (stdout, stderr, exit and optional output
  bytes) plus 765 exact configuration-ingestion comparisons of results
  and errors, including their reason and location. Explicit encoding
  and auto-selection paths, UTF-8/16/32 marks and XML are exercised.
- 12/12 targeted Release checks (including C90 amalgamation and
  layering), standalone serialization 4/4, and standalone configuration
  build passed. Static SDK symbols for both providers match the control.
- [900 extra CPU timing observations](bom-timings.csv) with three seeds
  and shuffled A/A/A-B trials for actual recoding and source ingestion.
  [Paired medians](time-bom.log) vary in both directions: no speed claim.
  Linked codec .text grew 192 B, and the total executable shrank 32 B,
  on this build. Test an apparent repeatable slowdown before adoption.

## Reproduce

Build the baseline and candidate into `bbase` and `bnew`, from source
trees named `base` and `new`. Use Release, with `-DCF_WITH_XML=ON`.
Build `configforge_codec`, `configforge`, and the relevant test
executables. In the parent directory of these builds:

1. Run [compare_bom.py](compare_bom.py).
2. Build [config-bom-probe.c](config-bom-probe.c) with each build's
   generated include directory and the same source tree's
   `lib/*/include` directories. Link each to its `libconfigforge.a`
   with `-lexpat -lm -pthread`, as `probe-base` and `probe-new`.
   Run [compare_loader.py](compare_loader.py) and [time_bom.py](time_bom.py).
3. Run [prefix_base_compare.py](prefix_base_compare.py) to generate a
   parity-only C probe containing the original body. Compile it as C90
   with candidate include paths and `new/lib/text/src`, and run it.

## Refresh against current dev (2026-12-18)

Compared against `08161c4b498bbd582dffb66a5bfc131476d82dfb` using
separate Linux x86-64 Release builds with XML enabled (GCC 14.2,
CMake 4.5.1). Re-ran the three existing parity scripts: 37,449 prefix
classifications, 847 recode invocations and 765 file-ingestion outcomes
matched exactly. Eight CTest checks passed: text, serialization, file,
C format, layering, API reference, codemap and C90 amalgamation.
No new timing, Windows/macOS result, or full-suite claim is made.
