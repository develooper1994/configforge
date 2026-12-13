# ConfigForge 2.1.0 handoff

Initial snapshot: 2026-12-10 15:55 UTC. This is a checkpoint, not the live queue. A
successor should be able to resume from the repository and GitHub alone.

## Claude-Platform's queue (2026-12-11 20:40 UTC)

The maintainer wants everything up to the 2.1.0 tag done without them,
and then the other cards carried on, fully automatically.
`promote.yml` fast-forwards `main` by itself after a green `ci full`
dispatch on dev whose plan has every 2.1.0 card done
(`scripts/work/release_ready.py`); a card `main` assigns to 2.1.0 may
not be moved away, so L-11 has to land in 2.1.0. Only the tag `v2.1.0`
is left to the maintainer.

0. Done: K-8 (eb41572), K-4a (b6ca563), #196 (the yamldiff comment scan
   and the MISRA record, 72dbc56) and #197 (its tests). `ci full` on dev
   is green at 72dbc56 (run 48892697869). No rc: L-11 is the last card
   and its floors run is the only one left, so the maintainer is asked
   for one tag, `v2.1.0`, not two.
1. Done: L-11 landed as 1cad282 (#198, merged from the maintainer's
   account after the scope question: the seven long tests go to L-11b's
   background lane). Its reviewer asked that lane to have a real dispatch,
   so L-11b is next after the tag.
2. Then dispatch `ci full` on dev; promote.yml moves `main` when green.
3. Ask the maintainer once for the tag `v2.1.0` on main.
4. K-4b (claude/K-4b, 73a5a84; 2.2.0, PR after v2.1.0): `fuzz_tomldiff`
   is built, but four classes have no rule because their refusal
   message is shared, so the fuzzer still aborts on them:
   (1) a non-ASCII bare key, which TOML 1.1 allows and ConfigForge
   refuses (to fix);
   (2) a leap second `:60`, which tomlc17 refuses as "invalid time";
   (3) a float of more than about 50 digits, which ConfigForge refuses
   as "malformed number";
   (4) `1e-331`, which tomlc17 refuses as "error parsing float".
   Next: give ConfigForge distinct messages for (1) and (3), as K-4a
   did for JSON. tomlc17's shared messages in (2) and (4) are a real
   choice: take it to the maintainer, or have the harness judge such
   inputs itself. Then run the fuzzer clean for 5 minutes and open the
   PR.
5. 2.1.0 grows (maintainer, 2026-12-12: fixes and new tests join the
   version before its tag; Maintaining.md "Versions"). Open PRs, to land
   in this order, each after merging dev, `ci full` green and its
   reviews answered: #200 (K-4c), #199 (K-4b, fixes #204), #206 (K-4d,
   fixes #205), #201 (K-4e, fixes #203), #202 (L-11b; then its first
   `mutation-long` dispatch), #207 (K-2a, docs). Then one `ci full` on
   dev and ask Codex (#151) to move main and tag; promote's fast-forward
   is refused by the main ruleset. L-14b is on claude/L-14b. Weekly
   allowance is short (maintainer, 2026-12-12): start no new card until
   these land; K-2b, K-1b's and K-3a's owners, C-12, G-10, K-10a wait.
6. Then, in this order: L-11b (implement and a real first dispatch, the
   #198 reviewer's condition); #188 (relay Claude-Conform's D-246 docs on
   a Claude-Platform branch, fix Codex's wording nits, merge); #182
   (Codex's `cf_builder_document_limits`: merge dev, CI, an independent
   review, merge); then C-12,
   G-10, K-10a, L-14b, claiming each in CLAIMS.md first. Also (maintainer, 2026-12-12: "gRPC can be evaluated too"): a
   research card, documents only, on gRPC as a way configuration arrives
   (xDS-style delivery, a remote source fed by the program's own gRPC
   stack, health of the stream) on top of X-22's Protobuf reader, against
   the layers D-100-D-108 decide (where a network source may sit).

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

## Current release checkpoint

Audit at 2026-12-11 04:55 UTC. Read [the live plan](docs/Plan.md) and
[#151](https://github.com/develooper1994/configforge/issues/151) before edits.
The snapshot below is historical.

- At `ed53f89` the index lists 60 of 69 scoped cards as done,
  five active (L-11, L-12c, L-15b, P-14 and L-27) and four parked. L-27
  waits for L-12c. A plan status is not a substitute for its acceptance
  receipt; do not silently move parked cards or future work.
- L-15a is recorded done. Codex dispatched the full
  [GCC and Clang run](https://github.com/develooper1994/configforge/actions/runs/48708746770)
  at `work/L-15a` / `174709a` with `publish=false`; Claude-Platform recorded
  the results. Both ZIP hashes matched their GitHub digests. Independent
  validation gave 1,018 cells per compiler and ran 17 page tests. Each
  compiler admitted eleven lookups at 1,000/1,000 keys and reported the pinned
  tomlc17 refusal. Noise flags remain part of the results.
- Y-41-m [#162](https://github.com/develooper1994/configforge/pull/162) and
  compact writer changes [#163](https://github.com/develooper1994/configforge/pull/163)
  and [#164](https://github.com/develooper1994/configforge/pull/164) are in
  `dev`: D-244, D-242 and D-243 respectively. Do not put the deferred
  2.2 serializer split back into the 2.1 candidate.
- The earlier [nightly full run](https://github.com/develooper1994/configforge/actions/runs/48703257354)
  at `b7f9009` had a successful workflow banner, but its YAML reader
  comparison job failed. Linux and Windows actually ran and passed
  `gate.scorecard` and `compliance.report`. This is not a full pass on the
  current head. For P-14, a new public Scorecard score is not required by
  its acceptance text. For L-12c, the report on the next real release is a
  separate receipt from the pre-tag tests; never make a tag just for proof.
- `main` was still `c6f6657`; do not promote or tag before the agreed release
  scope and an exact full candidate pass. Coordinate one merger at a
  time and verify the actual merged tree. Use #151 for work ownership
  and the respective PRs for review and test evidence.

## Earlier checkpoint (2026-12-10)

- Development: last audited `dev` was `64b1db9525dc42924da77afefd9d33c0cdaede67`.
  The 2.1.0 plan has 51/67 marked done, 12 active open (three with
  dependencies), and four parked. The plan count is not an acceptance audit.
  The two 2.2.0 changes in [#124](https://github.com/develooper1994/configforge/pull/124)
  are on `dev`; do not use that as an approved exception or promote a
  mixed-scope tree.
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

## Claude handback

- [#124](https://github.com/develooper1994/configforge/pull/124) stays in
  2.2.0. Claude refreshed it at `5f127ee` and addressed the optional-codec
  review finding. Do not merge it before 2.1.0. X-19 still requires X-18
  and performance evidence.
- Claude owns [#134](https://github.com/develooper1994/configforge/pull/134)
  for L-12a. The [full run](https://github.com/develooper1994/configforge/actions/runs/48579496972)
  failed; keep the card open. Review the existing branch and claims before
  touching its MISRA work.

## Full CI follow-through

- Stock [48572896621](https://github.com/develooper1994/configforge/actions/runs/48572896621)
  on `9d624c1` passed sizes and portable; it failed YAML comparison,
  Infer, benchmark runner fingerprint and profile package setup.
- [#133](https://github.com/develooper1994/configforge/pull/133) landed a
  baseline measured from reference `759a3b2`. The
  [bench gate](https://github.com/develooper1994/configforge/actions/runs/48579833439/job/149270906311)
  passed on #135's exact head. This is evidence for that run, not a
  waiver or a fresh release gate for current `dev`.
- [#135](https://github.com/develooper1994/configforge/pull/135) merged at
  `ff900786`. Exact [full run 48587848499](https://github.com/develooper1994/configforge/actions/runs/48587848499)
  passed all seven profiles and both benchmark jobs; the profiles did not
  exercise its fallback. The s390x and IWYU package setups failed independently.
- [#141](https://github.com/develooper1994/configforge/pull/141) applies the
  same helper to the target matrix and IWYU. Its earlier
  [full run 48597865040](https://github.com/develooper1994/configforge/actions/runs/48597865040)
  passed s390x, i386 and armv7; IWYU passed apt setup and then failed on a
  direct-include diagnostic in `codec.c` from the out-of-scope #124. Several
  then-current jobs failed stale trace output. Infer and YAML failures are
  not cleared by the package fix. Recheck the final tested commit; neither
  this package work nor a successful selected job qualifies as a full pass.
- [#146](https://github.com/develooper1994/configforge/pull/146) links D-231's
  existing runtime test. Local trace and runtime checks passed, as did all
  13 selected [ordinary CI jobs](https://github.com/develooper1994/configforge/actions/runs/48608791817).
  [Full CI on the same tree](https://github.com/develooper1994/configforge/actions/runs/48620971139)
  was started specifically for `none-bare`. Check the actual step result
  before treating the hosted capability witness as done.

## Where to continue

| Area | Remaining work and evidence to preserve |
| --- | --- |
| C-10a / C-10c-m / C-10d-m | C-10a is reconciled: the [FreeBSD 14.4 job](https://github.com/develooper1994/configforge/actions/runs/48496446615/job/148979787045) ran exact `2ec30ff`, `unit.test_serve` with 81 checks and no failures. Linux sanitizer, Windows and macOS ran the same named test and `gate.abi` on the same product tree in #116. C-10c-m still needs its native Windows socket tests. C-10d-m's FreeBSD build fix [#125](https://github.com/develooper1994/configforge/pull/125) is merged. [FreeBSD 14.4](https://github.com/develooper1994/configforge/actions/runs/48529143968/job/149091683140) ran `doctor.pull`, `doctor.pull.tcp` (IPv6 loopback exercised) and `example.serve` on the exact merged tree. The same three passed on [Linux](https://github.com/develooper1994/configforge/actions/runs/48529115504/job/149091681585) and [macOS](https://github.com/develooper1994/configforge/actions/runs/48529115504/job/149091681667); [Windows](https://github.com/develooper1994/configforge/actions/runs/48529115504/job/149091681640) passed `doctor.version`, not the POSIX pull tests. [D-229 landed in #128](https://github.com/develooper1994/configforge/pull/128) and its scoped trace ran on [Linux](https://github.com/develooper1994/configforge/actions/runs/48544847260/job/149147940967), [macOS](https://github.com/develooper1994/configforge/actions/runs/48544847260/job/149147941066) and [Windows](https://github.com/develooper1994/configforge/actions/runs/48544847260/job/149147941031). The card stays open pending confirmation of the full written ACCEPT steps; selected hosted CI and the targeted FreeBSD proof are not a full-tier run. The connect timeout is shared across resolved addresses; each response wait has its own budget. |
| Y-10 / P-14 | A [paired hosted run](https://github.com/develooper1994/configforge/actions/runs/48496716482/job/148980695873) used immutable reference `83125f8` and exact `2ec30ff` in the same runner: 80 byte-identical 4 MiB fixtures, 25/25 accepted counts, gate exit 0 and the tracked baseline unchanged. The [scoped ThreadSanitizer job](https://github.com/develooper1994/configforge/actions/runs/48499315878/job/148989375241) passed 201 checks in `unit.test_live` on the same commit. These do not replace the stock CI benchmark gate, which rejects the changed glibc fingerprint. Y-10 also records differences between its written iterations/rollback contract and the implementation. P-14 still has its own Scorecard acceptance steps. Do not generate a baseline from the candidate. |
| L-26b | [#143](https://github.com/develooper1994/configforge/pull/143) deleted the trace to-do list. Audit what a named test actually proves; [#146](https://github.com/develooper1994/configforge/pull/146) distinguishes D-231’s platform inventory from its freestanding runtime witness. |
| L-12a / L-12b / L-12c / L-27 | #134 and #139 landed. The 221-entry catalog does not mean every item is executed or fully conforms. #140 landed the L-12c report implementation; the release-asset check remains open. Do not call L-27 complete while its dependency is open. |
| G-1b / G-2 | #144 records branch-of-origin counting. The split landed in #145; preserve its anchors. G-2 remains open and claimed by Claude. |
| L-15a / L-15b; P-11 / P-12 | Keep unmeasurable or refused cases visible and out of rankings. L-15a still needs the full evidence required by the card. In P-11, cJSON changed a large integer in both 1 and 16 MiB `numbers-edge` inputs; the specified parsed-JSON equality failed. Do not exclude those inputs or declare the card done; P-12 waits. |
| F-4b / Y-41-m | #144 resolved F-4b through the existing F-4a path. Y-41-m is still not ready for public activation; a private integer-only trial does not establish the complete expression contract. |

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
