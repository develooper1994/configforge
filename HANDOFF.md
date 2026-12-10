# ConfigForge 2.1.0 handoff

Snapshot: 2026-12-10 07:25 UTC. This is a checkpoint, not the live queue. A
successor should be able to resume from the repository and GitHub alone.

## Start here

1. Fetch `origin` and check `git status -sb` and the heads of `origin/dev`
   and `origin/main`. Do not reset or clean another worker's checkout.
2. Read [CLAUDE.md](CLAUDE.md), [AGENTS.md](AGENTS.md), [the plan](docs/Plan.md)
   and [CLAIMS.md](CLAIMS.md). Cross-check claims against the current branch
   list, open PRs and the generated plan. In particular, a historical claim
   on the merged #30 batch or the deleted C-10b branch is not current work.
3. Check the open PR list first. Then take the first eligible card in the
   plan: dependencies done and `python scripts/check/ready.py <card>` passes.
   Use `python scripts/work/brief.py <card>`. Independent ready cards can run
   in parallel; avoid sharing files between concurrent changes.

## Last verified state

- Development: `dev` at `8b5be2e1982116a1ab71907af98288f478317818`.
  **46/67** version cards are marked done; **44 of those 46** had their
  original acceptance evidence reconciled. C-10a and Y-10 need more
  evidence. The two counts measure different things.
- Release: `main` at `c6f6657a32ba1ffd155f07edef5e6ab8089b4d57`;
  latest release is **v2.0.0**, not 2.1.0.
- [#116](https://github.com/develooper1994/configforge/pull/116) is merged at
  `8b5be2e1982116a1ab71907af98288f478317818` (verified tree
  `7bdd8b0b04b10e2b29bc5a89930a6f5978e050fb`). It rejects absent, refused or
  duplicate 4 MiB counts without changing the tracked baseline, toolchain
  fingerprint check, or 10% limit. Local Python tests passed 26/26;
  [CI](https://github.com/develooper1994/configforge/actions/runs/48490653612)
  passed all 13 executed jobs, including `bench.gate` on
  [Linux](https://github.com/develooper1994/configforge/actions/runs/48490653612/job/148960511138),
  [Windows](https://github.com/develooper1994/configforge/actions/runs/48490653612/job/148960511231) and
  [macOS](https://github.com/develooper1994/configforge/actions/runs/48490653612/job/148960511254).
  Docs, dependency review and benchmark adapter checks passed. This is
  validation of the gate, not the hosted instruction comparison required
  by Y-10/P-14.
- [#115](https://github.com/develooper1994/configforge/pull/115) is merged:
  Y-1's link, spelling and text gates executed and passed on Windows and
  Linux, not merely a selection with no tests. [#113](https://github.com/develooper1994/configforge/pull/113)
  mapped D-134 to the Java comparison, which executed on all three systems.
  [#114](https://github.com/develooper1994/configforge/pull/114) corrected
  D-58's packaging contract; it did not map D-58.

## Where to continue

| Area | Remaining work and evidence to preserve |
| --- | --- |
| C-10a / C-10c-m / C-10d-m | C-10a still needs actual FreeBSD `unit.test_serve`. Linux kqueue emulation is not FreeBSD; the [old FreeBSD job](https://github.com/develooper1994/configforge/actions/runs/47928044520/job/147008605142) ran only the older `doctor.pull` and `example.serve` tests. C-10c-m needs its native Windows socket tests; C-10d-m still needs exact FreeBSD results and the D-229 record. |
| Y-10 / P-14 | The [hosted benchmark](https://github.com/develooper1994/configforge/actions/runs/48217931396/job/148010527112) stopped before comparison because the runner's glibc fingerprint changed. The 25-cell local paired run passed the unchanged threshold, but is not hosted evidence. On the hosted runner, build the immutable baseline source `83125f89bf43c7549649b1669791130cb1387d25` and the candidate under identical tools, flags and dependencies; verify identical input bytes and every required accepted count before applying the existing threshold. Never substitute a candidate-derived baseline. P-14 also has its own Scorecard acceptance steps. |
| L-26b | [Trace.md](docs/compliance/Trace.md) and [the trace to-do list](scripts/check/trace_todo.txt) are canonical. 14 remained at the checkpoint. Name tests that actually hold the decision; a build-only target proves no runtime behavior. D-58/D-70 packaging is checked in shared CI; that workflow step is not a named CTest. |
| L-12a / L-12b / L-12c / L-27 | L-12a is open: last checked public-header finding ledger, 19 rows / 43 reports with pinned Cppcheck 2.19.0. Matching the ledger is not a clean header result. The approved 221-entry scope is in the plan for L-12b; it does not waive L-12a. Follow the dependency order. |
| G-1b / G-2 | Frozen `main` has 137 decision sections; the current `dev` input has 165. The literal G-1b count and a no-loss split conflict. Do not delete decisions, change the criterion or land the split without the maintainer's choice. G-2 waits. |
| L-15a / L-15b; P-11 / P-12 | Keep unmeasurable or refused cases visible and out of rankings. L-15a still needs the full evidence required by the card. In P-11, cJSON changed a large integer in both 1 and 16 MiB `numbers-edge` inputs; the specified parsed-JSON equality failed. Do not exclude those inputs or declare the card done; P-12 waits. |
| F-4b / Y-41-m | F-4b graph behavior for cycles remains open; existing reports refuse cycles before a report exists. Y-41-m is not ready for public activation; a private integer-only trial does not establish the complete expression contract. |

## Merge, release and next handoff

- Record a completed card with `python scripts/work/index.py --done <card> <implementation-merge>`
  only after the card's actual acceptance passes. An omitted, cancelled,
  local-only or different-platform run is not a pass for a hosted gate.
- Check review, the exact tested tree and the current base before a squash
  into `dev`. Check the resulting commit. Clean only a completed branch
  once its changes are safely on `dev`.
- Leave `main`, tags and release publication alone until all version
  cards and full required checks pass and the normal promotion workflow
  accepts that exact commit. A green core run alone is not a release.
  Leave parked cards and owner-only settings unchanged; resolve them
  through the plan before release. Do not bypass branch protection.
- Refresh this file at a handoff: date, verified heads, live PRs, exact
  test evidence and the first next action. Keep durable decisions in the
  card or plan, and use Git history for earlier handoffs.
