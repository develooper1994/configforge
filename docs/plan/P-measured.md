# P - the vector library carried further, and optimisation from measurement

What this group is for: the Roadmap's "Profiling after every benchmark",
"Where optimization learns from", "Beat the others at everything", the live
page, "Benchmarks fair, and without mercy", the SWAR and SIMD backend's
remainder, and the OpenSSF Scorecard. Every card here follows the rules of
`docs/plan/P-word-at-a-time.md` lines 1-86 (the scalar loop stays the
reference; C89; no byte past the end; nothing changed without a number; a
slow result is not a verdict until the code could be fast; the compiler and
the C library come first). P-3, in that file, waits for 2.4.0 and is not
rewritten here; P-4 is done. Each card here is read cold against the tree
before it opens (docs/Plan.md, "Read again after the layout changes").

Versions (docs/Maintaining.md lines 99-114): cards that change only `bench/`,
`scripts/`, workflows or documents are 1.9.0 (the open version: the
benchmark's own tooling, which P-1 says may come early). Cards that change a
reader, or that measure a backend, are 2.4.0 ("speed"; "last, so it measures
the code as it will stay"). A 2.4.0 card adds the heading
`## 2.4.0 — unreleased` to `CHANGELOG.md` above `## 1.9.0 — unreleased` if it
is not there yet.

Decision numbers D-164 to D-170 are used by the cards below, once each.
D-164 P-5, D-165 P-6, D-166 P-10, D-167 P-11, D-168 P-12, D-169 P-13,
D-170 P-14.

Left out on purpose, with the reason:

* **Print speed for YAML, TOML and CBOR, and parsing in parallel, and in-situ
  and lazy reading.** P-11 makes the `write` mode for JSON; the others are
  cards written from what P-11 finds (docs/Performance.md, "Not measured in
  this round"); parallel and in-situ reading belong to 2.0.0's ways to read.
* **The Roadmap's "A live optimization and benchmark page" and "Benchmarks
  fair, and without mercy"** are built (P-1b: `.github/workflows/bench.yml`,
  `scripts/bench/page.py`, the fifteen documents of docs/Performance.md,
  "The documents", the cold run at 256 MiB, `bench.touch` and `bench.probes`).
  What is left of them is P-11 (print), P-12 (the lead lines) and P-5 (the
  profile beside the numbers).
* **The Scorecard's repository settings** (branch protection, required
  reviews, signed commits, the Best Practices badge): P-15-m.

---

<a id="p-15-m"></a>
## P-15-m - The repository settings the Scorecard waits on (the maintainer's)

* **id**: P-15-m
* **goal**: the four Scorecard checks that no file can raise are met by the settings below.
* **why**: Scorecard's `Branch-Protection`, `Code-Review`, `CII-Best-Practices` and `Maintained` read GitHub's settings, an account, and the project's history. docs/Plan.md, "Waits on the maintainer", names these (repository settings: a ruleset on `main`).
* **needs**: P-14 (its table names the scores)
* **size**: small (the maintainer's, by hand; no agent card)
* **status**: parked: not now
* **Resume plan** (preparation only until the maintainer opens the card):
  * **Start when.** P-14's baseline is current and the maintainer has chosen which
    changes are compatible with the current release rules. The solo-maintainer review
    constraint stays explicit.
  * **Prepare in the repository.** Compare read-only settings where available to
    actual promotion behaviour. Prepare one recommendation at a time, with the
    expected Scorecard effect and how to reverse it. Do not change settings, add
    bypasses or reclassify findings.
  * **Record to close.** Record the next Scorecard result for each change and verify
    normal promotion still works. Record unavailable checks separately; activity-
    based scores are observations, not settings.
* **version**: 2.4.0
* **decided**:
  * **Parked: the loop skips it** (docs/Plan.md, "Waits on the maintainer"). P-14 stands alone.
  * **The settings**, from the Roadmap's "Repository settings" and Scorecard's checks: (1) a ruleset on `main`: require a pull request with one approving review, require the checks of `ci.yml` to pass (`gates`, `portable`, `matrix`, `shared`, `components`, `bench-gate`: the job names are `grep -n "^  [a-z-]*:$" .github/workflows/ci.yml`), require signed commits, no force pushes, no deletions; (2) two-factor authentication on the account; (3) the OpenSSF Best Practices badge: an account at bestpractices.dev, the project's form filled to the passing level, the badge added to README.md; (4) `Maintained` rises with age and activity and is not a setting. Pushing documents straight to `main` (CLAUDE.md, "Habits") needs the ruleset to list the maintainer as a bypass actor.
  * **Whether to do it** is the maintainer's: the loop's cards rely on direct pushes to `main` for documents and on the maintainer's bypass for code that passed CI (CLAUDE.md "Habits"). A required review by a second person is not possible on a one-person project: the ruleset can require the pull request and the checks without a review count, which raises `Branch-Protection` but leaves `Code-Review` low.
* **files**: none in the repository except `README.md` (the badge) and `docs/Scorecard.md` (the status column).
* **steps**: the maintainer's, in the repository's settings and at bestpractices.dev; then `python3 scripts/work/scorecard.py` and the status column of `docs/Scorecard.md` updated by hand.
* **accept**: the Scorecard's next weekly run shows the check raised.
* **stop if**: not applicable (a setting).
* **docs**: `docs/Scorecard.md`; `docs/Roadmap.md`: "The OpenSSF Scorecard score raised" gets 🟩; the Roadmap's "Trust that can be checked from outside": the Best Practices badge in README.md.

---
