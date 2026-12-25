# P - optimisation from measurement

What is left of this group: the repository settings that the OpenSSF Scorecard
waits on, and one load faster than every other library's. Any change to a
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

<a id="p-19"></a>
## P-19 - One load, faster than every other library's

* **id**: P-19
* **goal**: `whole_configforge` (D-281) loads its 24 settings in less time than libconfig, libConfuse and libucl, and its peak is not above theirs with TOML alone.
* **why**: the first numbers of the whole comparison: a load took 23 µs, and libconfig's 15 and libConfuse's 21. The lookup is the fastest. The maintainer asked to be ahead of the others, and of the version before, in nearly everything and with proof, and in speed first.
* **needs**: nothing
* **size**: large
* **version**: 2.9.0
* **status**: done (7758d49d)
* **decided**:
  * Measured by `whole_<library> --time` and by callgrind on a loop of loads, 292,278 instructions at the start against libconfig's 179,169, and by `strace -c`: 13 system calls a load, against 7.
  * After the features of its version: the maintainer wants the plan done before what makes it faster. X-29 is before it.
  * What the first look showed, a load each: the environment is gone through twice, and each variable is copied and checked as a key before its prefix is (400 calls for 200 variables; 55,000 instructions); a key's definition is 1,800 instructions, 24 times; a field's reading 1,300, by three searches for one key; the document's 656 bytes 46,000; `stat` three times, `fstat` twice, `lseek` twice, `fcntl` and a last empty `read` for one file. callgrind counts the wiping of an arena by the byte, which it is not. A quarter-second loop: 20 µs in the program and 2.5 in the system.
  * The order: the system calls of opening a file; memory that is cleared or taken larger than it is used; a key that is hashed, checked or searched for more than once; the environment.
  * What the load promises stays: where a value came from, the contract, what a file may be (a link that is swapped, a file that is not regular), strong guarantees, and frames of 2048 bytes. A check is not dropped for speed; it is done once.
  * The rule of docs/Performance.md for a change: 5 % in its cell with both compilers, and nothing else above 1 % worse.
* **files**: `lib/config/src/`, `lib/base/src/`, `lib/platform/src/`, `lib/text/src/`; last `docs/Performance.md` ("What was tried"), `CHANGELOG.md`.
* **steps**:
  1. The profile by function and by line; the list of what is done twice.
  2. One change at a time, with the count before and after; the ones that do not pay are reverted and written down.
  3. The 18 documents of the reader's comparison and the lookup, unchanged or better.
* **accept**: `load_us` of `configforge` under that of each other library, in the same run, with GCC and with Clang; ACCEPT-LINUX and ACCEPT-CI.
* **stop if**: the next change would break a promise above.
* **docs**: `docs/Performance.md`; `CHANGELOG.md` "### Changed"; `docs/Roadmap.md` ("The aim").
