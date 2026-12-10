# ConfigForge 2.1.0 handoff

Snapshot: 2026-12-10 16:55 UTC. This is a checkpoint, not the live queue. A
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

- Development: `dev` at `ff900786a0e35110cba1a0855cd233035f2a67db`.
  The plan marks **48/67** cards done; 15 are active and open (including
  four with pending prerequisites), and four are parked. A plan status
  is not proof of release acceptance; recheck Y-10 and the new MISRA cards.
- Release: `main` at `c6f6657a32ba1ffd155f07edef5e6ab8089b4d57`;
  latest release is **v2.0.0**, not 2.1.0.
- [#131](https://github.com/develooper1994/configforge/pull/131) is merged at
  `9d624c1e902674bcd089003de2414c0ea9d76590` with exactly the tested tree
  `04b5dc604538ea936efefb531dd2cc15499a37b3`. It reduces
  `cf_builder_create` stack use without changing the existing budget.
  [Ordinary CI](https://github.com/develooper1994/configforge/actions/runs/48564292892)
  passed all 13 selected jobs, with clean review, docs and dependency checks.
  [Linux acceptance](https://github.com/develooper1994/configforge/actions/runs/48564540860/job/149215604757)
  passed default, sanitize, portable, minimal and analyze on that tree.
  This does not replace a stock full-tier CI run or close C-10d-m.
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
- [#119](https://github.com/develooper1994/configforge/pull/119) is merged:
  the documentation checker requires whole API identifiers in the canonical
  page and its anchors. Six fixtures passed in ordinary CTest on
  [Linux](https://github.com/develooper1994/configforge/actions/runs/48505403725/job/149009951423),
  [macOS](https://github.com/develooper1994/configforge/actions/runs/48505403725/job/149009951422),
  and [Windows](https://github.com/develooper1994/configforge/actions/runs/48505403725/job/149009951747).
  The [strict site build](https://github.com/develooper1994/configforge/actions/runs/48505403452/job/149009884066)
  verified 1,319 search entries and 572 API implementation links. No
  trace row, site publication, or card status changed.
- [#115](https://github.com/develooper1994/configforge/pull/115) is merged:
  Y-1's link, spelling and text gates executed and passed on Windows and
  Linux, not merely a selection with no tests. [#113](https://github.com/develooper1994/configforge/pull/113)
  mapped D-134 to the Java comparison, which executed on all three systems.
  [#114](https://github.com/develooper1994/configforge/pull/114) corrected
  D-58's packaging contract; it did not map D-58.

## Coordination and release scope

- [#124](https://github.com/develooper1994/configforge/pull/124) was merged
  into `dev` at `f54b7e0` outside this lane. The plan still assigns
  K-10a and X-19 to 2.2.0. X-19 still needs X-18 and performance evidence.
  Do not promote that mixed development tree to 2.1.0 as-is. Reconcile the
  exact release scope without rewriting shared history.
- Claude landed [L-12a #134](https://github.com/develooper1994/configforge/pull/134)
  and [L-12b #139](https://github.com/develooper1994/configforge/pull/139).
  Claude owns [L-12c #140](https://github.com/develooper1994/configforge/pull/140).
  Preserve the 221-entry scope and distinguish inventory from checked rules.

## Full CI follow-through

- [#135](https://github.com/develooper1994/configforge/pull/135) is in
  `dev` at `ff900786`. Its [full run](https://github.com/develooper1994/configforge/actions/runs/48587848499)
  passed all seven profiles, bench smoke and bench gate. Profile logs did
  not exercise the archive fallback; that path has local mock evidence.
- That run failed to locate required packages before building in
  [s390x](https://github.com/develooper1994/configforge/actions/runs/48587848499/job/149299988563)
  and [include-what-you-use](https://github.com/develooper1994/configforge/actions/runs/48587848499/job/149299989359).
  Extend the same signed-source helper to those jobs, with no changes to
  their tool requirements or tests. Exact hosted proof is still required.
- Infer and YAML also failed on the older #135 candidate. Since that
  candidate predates [#137](https://github.com/develooper1994/configforge/pull/137),
  and additional analysis and benchmark changes are now in `dev`,
  check the current full run rather than reusing those conclusions.

## Where to continue

| Area | Remaining work and evidence to preserve |
| --- | --- |
| C-10a / C-10c-m / C-10d-m | C-10a is reconciled: the [FreeBSD 14.4 job](https://github.com/develooper1994/configforge/actions/runs/48496446615/job/148979787045) ran exact `2ec30ff`, `unit.test_serve` with 81 checks and no failures. Linux sanitizer, Windows and macOS ran the same named test and `gate.abi` on the same product tree in #116. C-10c-m still needs its native Windows socket tests. C-10d-m's FreeBSD build fix [#125](https://github.com/develooper1994/configforge/pull/125) is merged. [FreeBSD 14.4](https://github.com/develooper1994/configforge/actions/runs/48529143968/job/149091683140) ran `doctor.pull`, `doctor.pull.tcp` (IPv6 loopback exercised) and `example.serve` on the exact merged tree. The same three passed on [Linux](https://github.com/develooper1994/configforge/actions/runs/48529115504/job/149091681585) and [macOS](https://github.com/develooper1994/configforge/actions/runs/48529115504/job/149091681667); [Windows](https://github.com/develooper1994/configforge/actions/runs/48529115504/job/149091681640) passed `doctor.version`, not the POSIX pull tests. [D-229 landed in #128](https://github.com/develooper1994/configforge/pull/128) and its scoped trace ran on [Linux](https://github.com/develooper1994/configforge/actions/runs/48544847260/job/149147940967), [macOS](https://github.com/develooper1994/configforge/actions/runs/48544847260/job/149147941066) and [Windows](https://github.com/develooper1994/configforge/actions/runs/48544847260/job/149147941031). The card stays open pending confirmation of the full written ACCEPT steps; selected hosted CI and the targeted FreeBSD proof are not a full-tier run. The connect timeout is shared across resolved addresses; each response wait has its own budget. |
| Y-10 / P-14 | A [paired hosted run](https://github.com/develooper1994/configforge/actions/runs/48496716482/job/148980695873) used immutable reference `83125f8` and exact `2ec30ff` in the same runner: 80 byte-identical 4 MiB fixtures, 25/25 accepted counts, gate exit 0 and the tracked baseline unchanged. The [scoped ThreadSanitizer job](https://github.com/develooper1994/configforge/actions/runs/48499315878/job/148989375241) passed 201 checks in `unit.test_live` on the same commit. These do not replace the stock CI benchmark gate, which rejects the changed glibc fingerprint. Y-10 also records differences between its written iterations/rollback contract and the implementation. P-14 still has its own Scorecard acceptance steps. Do not generate a baseline from the candidate. |
| L-26b | [Trace.md](docs/compliance/Trace.md) and [the trace to-do list](scripts/check/trace_todo.txt) are canonical. 11 remained after D-75 landed in #130; D-59 names the rendered-output fixture and D-111 names only the instruction gate's comparison rules. Name tests that actually hold the decision; a build-only target proves no runtime behavior. D-58/D-70 packaging is checked in shared CI; that workflow step is not a named CTest. |
| L-12a / L-12b / L-12c / L-27 | L-12a and L-12b are marked done in the plan. The header findings were recorded as deviations; that is not a claim of zero reports. L-12c is in progress with Claude; L-27 remains dependent on it. |
| G-1b / G-2 | Frozen `main` has 137 decision sections; the `dev` at this snapshot has 166. The literal G-1b count and a no-loss split conflict. Do not delete decisions, change the criterion or land the split without the maintainer's choice. G-2 waits. |
| L-15a / L-15b; P-11 / P-12 | Keep unmeasurable or refused cases visible and out of rankings. L-15a still needs the full evidence required by the card. In P-11, cJSON changed a large integer in both 1 and 16 MiB `numbers-edge` inputs; the specified parsed-JSON equality failed. Do not exclude those inputs or declare the card done; P-12 waits. |
| F-4b / Y-41-m | F-4b graph behavior for cycles remains open; existing reports refuse cycles before a report exists. Y-41-m is not ready for public activation; a private integer-only trial does not establish the complete expression contract. |

The two `work/c10a-freebsd-evidence` and `work/bench-paired-evidence`
branches are temporary test dispatchers, not merge candidates. Their test
evidence is linked above. Do not merge their workflows into a product
branch; delete only the known dispatcher refs after confirming no newer
work is on them.

## Merge, release and next handoff

- Record a completed card with `python scripts/work/index.py --done <card> <implementation-merge>`
  only after the card's actual acceptance passes. An omitted, cancelled,
  local-only or different-platform run is not a pass for a hosted gate.
- Check review, the exact tested tree and the current base before a squash
  into `dev`. Check the resulting commit. Clean only a completed branch
  once its changes are safely on `dev`.
- Prepare later-version PRs separately and leave them unmerged until the
  current release ships. Only promote a later-version card if a current
  card has a demonstrated mandatory dependency on it. Record the exact
  dependency, minimal promoted scope and rationale in the plan. All normal
  review and acceptance still apply. No current open dependency needed this
  exception at this checkpoint.
- Leave `main`, tags and release publication alone until all version
  cards and full required checks pass and the normal promotion workflow
  accepts that exact commit. A green core run alone is not a release.
  Leave parked cards and owner-only settings unchanged; resolve them
  through the plan before release. Do not bypass branch protection.
- Refresh this file at a handoff: date, verified heads, live PRs, exact
  test evidence and the first next action. Keep durable decisions in the
  card or plan, and use Git history for earlier handoffs.
