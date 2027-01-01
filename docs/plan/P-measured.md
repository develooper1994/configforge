# P - optimisation from measurement

What is left of this group: the repository settings that the OpenSSF Scorecard
waits on. P-20 (the weakest cells) and P-21-m (many cores) closed with their
numbers in [Performance](../Performance.md), "Where a rival is ahead" and "One
document on many cores". Any change to a
reader follows the rules of [P-word-at-a-time.md](P-word-at-a-time.md) and the
rule of [Performance](../Performance.md). The other cards are in
[Done.md](Done.md).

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

---
