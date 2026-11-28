# HANDOFF (2026-11-28, 17:00 UTC)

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

## In flight

3. Group 2 on dev: Y-42, Y-1, the MC/DC tests for include.c (81.5%
   against the floor 81, measured before C-11; a margin of about 6
   outcomes), C-11 (b3182ed), L-17 (c2eecc3), L-19a (dac30fe). C-7 with a
   worker in D:/cf-work/C-7. Then: check-all.sh, an MC/DC measure, and a
   full run (not core: the new `targets` and `arm64` jobs have never run).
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
   (scripts/work/codex-card.sh).

## Budget

One worker at a time past half the 5-hour window, none past ~70%. At 99%
weekly: everything pushed, this file current, and give the maintainer one
prompt for a session on another account ("Read CLAUDE.md, then
HANDOFF.md, and continue").

Delete this file when the steps above are done and nothing is in flight.
