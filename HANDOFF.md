# HANDOFF (2026-12-06, 12:45 UTC)

State: the plan runs from docs/Plan.md's generated index (order:
docs/plan/Layout.md). No TO DECIDE is left in any card; only the
account-bound cards stay parked. The maintainer's standing approval and
release rights: docs/Plan.md "For the maintainer". Publishing to crates.io
and PyPI is deferred (M-23-m; the release's `crates` job is skipped while
the variable PUBLISH_CRATES is unset): do not chase it.

## Done today

1. 2.0.0 released (tag v2.0.0 on de9fa33); 2.1.0 opened.
2. On main (807685c, green full run 46166195752 on c16244e): L-25, M-35,
   K-9k, L-28, and the first 2.1.0 feature group: C-2a (units, D-113,
   D-222), C-8a (misreads, D-121), C-9 (migration, D-122), C-10a
   (cf_serve_report, D-123), F-1b (cf_emit_file, D-224), with the group's
   check fixes (stack frame, oom list, tidy, iwyu, cppcheck, ubsan in
   serve.c, MISRA records, MSVC /analyze, musl and check.mcdc, yamldiff).

## How a group runs (the maintainer, 2026-11-28)

Features first. Write the group's code first: each worker builds the
default preset and runs only its card's tests and the `gate.*` tests. Then
verify the group once: `sh scripts/work/check-all.sh` in WSL (every lane in
parallel on a copy of the tree; MISRA records rewritten
with `MISRA_WRITE=1` when counts move; README via
scripts/generate/matrix.cmake when docs/sizes.txt moves, from CI's `sizes`
artifact), then one core run (`gh workflow run ci --ref dev -f
tier=core`: the three-system matrix, clang, sanitize, minimal, lint,
portable, cortex-m), fix. The full tier (fuzzers, msan, tsan, valgrind, sizes, old compilers,
libyaml, ...) runs every night on `dev` at 03:00 UTC (nightly.yml
dispatches ci.yml): green -> promote.yml fast-forwards main to it; red ->
the first thing a session fixes, on `dev`. Main holds only what the full
tier passed (the maintainer, 2026-11-28: `dev` instead of `batch`, so
that main carries less risk). Measured 2026-11-28:
the full tier is 52 jobs, 166 job-minutes, 16 minutes of wall clock (afl),
and its random fuzz findings held a group back twice; the core tier and
check-all.sh together caught this group's stack, MSVC and oom faults.
The yamldiff job is not required: a red one is a new difference to
document or fix, not a block.

## Session of 2026-12-06 (stopped at 97% of the 5-hour window)

Prompt for the next session (any account): "Read CLAUDE.md, then
HANDOFF.md, and continue."

Done on dev: gate.misra's alloc.c counts (5.9: 8, 18.4: 4); every card's
step 1 branches from `dev`, not `main`; C-1a, C-4a, C-6a, Y-9 read cold
(cites qualified); C-2b and C-6a "Organiser's answers"; test_oom_paths
removes its two files; CLAUDE.md "Nothing unneeded" (merged from main).
Full run 47648332702 on dev (MISRA fix): read it first. Its earlier run
failed only on gate.misra (fixed) and yamldiff (not required: a new
"side events" difference to document in yamldiff.known).

Group 3 in flight (Codex, gpt-6.2-sol, medium; scripts/work/codex-card.sh):
1. C-1a: done by the deputy (Windows ACCEPT failed only on the sandbox's
   HKCU and local clang-tidy). The organiser's run of the script's
   Linux half (format, gates, commit, push to work/C-1a) was started; if
   work/C-1a on origin has no "C-1a:" commit, rerun it:
   `CODEX=true sh scripts/work/codex-card.sh D:/cf-work/C-1a work/C-1a x x <prompt> <report-with-STATUS:DONE> "C-1a: configforge diff over arrays of arrays (an inner array a value named by its index, one level)"`.
   Then land it on dev (work.py land), delete work/C-1a and its worktree.
2. C-2b: implemented, uncommitted work pushed as `work/C-2b-wip`
   (f232042d; the old remote `work/C-2b` is stale: delete it, then rename).
   Deputy: 79/79 targeted tests pass on MSVC; full MSVC build fails on an
   existing C4127 at lib/config/tests/test_places.c:237 (fix: a run-time
   false condition, never a constant), 3 tests need HKCU (sandbox). Left:
   Linux format, gates, ACCEPT-LINUX, commit, land.
3. C-6a: tests and golden files written, generator not (pushed as
   `work/C-6a`, 41b7e7e1). Stopped on a real question: the card's exact
   bash template uses unquoted `$(compgen ...)`, so an allowed value
   `*.json` globs to file names. Decide (likely: `local IFS=$'\n'`,
   `compgen -W` result read with `mapfile -t COMPREPLY < <(compgen ...)`
   so no globbing; or leave glob characters out like blanks), write it
   under the card's "Organiser's answers", rerun the deputy.
4. Next feature cards after these: Y-9, C-4a (ready), Y-10, C-8b, C-10b.
5. Y-1 landed on dev (f109d10e) but the index still says open: add the
   "Plan: Y-1 done" commit.
Every work/* branch and D:/cf-work worktree is deleted once its card lands.

## In flight

Local follow-up on `ca22b9d` (2026-12-06): the profile integration tests now
pass real command-line arguments, as required by the Windows wide command
line reader. The i386 toolchain uses the large-file ABI after QEMU reproduced
`EOVERFLOW` in directory enumeration. Two armv7 image tests now supply aligned
buffers. The install, amalgamation and MC/DC checks pass the cross-toolchain
settings through to their probes. The descriptor test runs its child through
the emulator. The C23 negative test detects compilers that advertise a draft
standard. Local default Linux (323 CTest entries), i386 and armv7 QEMU
(176 entries each), and s390x QEMU (177 entries) completed with exit 0.
MC/DC ran on all three cross targets. The s390x build's largest stack frame
was 1816 bytes against the 2048-byte limit.
The cross GCC 14 runs skipped the final-C23 negative test; native Clang 19
exercised it successfully.

Linux shared (330 entries), portable (314 entries), none (201 entries), and
minimal (238 entries) also completed with exit 0. The minimal include test
had applied a semi-dynamic sizing cap in a profile with fixed limits. It now
exercises the cap only in a build that supports it, and keeps the in-cap
chunked CBOR coverage in both.

The sanitizer preset (323 entries) and GCC analyzer build and test suite
(323 entries) completed with exit 0. The analyzer build used GCC's analyzer.
Cppcheck ran separately with exhaustive branch analysis on the five changed
C tests.

The latest nightly run inspected was `47601219084`. GitHub returned job
statuses, but the Cloud network denied CONNECT to
`results-receiver.actions.githubusercontent.com` with HTTP 403. The local
patch is based on `ca22b9d` and still needs the Windows shared and full CI
runs. The C-2b card's schema citations now pass `scripts/check/ready.py`.

3. Group 2 is on dev (stopped 2026-11-28 evening, maintainer: "finish and
   stop; Codex tomorrow"): Y-42, Y-1, the MC/DC tests for include.c,
   C-11, C-7, L-17, L-19a, then check-all.sh's fixes (eb59f7d) and the
   first full run's fixes (324d0f9). Nothing of group 2 is on main yet.
   The full run 46185229321 (on eb59f7d) failed on: gate.fetches
   (promote.yml's fetch, fixed), s390x's stack frame in
   cf_builder_create (fixed: CF_NOINLINE on builder_define_profile),
   i386's test_numeric under x87 (the i386 toolchain is SSE2 until card
   K-12 fixes the double rounding), armv7's test_alloc (a real fault,
   fixed: an arena block's payload starts after its rounded header),
   Infer (two ignores), ruff (exec bits). Local lanes default, ubsan,
   analyze, tidy pass on 324d0f9.
   The nightly full run 46218571469 (2026-11-29, on 69966b3) failed on
   eight jobs. Fixed in b6e866b: minimal and profiles (embedded-cbor)
   (test_appfiles's case_refusals unused), targets (s390x) (test_serialize's
   frame). Left, for Codex (one card each, read `gh run view 46218571469
   --log-failed`):
   - matrix/shared (windows-latest): unit.test_app_profile, case b and d:
     the profile is never found ("got=\"\" want=\"prod\""); the test's
     environment or path set-up does not reach the Windows code path.
   - targets (i386): 14 file-reading tests (test_file, test_include,
     test_appfiles, test_encoding, test_secretsdir, ...): one shared cause
     to look for first (32-bit off_t or stat under qemu-i386).
   - targets (armv7): gate.install, gate.amalgamation, unit.test_cloexec,
     check.mcdc (qemu-user limits go to scripts/check/targets-skip.txt
     with the reason; a real fault is fixed).
   - yamldiff: not required.
   **First thing next session:** run the full tier on dev (`gh workflow
   run ci --ref dev -f tier=full`; nightly.yml also does it at 03:00 UTC)
   and read what is left. Not yet looked at: armv7's gate.install and
   gate.amalgamation failures (they may be checks qemu-user cannot run:
   then they go into scripts/check/targets-skip.txt with the reason), the
   MC/DC measure after C-11 and C-7 (coverage job; the floor 81 is never
   lowered, D-233: add tests), yamldiff (not required). A green full run
   makes promote.yml fast-forward main to it (its first use: if main's
   protection refuses the push, push the commit by hand).
   L-17's `targets` job and L-19a's `arm64` job: when green, fill their
   rows' date and commit in docs/targets.txt and regenerate README's block
   (scripts/generate/matrix.cmake). L-19b (gate.matrix refuses a qemu row
   without a date and commit) waits for those rows; L-17-m (three required
   checks on main) opens after `targets` is green.
4. yamldiff.known has a new `to decide` rule (`&5?\n 1&:`, "mapping keys
   are not allowed in this context"): examine its cause in a later card.

## Next

5. Beside-cards later: L-26a, L-26b (traces), L-27 (after L-12c).
6. Codex's allowance returns 2026-11-29 09:47: give it most cards
   (scripts/work/codex-card.sh), K-12 among them. The maintainer: code
   for one platform or processor is allowed where it is really needed.
7. Lessons of 2026-11-28 for workers (put them in briefs): a stack frame
   under 2048 bytes on s390x too; Guarantee lines; oom_paths.txt; new .c
   files in amalgamate.py; a skipped test returns cf_test_done(); MC/DC
   both ways; no assignment in an if; const; narrow scope; format C with
   WSL's clang-format 22 (D:/cf-work/fmt-wsl.sh), not Windows'.

## Budget

One worker at a time past half the 5-hour window, none past ~70%. At 99%
weekly: everything pushed, this file current, and give the maintainer one
prompt for a session on another account ("Read CLAUDE.md, then
HANDOFF.md, and continue").

Delete this file when the steps above are done and nothing is in flight.
