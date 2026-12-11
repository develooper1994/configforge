# Safety manual

What a program that uses ConfigForge must hold for the evidence in this
repository to apply to it, and where each piece of evidence is. It is the
document ISO 26262 asks of a component developed out of context and IEC
61508-3 asks of a compliant item. It claims nothing it does not cite: every
sentence that says something holds ends with a path or a test name in
backticks, and `gate.manual` fails when one of them does not exist
(`scripts/check/manual.py`, D-235). What is not shown says "not shown".
It is not a certificate: `docs/Compliance.md` says what the library is and is
not.

## 1. Scope

The manual covers the library's C core, the sources under `lib/`
(the layers `docs/Layout.md` names). It
does not cover the tools, the language bindings or Doctor (`tools/`,
`bindings/`); no evidence below was gathered for them.

Last checked at version 2.1.0 (`lib/config/include/configforge/cf_version.h`),
commit 1b810f5. The maintainer updates this line at each release; the gate
does not check it.

## 2. The build the evidence is for

The evidence is for one build: the `misra` preset (`CMakePresets.json`), which
sets `CF_PROFILE` to `misra` (`cmake/profiles/misra.cmake`). That profile has
no directories, no reals, no XML, SQLite or C++ wrapper, one thread
(`CF_SINGLE_THREADED`), C89 only, the portable code paths and the scalar
scans.

CI builds and tests that profile in its `profiles` job
(`.github/workflows/ci.yml`), on the Linux runner's default C compiler, which
the workflow does not pin. Which compiler and which version built it is not
recorded in this repository: not shown.

Any other configuration (another profile, another compiler, another target,
another set of options) must be verified again by the user. Evidence gathered
on another build is evidence about that build: the sanitizer, ThreadSanitizer,
coverage and MC/DC runs are made on the `sanitize`, `tsan`, `coverage` and
`mcdc` presets (`CMakePresets.json`), not on `misra`.

## 3. Assumptions of use

Each line is one assumption and the evidence that it can hold.

1. **Memory comes from a fixed arena the caller supplies.** The program builds
   with `cf_build_in` over `cf_arena_fixed` and a buffer that outlives the
   configuration, and does not rely on the default allocator
   (`lib/base/include/configforge/cf_alloc.h`,
   `lib/config/include/configforge/configforge.h`). The arena is shown at
   every alignment and when it is full (`unit.test_alloc`, `unit.test_starve`,
   `tests/eva/eva_arena_fixed.c`). A build with no heap and no C library
   builds a configuration in such an arena (`tests/platform/freestanding.c`).
2. **Every status the library returns is checked.** A function whose result is
   the only way to know it failed is marked `CF_NODISCARD` (`gate.nodiscard`,
   `consumer.nodiscard`). The mark is `[[nodiscard]]` from C23 or C++17 and
   expands to nothing in the C89 `misra` build (`lib/port/include/configforge/cf_port.h`),
   so the compiler does not enforce this there: the user's own checker must
   (for MISRA, Rule 17.7).
3. **The library never ends the program.** No source of `lib/` calls `abort`,
   `exit`, `longjmp`, `assert` and the like, and every public function states
   one failure guarantee (`gate.guarantees`, `docs/Guarantees.md`). An
   allocation that fails returns `CF_E_MEMORY` on every path
   (`unit.test_oom`, `gate.oom`).
4. **One thread, or the contract of D-14.** The `misra` build is
   `CF_SINGLE_THREADED`: its reference counts are not atomic, so a program
   using that build calls the library from one thread only
   (`lib/port/include/configforge/cf_port.h`). The contract that reads of a
   built configuration are safe concurrently, and that building and releasing
   are the caller's to synchronise, is for a threaded build
   (`docs/decisions/D-14.md`, `unit.test_threads`); data races there are
   looked for by ThreadSanitizer (`.github/workflows/ci.yml`). That a threaded
   build holds the manual's other evidence is not shown.
5. **The stack holds the bound.** No library function's frame exceeds
   `CF_STACK_BUDGET` bytes, 1024 in the `misra` profile
   (`cmake/profiles/misra.cmake`, `docs/Limits.md`, `profile.stack_budget`,
   `scripts/check/stack.cmake`). The bound is for one frame: the depth of the
   user's own call chain above the library, and the sum of the frames below
   it, are the user's to add up. That sum is not shown.
6. **Input stays within the build's limits.** `CF_KEY_MAX`, `CF_MESSAGE_MAX`,
   `CF_PATH_MAX` and `CF_MAX_DEPTH` are fixed when the library is built
   (`cmake/ConfigForgeProfile.cmake`, `docs/Limits.md`, `gate.limits`,
   `unit.test_limits`), and a document is bounded to 64 times its size and
   1 MiB of keys and values (`docs/Safety.md`, `unit.test_budget`). What the
   library does with a key or value past a limit is in `docs/Limits.md`.
7. **The sources left out of the profile are not linked.** The `misra` profile
   builds only the parts it names (`cmake/profiles/misra.cmake`); the user's
   program links those and no other part of `lib/`. The MISRA analysis reads
   exactly the sources the profile builds (the test gate.misra, registered only in the `misra` build: `cmake/gates/GateMisra.cmake`). That the user's own
   link line leaves the others out is the user's: not shown.
8. **No allocation after initialisation, when the arena is the allocator.**
   The readers marked `Alloc: none` reach no
   allocator, checked against the compiler's call data
   (`docs/Guarantees.md`, `gate.guarantees`). That a whole run over a fixed
   arena takes nothing from the heap after initialisation is shown only for a
   build that has no heap to take from (`tests/platform/freestanding.c`); for
   the `misra` build, which has the C library, it is not shown.

## 4. Evidence

| What | Where | Held by |
| ---- | ----- | ------- |
| The MISRA C:2012 record: every finding of the checker on the profile, as a fix, a deviation or a `backlog` line | `docs/compliance/deviations.txt` | the test gate.misra, of the `misra` build only (`cmake/gates/GateMisra.cmake`) |
| The matrix: every rule and directive with its status | `docs/compliance/Matrix.md` | `gate.misramatrix` |
| The compliance report of a release, made from the record and the matrix | `scripts/generate/compliance_report.cmake` | `compliance.report` |
| CERT C: every rule and how it is checked | `docs/compliance/Cert.md` | `gate.cert`, the `analyze` preset (`CMakePresets.json`) |
| Proofs: CBMC up to a bound, Frama-C EVA for every value | `docs/Safety.md`, its "Proven" sections | `verify -DEXTRA=proofs` and `-DEXTRA=eva` (`scripts/verify.cmake`), `.github/workflows/eva.yml` |
| Coverage: line and branch (`COVERAGE_MIN`), condition outcomes with GCC's MC/DC (`MCDC_MIN`) | `scripts/verify.cmake` | floors that only rise, `check.mcdc` |
| Decisions traced to tests | `docs/compliance/Trace.md` | `gate.trace` |
| Failure, thread, signal and allocation guarantees of every public function | `docs/Guarantees.md` | `gate.guarantees` |

Each row is evidence about the build named in section 2, except where its
page says another. A trace is a name and a check, not a result of a run, and
not a claim that the tests cover every requirement (`docs/compliance/Trace.md`).

## 5. Known limits

* What is not yet proven: the floating point parser and printer, the blob's
  file reader, the codecs' tokenizers and `cf_live`'s ticket lock
  (`docs/Safety.md`, "Not yet proven"). The `misra` build has no reals.
* The MISRA record has `backlog` lines: findings not yet examined, which are
  neither fixed nor deviated. At the commit above there are 604 of them in 50
  rules (`docs/compliance/deviations.txt`, `docs/compliance/Matrix.md`); the
  compliance report prints the current counts
  (`scripts/generate/compliance_report.cmake`). The test gate.misra refuses a
  `backlog` line in a public header (`cmake/gates/GateMisra.cmake`).
* No tool is qualified: not the compiler, the checkers, CBMC, Frama-C or
  CMake. Their output is evidence for the user's process to weigh, not
  qualified results (`docs/Compliance.md`).
* Object-code coverage is not measured, and MC/DC is a share of condition
  outcomes, not 100% (`docs/Compliance.md`).
* The assumptions marked "not shown" above, which are limits until a test
  shows them.

## 6. What the user's process must still do

* Qualify the tools it relies on, the compiler and linker above all
  (`docs/Compliance.md`).
* Run integration tests on the target: the library's tests run on the CI
  runners and the emulated targets (`.github/workflows/ci.yml`), not on the
  user's hardware, compiler flags or C library.
* Make its own hazard analysis: what a wrong, missing or refused
  configuration value does in the user's system, and what the program does
  with every refusal the library returns.
* Verify again any configuration other than the one in section 2.
