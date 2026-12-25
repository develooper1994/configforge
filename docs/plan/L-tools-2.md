# L - the tools, continued

The tools group after L-11 (mutation testing, `docs/plan/L-tools.md`): the
rest of the MISRA work (the public headers' zero, the matrix of every rule,
the compliance report), verify built from what CI builds, EVA over the float
half of `numeric`, the comparison with whole configuration libraries, the
sizes and work predicted and checked, and the targets the suite does not run
on yet (big endian, 32 bit, Arm, a Cortex-M). Cards ending in `-m` need the
maintainer's own access and are parked (docs/Plan.md, "Waits on the
maintainer"). Each card is read cold against the tree before it opens;
every `file:line` is of main at d14db1b (read cold 2026-11-26).

Decisions D-151 to D-158 and D-233 to D-236 (the safety-critical cards L-25 to L-28, written 2026-11-28) are written in the cards that decide them; the
worker copies each into `docs/Decisions.md` (the table at its top and the
section at its end).

<a id="l-17-m"></a>
## L-17-m - The `targets` jobs required

* **id**: L-17-m
* **goal**: the repository's branch protection for `main` lists `targets (s390x)`, `targets (i386)` and `targets (armv7)` as required checks.
* **why**: the Roadmap item says "Done when the three jobs are green and required"; a required check is a repository setting that only the maintainer's rights change.
* **needs**: L-17 (landed, the jobs green on `main`)
* **size**: small
* **version**: 2.4.0
* **status**: parked: not now
* **Resume plan** (preparation only until the maintainer opens the card):
  * **Start when.** The current `main` ruleset and its promotion path have been
    reviewed by the maintainer; the three checks have recently passed for the exact
    same protected-branch candidate and will run on future candidates without path
    skips.
  * **Prepare in the repository.** A worker collects the job names, producing
    workflow, and run/SHA evidence; then documents whether the promotion path can
    satisfy all three without a bypass. No settings are changed during preparation.
  * **Record to close.** Keep the read-back of the required contexts and a succeeding
    candidate run. If a required context is missing or could be skipped, keep this
    card parked instead of breaking promotion.
* **decided**: the maintainer's step, in the repository's Settings, Branches, the rule for `main`, "Require status checks", add the three names exactly as the job lists them in the Actions tab (`gh run view <id> --json jobs --jq '.jobs[].name'` prints them). No agent does it: it is a security setting of a repository (docs/Plan.md, "Waits on the maintainer"). The agent part of this item is L-17, which stands alone.
* **files**: none (a setting).
* **steps**:
  1. The maintainer opens Settings, Branches, edits the rule for `main`, adds the three checks, saves.
  2. `gh api repos/develooper1994/configforge/branches/main/protection/required_status_checks --jq '.contexts'` lists them.
* **accept**: the command of step 2 lists the three names.
* **stop if**: a name differs from the job's (the check is then never satisfied and no merge passes): the maintainer removes it and adds the right one.
* **docs**: `docs/Roadmap.md` item "Byte order, word size and a bare-metal target in CI" marked 🟩 when this and L-18a are done; `docs/Plan.md` "Waits on the maintainer": the row's status "done".

<a id="l-19-m"></a>
## L-19-m - Arm devices run, recorded with their commit

* **id**: L-19-m
* **goal**: for each Arm board the maintainer can reach, the suite is run on it and the line of `docs/targets.txt` becomes `hardware` with the board's name, the date and the commit.
* **why**: the Roadmap item says a target "moves up the list as a device or an emulator run becomes available, and a test run on hardware is recorded with the commit it ran"; no agent has a board.
* **needs**: L-19b (the gate that checks the line)
* **size**: small
* **version**: 2.4.0
* **status**: parked: not now
* **Resume plan** (preparation only until the maintainer opens the card):
  * **Start when.** One maintainer-approved pilot board, SDK/toolchain and non-
    production test window are available. Start with one board; expand one board at a
    time.
  * **Prepare in the repository.** Provide a reproducible build/test checklist and
    evidence template. Record board model, architecture, toolchain, commit, date and
    test summary; do not record hostnames, credentials or licensed SDK files.
  * **Record to close.** An ARM Linux board runs the suite for the named commit. A
    Cortex-M result names the board and the exact subset actually run. Emulators and
    build-only jobs remain labelled as such; failed or unreproducible results stay
    out of the hardware rows.
* **decided**: the maintainer's step. On a board with a C compiler and CMake (a Raspberry Pi, an Apple-silicon Linux VM is not "hardware" for this list: it is a virtual machine and is `runner`-like: the maintainer says which word fits): `cmake --preset default && cmake --build --preset default && ctest --preset default` exit 0 on the commit named; for a Cortex-M board, the library built by L-18a's toolchain file plus the maintainer's own test program linked for the board's vendor SDK (the project ships none: **the agent part, L-18a, stands alone**).
* **files**: `docs/targets.txt` (the maintainer's line, replacing the target's `none` line), `README.md` (regenerated).
* **steps**:
  1. The maintainer runs the command on the board and notes `git rev-parse --short HEAD`.
  2. A line `<board model, CPU>|hardware|<board name>|<date>|<commit>|<note>` in `docs/targets.txt`; `cmake -P scripts/generate/matrix.cmake` (the README block); `ctest -R "matrix|gate.matrix"` exit 0.
* **accept**: `ctest -R "matrix|gate.matrix"` exit 0 and the commit named exists (`git cat-file -t <commit>` prints `commit`).
* **stop if**: a test fails on the board: a finding (a card of its own), the line is not written as `hardware`.
* **docs**: `docs/targets.txt`; `docs/Roadmap.md` item "Arm supported well" updated by the maintainer; `docs/Plan.md` "Waits on the maintainer": the row's status.

<a id="l-30-m"></a>
## L-30-m - MISRA C++:2023 for the C++ wrapper (parked)

* **id**: L-30-m
* **goal**: `lib/cxx/include/configforge/configforge.hpp` has a rule matrix for MISRA C++:2023, a deviation record and a gate, as L-12a, L-12b and L-12c did for the C library.
* **why**: `docs/Compliance.md` lists MISRA C++:2023 for the wrapper as "later" and item 7 of "Order of work"; `docs/plan/A-architecture.md` ("MISRA C++:2023 applies to `lib/cxx/`"); L-12a and L-12b leave it out by name. The safety industry asks for it by name (`docs/Compliance.md`, "Considered and excluded").
* **needs**: L-12b, L-12c
* **size**: large (a licensed analyzer's run or a reading of the wrapper rule by rule; which is the maintainer's choice)
* **version**: 2.4.0
* **status**: parked: not now
* **decided**:
  * The wrapper is a thin header over the C API (`docs/Compliance.md`): one header of about 2,200 lines (`lib/cxx/include/configforge/configforge.hpp`), tested by `lib/cxx/tests/`. A rule that is about the C API's own code is the C matrix's, not this one's.
  * Shape, when the card opens: rule ids only, never the standard's text (D-152's rule, as D-236 applies it to CERT); the matrix generated from a list and held by a gate, as `gate.misramatrix` is (L-12b).
  * **TO DECIDE (maintainer)**: whether the check is a licensed analyzer's run (a report attached, as `docs/Compliance.md` allows for "A qualified tool's run") or a reading by a person or a worker, rule by rule, recorded in the matrix as `review`; and whether the wrapper's reach across language standards (`docs/Guide.md`, "One header, every standard"; `test_wrapper_cxx17.cpp`, `test_wrapper_cxx20.cpp`) is all held to the standard or only one of them.
* **files**: known so far: `lib/cxx/include/configforge/configforge.hpp`, `lib/cxx/tests/`, `docs/compliance/` (a new list and page, named when the card opens), `scripts/generate/misra_matrix.cmake` (the model), `cmake/gates/GateMisraMatrix.cmake` (the model), `docs/Compliance.md`.
* **steps**: written when the card opens.
* **accept**: written when the card opens.
* **stop if**: written when the card opens.
* **docs**: `docs/Compliance.md` (the MISRA C++:2023 row and item 7 of "Order of work"), `CHANGELOG.md`, `docs/Decisions.md`.
* **notes**: empty.

<a id="l-35"></a>
## L-35 - The MISRA backlog that grew since v2.0.0, worked down

* **id**: L-35
* **goal**: every `backlog` row of `docs/compliance/deviations.txt` that is larger than at v2.0.0 is back to its v2.0.0 count, by fixing the reports or by recording them as a `deviation` with a reason of their own, so `python3 scripts/check/backlog.py` against v2.0.0's file passes.
* **why**: D-251. Since v2.0.0, 294 rows grew by 1,994 reports (4,899 then, 6,320 on `dev` for 2.4.0); 468 of them came after v2.3.0. The check added with D-251 stops new growth, but it does not lower what is already there.
* **needs**: nothing
* **size**: large (1,994 reports in 294 rows; one commit a file)
* **version**: 2.7.0
* **status**: done (03d86984)
* **decided**:
  * **Order**: the files with the most growth first (D-251's list): `lib/config/src/bridge/include.c`, `lib/config/src/sources/appfiles.c`, `lib/config/src/bridge/expr.c`, `lib/config/src/core/config.c`, `lib/serialize/src/yamlparse.c`, `lib/numeric/src/numeric.c`, `lib/serialize/src/window.c`, `lib/config/src/core/validate.c`, then the rest.
  * **A fix, not a rewrite**: each report is fixed in the form the rule asks (parentheses for 12.1, an essential type for 10.4, a used result or a `(void)` for 17.7) without changing behaviour; a report the house style keeps (15.5's early return) moves to its `deviation` row, whose reason is already written.
  * **The count is cppcheck 2.19's**: each changed file's counts come from the `profiles (misra)` job of a full run, not from a local older cppcheck.
* **files**: the sources named above; `docs/compliance/deviations.txt`, `docs/compliance/Matrix.md` (generated).
* **steps**: per file: fix, run `ctest`, run the full tier, write the 2.19 counts, commit.
* **accept**: `python3 scripts/check/backlog.py <(git show v2.0.0:docs/compliance/deviations.txt)` exits 0; ACCEPT-CI with the full tier.
* **stop if**: a fix changes what a test sees; a rule's report is the addon's mistake (record it as `tool` and say why).
* **docs**: `CHANGELOG.md` under the open unreleased section, "### Changed": the backlog back to v2.0.0's; `docs/Compliance.md` if a new deviation reason is added.
* **notes**: moved from 2.6.0 on 2026-12-25: that version took the backlog from 6060 reports to 6009, not to the goal. It holds no behaviour back, and `scripts/check/backlog.py` stops new growth.
