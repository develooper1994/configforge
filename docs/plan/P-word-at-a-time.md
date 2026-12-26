# Word at a time before SIMD: the rules, and what is not tried

The order was to measure (P-1), then a portable word-at-a-time path in C89
(P-2, P-3), then SIMD behind `CF_WITH_SIMD`. All of it is done or decided: the
readers' word scans are the library's own (D-258), and beside them stand scans by
SSE2, NEON and WebAssembly's vectors (D-309, which amends D-169). What was measured and tried is in [Performance](../Performance.md).
The rules below hold for any further work on speed, such as
[P-19](Done.md). Optimization comes after the features of its
version (the maintainer, 2026-11-17), so that it measures the code as it will
stay. Each wave of it starts by profiling again, since the last one moved where
the time is.

The rules every card here keeps:

* **The scalar loop stays, and is the reference.** A SWAR routine is
  never the only implementation of a scan: the byte loop it replaces is
  kept beside it, as lanes' scalar table, and the tests run both. The
  MISRA profile builds with `CF_LANES_BACKENDS=scalar`: the `memcpy` word read is
  a finding there (`docs/Compliance.md`, "Where the standards
  disagree"), and a second path is a second thing to show right.
* **C89 only.** Words are `unsigned long` (at least 32 bits; 64 where it
  is), read with `memcpy` from a byte pointer, never through a cast
  pointer: no alignment or strict-aliasing assumption, no
  `__builtin_*`, no `uint64_t`. Endianness never matters: a routine
  finds whether a word holds a byte of interest, then the byte loop
  finds which.
* **No byte past the end is read.** The tail shorter than a word is
  done by the byte loop; a word read never crosses `end`.
* **Nothing is changed without a number.** only the scans a profile shows to cost are touched, and keeps a change only if the benchmark moves.
* **A slow result is not a verdict until the code could be fast.** A
  scan written as a chain of dependent branches cannot be vectorized
  by the compiler, by SWAR or by SIMD, and measuring it that way only
  shows its shape. Before a form is judged, the loop is restated so an
  optimizer can work on it: data and control separated (classify bytes
  first, act on the classes after), no early exit buried in the body,
  the hot state in locals, and the input read as a contiguous span.
  That restatement is a change of its own, measured on its own, and
  kept if it does not slow the scalar build.
* **The compiler and the C library come first.** The baseline is the
  byte loop as the release build compiles it (`-O2`, the generic
  target, as the packages ship), and a scan is first tried in two
  cheaper forms: written so the compiler can vectorize it (checked with
  `-fopt-info-vec` / `-Rpass=loop-vectorize`, not assumed: early-exit
  searches mostly are not), and as a call to the C library's own search
  (`memchr`, `strcspn`), which glibc, musl and the MSVC CRT already
  vectorize. SWAR is kept only where it beats the best of those by the
  margin P-3 sets; SIMD later is held to the same rule against SWAR.
  `-O3` and `-march=native` are measured for the record, never relied
  on: a shipped library cannot assume them.

## Not tried yet

None of these is a card. Each is measured first and kept only for a number.

* A PGO recipe for packagers. The code relies on no such option.
* Splitting a document of independent records (JSON Lines, CBOR sequences)
  across threads, with deterministic order and measured memory.
* Scratch memory reused across many small documents, with a cap on what is
  kept and the wiping of a configuration's memory preserved.
* Skipping the construction, never the validation, of what a consumer does not
  ask for.
* A structural index of a block or a document, only if a profile still shows
  bytes scanned twice.
* GPU: not a card. Configuration files are small and their parsing branches on
  every byte; revisited only if a user brings a load of hundreds of MiB.

---

## What keeps a gain

* **A regression gate** (in place: CI `bench-gate`, P-1b, 427ec6a). CI fails a change
  that makes a format's large-document run more than 10% slower.
  Wall time on a shared runner is noise, so the gate counts
  instructions (`callgrind`, or `perf stat -e instructions`), and the
  wall-time numbers stay a report.
* **Speed is not the only number.** Every wave also reports code size
  (`.text` of the library, in the default and the `minimal` builds) and
  peak memory per MiB of input. Tables, unrolled loops and SIMD grow
  the code; on the embedded targets, growth of the
  `minimal` build is a cost, weighed against the gain, not ignored.
* **A reference point** (P-1b: the comparison and its page). The benchmark
  runs the same documents through other libraries, so
  "faster" means faster than something a user would otherwise pick,
  not only faster than before.
