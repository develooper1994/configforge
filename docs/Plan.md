# The plan

`docs/Roadmap.md` says what the work is and how far it has come. This
page says how to do it, one unit at a time, in enough detail that the
unit needs no design from whoever carries it out. It is written to be
followed literally by whoever carries it out: every choice that can be made in
advance is made here, and every choice that cannot is marked
**TO DECIDE** and is not to be guessed.

## The loop

Whoever works does this and
nothing else:

```
 1. git fetch; git status -sb; git log --oneline HEAD..origin/main
      behind      -> git pull --ff-only, read the new commits, go to 1
      diverged    -> STOP. Tell the maintainer. Reset, rebase and force nothing.
      dirty tree you did not make -> STOP. Ask the maintainer.
 2. If HANDOFF.md exists at the root: do its steps first, then delete it
      in the commit that finishes its last step.
 3. Open the index below. Take the first card whose status is "open"
      and whose "needs" are all "done", and which `python
      scripts/check/ready.py <card id>` passes (nothing left to decide,
      every citation true; `brief.py` refuses a card that fails it).
      A "parked" card (the section
      "Waits on the maintainer") is never taken and never stops the
      loop: skip it, and skip a card that needs it. No such card ->
      STOP: report which cards wait and on what.
 4. Card says TO DECIDE and the answer is not written in it -> ask,
      write the answer into the card, commit that alone, go to 3.
 5. git switch -c work/<card id>
 6. Do the card's steps in order. Never skip "see the test fail".
 7. Run ACCEPT (below). Not exit 0 -> fix, go to 7. After three tries
      on the same failure -> STOP: revert the unit (git restore, git
      clean of your new files), write what failed into the card under
      "Notes", commit that, report.
 8. Commit on the branch, as often as the work needs: the card's files,
      CHANGELOG.md and docs/Roadmap.md.
 9. git push -u origin work/<card id> (a push to work/* starts no CI; the
      maintainer, 2026-11-27: "anlamli degisiklik olsun sonra CI ile
      ugras"). ACCEPT's local runs are the card's check.
10. Only when the card is done - every step and ACCEPT green - squash it
      onto the development branch `dev` as one commit:
        git switch dev; git merge --squash work/<card id>
        git commit    # subject "<card id>: <its goal>", body: the
                      # branch's commit subjects, in order
        python scripts/work/index.py --done <card id> <that commit>
        git commit -am "Plan: <card id> done (<that commit>)"
        git push origin dev             # no CI either
      Delete the branch here and on the remote. Now and then, `python
      scripts/work/index.py --archive` moves done cards to
      docs/plan/Done.md. A card may go as soon as it is
      done, its version published or not (the maintainer, 2026-12-25).
11. A group of cards (four to eight, features first) on `dev` is checked
      once: `sh scripts/work/check-all.sh` on Linux, then
      `gh workflow run ci --ref dev -f tier=core`. Red -> fix on `dev`
      with a commit "Dev: <what>", run again. Green -> the group is done
      and the next one starts.
12. The full tier runs on dev every night (.github/workflows/nightly.yml).
      A green run alone does not move main. The promotion workflow checks
      the tested commit's changelog and plan: all cards for the next
      unpublished version, including any parked ones, must be done. Full
      CI must pass; an executed failed job still holds promotion if the
      workflow treated it as exploratory. Only then may main fast-forward
      to that exact commit without bypassing branch protection.
      Hold main on that snapshot until its security/quality checks and
      publication finish; dev can continue with the next version.
      A hotfix for a released version takes the existing protected main
      path and is brought back to dev.
      Go to 1.
```
```

A release reaches main only as the ready tree CI passed. Work that is not
done is never squashed: a branch that stops or is handed back keeps its
commits. The cards on main before this rule (T-3 and earlier) keep
their commits: main's history is never rewritten.

**Code first, style at the group's end.** A card's ACCEPT and ACCEPT-CI
ask for everything but the style checks: clang-format (`gate.format.c`,
CI's clang-format step and format-patch job) and clang-tidy (CI's
clang-tidy step). A card may land with those red. When the group of
cards ends - the cards of one milestone, before its release - one unit,
`style-<milestone>` (branch `work/style-<milestone>`), formats the whole tree with the pinned clang-format,
fixes what clang-tidy finds, and lands with CI wholly green. No release
is tagged before it.

Work that must stop between 5 and 10 writes `HANDOFF.md` - the state in
three lines, then numbered steps, each with its files, its test and what
done looks like -, commits it on the work branch and
pushes the branch.

## ACCEPT

A unit is done when these exit 0. Nothing else counts - not a reading of
the output, not a belief that it should pass.

**ACCEPT-LINUX** - on Linux, or in WSL from a copy off `/mnt`:

```sh
git add -A        # verify checks exactly what is staged
cmake -DSOURCE=index -DJOBS=3 -DWORK=$HOME/cfv -P scripts/verify.cmake
```

It runs the presets `default`, `sanitize`, `portable`, `minimal` and
`analyze` and ends with `all green`. `-DMODE=quick` runs `default`
alone, for the loop inside a step; the unit is accepted by the full run.

**ACCEPT-WINDOWS** - in a Visual Studio developer prompt (`vcvars64.bat`):

```bat
cmake --preset default && cmake --build --preset default && ctest --preset default
```

**ACCEPT-CI** - after the push:

```sh
gh run watch --exit-status $(gh run list --branch work/<card id> --workflow ci --limit 1 --json databaseId --jq '.[0].databaseId')
```

Before the squash, the whole suite once, by hand (`work.py land` does it
and refuses to squash on a failure; docs/Maintaining.md, "CI in two
tiers"). Pushes to the branch run only what their paths need:

```sh
gh workflow run ci --ref work/<card id> -f tier=full
gh run watch --exit-status $(gh run list --branch work/<card id> --workflow ci --event workflow_dispatch --limit 1 --json databaseId --jq '.[0].databaseId')
```

CI has what no single machine has: macOS, FreeBSD's kqueue, musl, the
pinned clang-format 22, clang-tidy 21, MSVC `/analyze`, cargo. A card
whose code runs only there (marked **CI-only**) is accepted by CI alone,
and is expected to take more than one push.

Four failures that are not the code, so that they are recognised:

* `gate.format.c` in CI and not locally: the local clang-format is not
  22.1.8. Rewrite the lines CI names so that no version moves them
  (no string literal continued over lines as a call\'s argument, no
  condition over more than one line); do not argue with the formatter.
* `doctor.api` "sixteen times the keys": it measures time. Rerun it
  alone before believing it.
* `gate.apiref`: a header comment changed. Run
  `cmake -P scripts/generate/apiref.cmake` and stage `docs/API.md`.
* `bench gate` exit 3: the runner's compiler or C library is not the
  baseline's; regenerate the baseline with `scripts/bench/gate.py --write`
  from the CI artifact `bench-quick` (D-111).

## A card

Every unit of work is a card in a file under `docs/plan/`. A card has
these fields and no others:

| Field | Holds |
| ----- | ----- |
| **id** | e.g. `W4-2`. The branch is `work/W4-2`. |
| **goal** | One sentence: what is true when it is done. |
| **why** | What it does for a value being able to say why it is what it is, or for the safety of reading it. |
| **needs** | The ids that must be done first, or "nothing". |
| **size** | The smallest that can do it: small (mechanical), medium (a specified change with its tests) or
large (a design, an interface, anything subtle). A larger one may always take it. |
| **version** | `X.Y.Z`, the release the card belongs to (docs/plan/Layout.md), or `not now`. Right after **size**. |
| **status** | `open`, `parked`, `parked: <why>` or `done (<short hash>)`. "waits" is never written: `scripts/work/index.py` computes it from **needs**. Right after **version**. |
| **decided** | Every design choice already made: names, signatures, error wordings, limits, what was rejected and why. This is the part whoever carries the card out must not have to supply. |
| **files** | The files to create or change, and the shared ones to touch last. |
| **steps** | Numbered. Each is one action with its command. The test comes before the code, and "see it fail" is its own step. |
| **accept** | Which ACCEPT applies, plus any check particular to the card. |
| **stop if** | The conditions under which nothing is changed and the card is handed back. |
| **docs** | The exact documents to update: the D-number to add, the CHANGELOG heading, the Roadmap row. |
| **Organiser's answers** | Only when needed: a question someone carrying the card met and the organiser (or, for a question of step order or of a fixture against the card's own rule, whoever carries it) answered, dated. They are part of "decided". |
| **notes** | Empty until someone fails at it; then what failed, dated. |
| **cost** | Optional, last: `<model>, <effort>, <turns> turns, <percent of the 5-hour window>`, written by the organiser when the card lands. |

A card that turns out wrong - its "decided" cannot be built as written -
is not repaired by whoever is carrying it out. That is a "stop if": the
unit is reverted, the obstacle is written under "notes", and the card
waits for someone able to redesign it. Following a wrong card
faithfully is the dearest mistake this plan can make.

## For the maintainer

Things only the maintainer can do or decide. Each unblocks the cards named.

* **Answered, 2026-11-12, for every card written so far**: where a card
  says TO DECIDE, the answer is the card's own recommendation. That
  covers H-5 (a group may write a secrets directory only when it is the
  private group of the user the directory belongs to), H-7 (an undefined key within "did you mean"
  distance of a sensitive key is kept as that secret), H-8a (the digest
  key comes only from the program; FNV-1a stays the default), W3-F2b
  (the scope it recommends) and W5-G2 (as it recommends). A card whose
  question is new, or whose recommendation cannot be built, still waits.
* **The order**, 2026-11-12: the library's own code first - what reads,
  bounds and explains a value - and the bindings after it, since a
  binding follows once the C is settled. One problem at a time, carried
  to done before the next is opened.
* **Asked, 2026-11-16**: three questions in the 1.7.0 cards, each with
  its options and a recommendation - S-1 (whether `cf_fmt`, the
  platform's name and its `_has_` queries, which the examples call,
  join the 1.x promise), S-4 (the serialization library's name) and
  T-3 (its program's name). Each waits for its answer.
* **1.7.0 released, 2026-11-20**: tagged by the maintainer on `dace0a5`;
  the release workflow published it with its five assets.
* **Decided without the maintainer, 2026-11-20, to be confirmed**: the
  three 1.7.0 items that had no card (one digest a purpose, trusted
  publishing, `doctor graph`) moved to 1.10.0 (`docs/Maintaining.md`,
  "Versions"), so that 1.7.0 is released with the tools its cards built.
  Trusted publishing needs each registry set up once by the maintainer.
* **Decided by the maintainer, 2026-11-20: the project serves real
  users.** tcc and pcc stay in verify's `compilers` step and in CI, but
  as information: their results are shown and a failure no longer stops
  a card (`scripts/verify.cmake`, `STEP_INFORMATIONAL`). GCC, Clang, MSVC
  and musl count. The compilers real users build with join as they are
  set up: bare-metal Arm (1.9.0), CompCert, SDCC; the paid embedded
  compilers (IAR, Keil, TI, Microchip) are wished for. W5-V2's tcc-only
  failure stays to be understood: undefined behaviour the sanitizers
  missed would be a real fault.
* 1.4.1 holds a changed default (response files are opt-in, D-79): it
  is released as 1.5.0 or as 1.4.1 - not decided.

* **Answered, 2026-11-26** (relayed from the maintainer's side session): every TO DECIDE discussed that day is answered, each under its card's "Organiser's answers" (D-220 to D-229; the cards they answer follow them and are open: C-2a, F-2a, F-3j, K-6a, K-6b, X-21, Y-11, Y-12, Y-16, Y-17, Y-18, Y-24, Y-27, Y-28, Y-29, Y-36, 2026-11-27). Cards written from those answers (2026-11-27): K-9a, K-9d to K-9g, K-9b, K-9c, K-10c-m, Y-15a, Y-15b, Y-41-m, Y-42, C-9-m, C-10c-m, C-10d-m (all done: `docs/plan/Done.md`).
* **The layout approved, 2026-11-26**: `docs/plan/Layout.md` (stage 0,
  then each `lib/` module: module, tool, bindings, documents; interim
  releases; the "not now" list) is the order of work. 2.0.0's breaks
  come early, right after 1.9.0.
* **The standing answer rule, 2026-11-26** (the maintainer): a question
  whose answer follows D-220, adds no external dependency and breaks no
  existing caller is answered by the card's own recommendation, without
  asking; whoever carries the card writes it under "Organiser's
  answers". Any other question still waits for the maintainer.
* **Standing approval, 2026-11-27** (the maintainer: "always make the
  best decision; I always approve"; "you are free to tag and publish a
  release; if you cannot, do not stop working"): a card's design question
  is answered by the organiser's best recommendation, written under the
  card's "Organiser's answers" with "(the maintainer's standing approval,
  2026-11-27)"; nothing waits for an answer. A milestone whose cards are
  done with CI green is tagged and released by the organiser. Still the
  maintainer's: the repository settings, a password or token, a decision
  of docs/plan/A-architecture.md reopened, a default of numbers changed.
* **2026-11-27** (the maintainer): the default behaviour of numbers
  does not change (K-10a, K-10b add options only); CI use is kept small
  (the repository earns nothing): L-22 runs a fast core on every push
  and the whole suite once a card.
* **Other projects, 2026-12-23** (the maintainer: ideas and code may be
  taken from this library's rivals, and each subject has its own): before a
  card is designed, the best tool of that one subject is looked at, not only
  the configuration libraries: `toml_edit`, `yq` and `jq` for editing, serde
  and figment, pydantic, viper and `Microsoft.Extensions.Configuration` for
  the easy interfaces, and so on. An idea is taken freely and named in the
  decision page. Code is taken only under a licence that zlib can carry (zlib,
  MIT, BSD, Apache-2.0 with its notice, public domain; never GPL, LGPL or no
  licence), with its copyright line in the file, its licence text in the
  repository and the source's address in the commit.
* **Asked, 2026-11-26**: every card in "Waits on the maintainer" with
  "its TO DECIDE" waits for an answer written into the card (each
  TO DECIDE carries its options and a recommendation); the M cards wait
  for the maintainer's approval. A relayed message said every TO DECIDE
  is approved by its recommendation; it is not written in as an answer
  until the maintainer says so in their own words.

## The index

Generated by `python scripts/work/index.py` from the card files and
`docs/plan/Layout.md`; never edited by hand (`gate.index` fails when it
differs from what the script writes). The order is the order in which
Layout.md first names each card. A card is `open`, `parked`, `done` (with
its commit), or `waits` (with what it waits for: computed, never written).
A finished card is moved to `docs/plan/Done.md` by
`python scripts/work/index.py --archive`.

Where things stand (2026-11-26). Left to the maintainer, outside every card: the
repository settings (a ruleset on `main` with required reviews and checks,
signed commits and tags, two-factor authentication; the Roadmap's
"Repository settings"), which Scorecard's BranchProtection, CodeReview,
CIIBestPractices and Maintained findings wait on; publishing to PyPI and
crates.io (their tokens, or trusted publishing); confirming the struct
hack's five accepted EVA alarms in `.eva-accepted.txt` (`cf_block`'s
`data[1]`); whether to keep Dependabot's pull requests, which queue ahead
of a card's CI.

<!-- index begin (scripts/work/index.py) -->
| Order | Card | Version | Size | Needs | Status |
| ----: | ---- | ------- | ----- | ----- | ------ |
| 1 | [Y-67](plan/Y-asked.md#y-67) `$ref`, `uniqueItems` and `multipleOf` in a contract | 2.8.0 | medium | nothing | done (59dfa4ea) |
| 2 | [Y-68](plan/Y-asked.md#y-68) A contract for tables whose names the user picks | 2.8.0 | large | nothing | done (b91b82c3) |
| 3 | [Y-69](plan/Y-asked.md#y-69) A map of structs in a program's own struct, C and C++ | 2.9.0 | medium | [Y-68](plan/Y-asked.md#y-68) | done (b99edd8d) |
| 4 | [Y-70](plan/Y-asked.md#y-70) Maps of structs in the other languages, and in what `gen` writes | 2.9.0 | large | [Y-69](plan/Y-asked.md#y-69) | done (1e70ae92) |
| 5 | [Y-71](plan/Y-asked.md#y-71) A program's struct under a key | 2.9.0 | small | nothing | done (9b551791) |
| 6 | [Y-72](plan/Y-asked.md#y-72) One table of a file as a source, and a file under a key | 2.9.0 | medium | nothing | done (390ac3cc) |
| 7 | [Y-73](plan/Y-asked.md#y-73) A path relative to the file that gives it | 2.9.0 | small | nothing | done (e07df984) |
| 8 | [Y-74](plan/Y-asked.md#y-74) Arguments, counted options and letters in one word | 2.9.0 | medium | nothing | done (f976068d) |
| 9 | [Y-75](plan/Y-asked.md#y-75) Commands, each with its keys | 2.9.0 | medium | [Y-74](plan/Y-asked.md#y-74) | done (f55345f2) |
| 10 | [Y-76](plan/Y-asked.md#y-76) A program's struct written back | 2.9.0 | medium | [Y-75](plan/Y-asked.md#y-75) | done (2db746f5) |
| 11 | [Y-77](plan/Y-asked.md#y-77) A search up to the project's root | 2.9.0 | small | [Y-76](plan/Y-asked.md#y-76) | done (1eb27b63) |
| 12 | [Y-78](plan/Y-asked.md#y-78) A text for an absent key in a reference | 2.9.0 | small | [Y-77](plan/Y-asked.md#y-77) | done (351cc93f) |
| 13 | [Y-79](plan/Y-asked.md#y-79) One text in a value, decoded by the program | 2.9.0 | medium | [Y-78](plan/Y-asked.md#y-78) | done (c3a0f89e) |
| 14 | [Y-80](plan/Y-asked.md#y-80) A profile's settings in the file itself | 2.9.0 | medium | [Y-72](plan/Y-asked.md#y-72) | done (da0751ab) |
| 15 | [Y-81](plan/Y-asked.md#y-81) A file that the value of a key chooses | 2.9.0 | medium | [Y-72](plan/Y-asked.md#y-72) | done (552dd32d) |
| 16 | [Y-82](plan/Y-asked.md#y-82) Headings in the usage, texts for commands, hidden keys | 2.9.0 | medium | [Y-75](plan/Y-asked.md#y-75) | done (c7665bf2) |
| 17 | [Y-83](plan/Y-asked.md#y-83) A null as absence | 2.9.0 | medium | [Y-67](plan/Y-asked.md#y-67) | done (2fbd4274) |
| 18 | [Y-84](plan/Y-asked.md#y-84) Relations within each table of a list or a map | 2.9.0 | medium | [Y-83](plan/Y-asked.md#y-83) | done (c9a92e1b) |
| 19 | [P-19](plan/P-measured.md#p-19) One load, faster than every other library's | 2.9.0 | large | nothing | open |
| 20 | [Y-50-m](plan/Y-asked.md#y-50-m) OpenZL as an optional backend, `CF_WITH_OPENZL` (parked) | 2.4.0 | medium | Y-15a | parked: when asked |
| 21 | [G-12-m](plan/G-guides.md#g-12-m) Being found: a comparison page, a terminal recording, two articles, and the posts (parked) | 2.6.0 | medium | G-3, G-8, L-15b | parked: not now |
| 22 | [M-37-m](plan/M-maintainer.md#m-37-m) The serialization library as a repository of its own, with its own amalgamation (parked) | 2.6.0 | large | X-21, M-13 | parked: not now |
| 23 | [L-30-m](plan/L-tools.md#l-30-m) MISRA C++:2023 for the C++ wrapper (parked) | 2.4.0 | large | L-12b, L-12c | parked: not now |
| 24 | [L-17-m](plan/L-tools.md#l-17-m) The `targets` jobs required | 2.4.0 | small | L-17 | parked: not now |
| 25 | [L-19-m](plan/L-tools.md#l-19-m) Arm devices run, recorded with their commit | 2.4.0 | small | L-19b | parked: not now |
| 26 | [P-15-m](plan/P-measured.md#p-15-m) The repository settings the Scorecard waits on (the maintainer's) | 2.4.0 | small | P-14 | parked: not now |
| 27 | [M-19-m](plan/M-maintainer.md#m-19-m) OSS-Fuzz: the application (parked) | 2.4.0 | small | M-18 | parked: not now |
| 28 | [M-23-m](plan/M-maintainer.md#m-23-m) Registry set-up (parked) | 2.6.0 | small | M-22 | parked: not now |
| 29 | [M-25-m](plan/M-maintainer.md#m-25-m) Upstream submissions: vcpkg and ConanCenter (parked) | 2.6.0 | small | M-22 | parked: not now |
| 30 | [M-29-m](plan/M-maintainer.md#m-29-m) Submissions and registry accounts (parked) | 2.4.0 | small | M-27, M-28 | parked: not now |
| 31 | [M-30-m](plan/M-maintainer.md#m-30-m) The GitHub Action in a repository of its own (parked) | 2.4.0 | small | nothing | parked: not now |
| 32 | [G-9-m](plan/G-guides.md#g-9-m) Publishing the fork and what it found | 2.4.0 | small | G-9 | parked: not now |
| 33 | [M-38-m](plan/M-maintainer.md#m-38-m) Release day of 2.2.0: what `SECURITY.md` promises (parked) | 2.2.0 | small | nothing | parked: not now |
<!-- index end -->

### Waits on the maintainer (skipped by the loop)

Work that needs the maintainer's own access or an outside party:
registry tokens or trusted publishing, repository settings, the OSS-Fuzz
application, tags and releases, paid tools, hardware that cannot be
reached (the maintainer, 2026-11-26). Each is a card of its own, apart
from the agents' cards, with status "parked". An agent card never holds
such a step: its agent part is written to stand alone, or it is parked
too. A parked card opens only when the maintainer says it can be done;
one that cannot be done is dropped and recorded under "Done" as dropped.
The linked cards give a start condition, preparation without external changes,
and evidence to close. Writing that plan does not open the card or change the
release gate.

| Card | Version | Waits on | Status |
| ---- | ------- | -------- | ------ |
| [L-17-m](plan/L-tools.md#l-17-m) | 2.4.0 | maintainer ruleset decision and evidence from active target checks | parked |
| [L-19-m](plan/L-tools.md#l-19-m) | 2.4.0 | approved pilot hardware, toolchain and a test window | parked |
| [G-9-m](plan/G-guides.md#g-9-m) | 2.4.0 | completed port, licence clearance and an approved public location | parked |
| [P-15-m](plan/P-measured.md#p-15-m) | 2.4.0 | maintainer decisions on the Scorecard baseline and repository policies | parked |
| [M-19-m](plan/M-maintainer.md#m-19-m) | 2.4.0 | M-18, approved contact and authorization to submit | parked |
| [M-38-m](plan/M-maintainer.md#m-38-m) | 2.2.0 | v2.2.0 published | parked |
| [M-23-m](plan/M-maintainer.md#m-23-m) | 2.6.0 | M-22 and an explicit end to the registry publishing deferral | parked |
| [M-25-m](plan/M-maintainer.md#m-25-m) | 2.6.0 | tested recipes, a tagged artifact and upstream submission authorization | parked |
| [M-29-m](plan/M-maintainer.md#m-29-m) | 2.4.0 | staged packages, a tagged release and chosen registry channels | parked |
| [M-30-m](plan/M-maintainer.md#m-30-m) | 2.4.0 | maintainer repository and Marketplace decisions | parked |

## Rules the finished waves left

The waves of 1.7.0 to 2.6.0 are done; `docs/plan/Done.md` has a line for each
card. What was decided on the way and still holds:

* Speed never comes at the cost of the `misra` and `minimal` profiles: the
  benchmark measures those profiles against the other libraries too.
* A card opens only when `scripts/check/ready.py` passes: no TO DECIDE, every
  option named with its default, every `file:line` finding its symbol, every
  need in the index.
* **Read again after the layout changes.** A card whose lines moved finds the
  symbol by name. A card is read cold again only when that check fails or the
  code it builds on changed in design; never a whole file, never in advance.
* What is deferred is a parked card, written once, so that no session
  discusses it again.
* An interim release is made when a group of cards is done (tags stay the
  maintainer's).

**Features first, and layers so that code is touched once** (the
maintainer, 2026-11-26, relayed from a side session: "put real feature
additions first; use abstraction layers to reduce refactoring"). Among the cards whose needs are done, the loop
takes first one that adds something a user of the library sees (groups
C, F, X, Y) before correctness, tools, documents or optimisation (K, L,
G, P); the index's order is kept until the maintainer settles the order
of the groups. A card that changes code another card will change again
does it through an interface of its component (D-100 to D-108: one
component a `lib/` directory, its internal layers behind interfaces), so
that the later card adds to the layer and does not rewrite its callers.
