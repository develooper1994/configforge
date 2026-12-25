# M - the items that wait for the maintainer's word

These are the Roadmap items that change what a program may rely on (a new
language binding, the 2.0 breaks, the ways to read, a new interface for
digests) or that reach outside the repository (OSS-Fuzz, the registries).
Each was approved, and each open question answered, by the maintainer's
standing approval (docs/Plan.md, "For the maintainer", 2026-11-27);
everything around the question is decided in full, so a card
can open the day the answer comes. Work that needs the maintainer's own
access (registry settings, the OSS-Fuzz application, new repositories,
submissions to other projects) is a card of its own with an id ending in
`-m`, "parked" (docs/Plan.md, "Waits on the maintainer"); the agent cards
beside it stand alone. Decisions D-171 to D-185 are reserved for this group.
Every card is read cold against the tree before it opens (docs/Plan.md,
"Read again after the layout changes").

Standard ACCEPT of every agent card below (docs/Plan.md:69-114):
ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI, plus the card's own check.

<a id="m-19-m"></a>
## M-19-m - OSS-Fuzz: the application (parked)

* **id**: M-19-m
* **goal**: the project is accepted by OSS-Fuzz and the README may say "fuzzed by OSS-Fuzz".
* **why**: `docs/Roadmap.md:1077-1081`; a public, checkable claim.
* **needs**: M-18; the maintainer's own access
* **size**: small (the maintainer's)
* **version**: 2.4.0
* **status**: parked: not now
* **Resume plan** (preparation only until the maintainer opens the card):
  * **Start when.** M-18 is complete, and the maintainer chooses a contact and
    explicitly authorizes submission to OSS-Fuzz.
  * **Prepare in the repository.** Prepare a local submission checklist and verify
    the upstream-required files and ordinary build coverage, without opening an
    external PR or disclosing contact details.
  * **Prepared, 2026-12-12.** `oss-fuzz/` builds on the Ubuntu 24.04 image
    (`base_os_version: ubuntu-24-04`, the builder pinned by digest); the
    harnesses link `$LIB_FUZZING_ENGINE` (`CF_FUZZ_ENGINE`), so the AFL++,
    honggfuzz and coverage builds are no longer libFuzzer builds; each
    harness's seed files are zipped as `<harness>_seed_corpus.zip`; and the
    build script stops at its first failed step. `gate.ossfuzz` checks all
    four. Not submitted: the application stays the maintainer's.
  * **Record to close.** Track the upstream decision and the first successful
    upstream build and started fuzzing run. Until then, keep the current local
    coverage described accurately and do not add an OSS-Fuzz badge.
* **decided**: **Waits on**: the maintainer: a pull request to `google/oss-fuzz` adding `projects/configforge/` with the three files of `oss-fuzz/` (copied as they are, the contact filled), an email address Google accepts for reports (a Google account's address is required for the private bug view), and the application's review by Google. No agent step. When accepted: the README's badge and one line in `docs/Compliance.md` ("What may be said, and when", line 210) naming the date.
* **files**: none in this repository by an agent; after acceptance the maintainer (or a card) edits `README.md` and `docs/Compliance.md`.
* **steps**: the maintainer opens the pull request at `google/oss-fuzz`, answers its review, and tells the organiser when it is merged.
* **accept**: OSS-Fuzz's build status page shows the project building; the first fuzzing run has started.
* **stop if**: Google declines (too small a user base is the usual reason): drop the card and record it under "Done" in `docs/Plan.md` as dropped; ClusterFuzzLite stays.
* **docs**: after acceptance, `docs/Roadmap.md` "**OSS-Fuzz.**" (line 1356) to 🟩; `CHANGELOG.md` "### Added" under 1.9.0.

<a id="m-23-m"></a>
## M-23-m - Registry set-up (parked)

* **id**: M-23-m
* **goal**: PyPI and crates.io trust this repository's `release.yml` jobs, and the first publication has been made.
* **why**: M-22's jobs publish nothing until the registries know them (`docs/Roadmap.md:714-719`: "needs the registries' ... set up once by the maintainer", `docs/Maintaining.md:109`).
* **needs**: M-22; the maintainer's own access
* **size**: small (the maintainer's)
* **version**: 2.6.0
* **status**: parked: not now
* **Resume plan** (preparation only until the maintainer opens the card):
  * **Start when.** The maintainer explicitly lifts the publishing deferral; M-22,
    package names, account ownership and the intended release are verified again at
    that time.
  * **Prepare in the repository.** Prepare a release manifest for each registry
    (package/version, repository, workflow, environment, permissions); validate the
    staged packages without publishing or enabling publisher variables. Do not assume
    an old failed run is the target.
  * **Record to close.** Verify publisher identity against the chosen release, then
    verify exact package versions and artifacts on both registries; track each
    independently. If either fails, preserve the ordinary GitHub release path and
    leave that registry incomplete.
* **decided**: **Waits on**: the maintainer. (1) PyPI: create the project `configforge` (or a "pending publisher" for a new name) with publisher GitHub, owner `develooper1994`, repository `configforge`, workflow `release.yml`, environment `pypi`. (2) crates.io: the first release of a crate cannot be published by OIDC: the maintainer publishes `0.x` or the current version once by hand with `cargo publish` from the staged package (`scripts/release/package_rust.cmake`), then adds the trusted publisher (repository, workflow `release.yml`, environment `crates-io`). (3) GitHub: create environments `pypi` and `crates-io` (with required reviewers if wished), and repository variables `PUBLISH_PYPI=true`, `PUBLISH_CRATES=true`. (4) The name `configforge` is checked free on both registries first; if taken, a TO DECIDE for the name (the maintainer's) and M-22's package names change.
* **files**: none by an agent.
* **steps**: the maintainer does (1) to (3) and tells the organiser; the organiser opens M-24.
* **accept**: the next tagged release's `publish-pypi` and `publish-crates` jobs are green and the packages appear on the registries.
* **stop if**: a registry refuses the name or the publisher: the maintainer reports; M-22 is amended, not this card.
* **docs**: `docs/Maintaining.md` records the date and the environment names; nothing else.
* **Organiser's answers**: 2026-11-27, the maintainer defers publishing to PyPI and crates.io for now ("cargo ve pypi yayınlamalarını ertele"). The 1.9.0 tag's `crates` job failed only because crates.io wants a verified email on the account; `release.yml`'s `crates` job now waits on `vars.PUBLISH_CRATES == 'true'` as M-22 decides, so a release is green without it. Once (2) is done, 1.9.0's crate goes out by `gh run rerun 46010730161 --failed` with the variable set.

<a id="m-25-m"></a>
## M-25-m - Upstream submissions: vcpkg and ConanCenter (parked)

* **id**: M-25-m
* **goal**: the vcpkg port and the ConanCenter recipe are merged upstream.
* **why**: "the vcpkg and ConanCenter recipes submitted upstream" (`docs/Roadmap.md:714-715`).
* **needs**: M-22 (the recipes in `packaging/`, tested by CI: `.github/workflows/ci.yml:226-261`); a tagged release to point at; the maintainer's own access
* **size**: small (the maintainer's)
* **version**: 2.6.0
* **status**: parked: not now
* **Resume plan** (preparation only until the maintainer opens the card):
  * **Start when.** M-22 recipes pass clean in-tree installs, a tagged artifact with
    a stable checksum exists, and the maintainer authorizes each upstream submission.
  * **Prepare in the repository.** Prepare a local submission diff per upstream,
    referencing the same immutable release artifact. Validate recipe updates locally;
    no external PR or repository variable changes in preparation.
  * **Record to close.** Keep the two upstream results separate. Record each accepted
    PR and a clean registry install for that version; enable downstream checks only
    after the corresponding upstream acceptance is verified.
* **decided**: **Waits on**: the maintainer and the upstream reviewers. A pull request to `microsoft/vcpkg` adding `ports/configforge` from `packaging/vcpkg/configforge` (with the `versions/` database entry made by `vcpkg x-add-version configforge`), and one to `conan-io/conan-center-index` adding `recipes/configforge` from `packaging/conan` (its `config.yml`, `conandata.yml` with the release's URL and SHA-256 from `SHA256SUMS`). Upstream's reviewers' changes are folded back into `packaging/` by an agent card opened then.
* **files**: none by an agent now.
* **steps**: the maintainer opens both pull requests after a release; each upstream's CI must pass.
* **accept**: `vcpkg install configforge` and `conan install --requires=configforge/<v>` resolve on a clean machine.
* **stop if**: an upstream declines (usually for too few users): drop and record under "Done" in `docs/Plan.md` as dropped; the in-tree recipes stay.
* **docs**: set the repository variable `VCPKG_PORT_MERGED=true` (enables M-24's `vcpkg` job); `docs/Maintaining.md` records the date.

<a id="m-29-m"></a>
## M-29-m - Submissions and registry accounts (parked)

* **id**: M-29-m
* **goal**: ConfigForge is listed on Meson's WrapDB, the Bazel Central Registry, conda-forge, the ESP-IDF Component Registry, PlatformIO's registry and as a Zephyr module.
* **why**: M-27 and M-28 prepare; the submissions are other projects' and need the maintainer's accounts (`docs/Roadmap.md`, "Distribution, as infrastructure").
* **needs**: M-27, M-28, a tagged release; the maintainer's own access
* **size**: small (the maintainer's)
* **version**: 2.4.0
* **status**: parked: not now
* **Resume plan** (preparation only until the maintainer opens the card):
  * **Start when.** M-27 and M-28 produce clean staging trees, a stable release
    exists, and the maintainer chooses which channels to submit first.
  * **Prepare in the repository.** Use one checklist item per channel: source
    commit/release, artifact digest, local install, owner action and submission link.
    Use an ordinary installation test for Zephyr rather than assuming a registry
    listing.
  * **Record to close.** Record a clean install, exact version and evidence URL
    independently for each chosen channel. Do not mark pending reviewers or accounts
    as successful; record declined channels explicitly.
* **decided**: **Waits on**: the maintainer and each registry's reviewers. Pull requests to `mesonbuild/wrapdb` (the wrap), `bazelbuild/bazel-central-registry` (`modules/configforge/<v>/`), and `conda-forge/staged-recipes` (`recipes/configforge/meta.yaml`); `compote publish` (ESP-IDF) and `pio pkg publish` (PlatformIO) with the maintainer's accounts and tokens, run by the maintainer from the generated trees; the Zephyr module is listed by a pull request to the Zephyr modules list or used by `west.yml` entry (no registry), documented in `docs/Guide.md`.
* **files**: none by an agent now.
* **steps**: the maintainer submits each; reviewers' changes are folded back by an agent card.
* **accept**: each channel installs the release on a clean machine (the monthly check of M-31 and `registries.yml` cover the ones CI can reach).
* **stop if**: a registry declines: drop that channel and record it under "Done" in `docs/Plan.md` as dropped.
* **docs**: `docs/Maintaining.md` records each channel's date.

<a id="m-30-m"></a>
## M-30-m - The GitHub Action in a repository of its own (parked)

* **id**: M-30-m
* **goal**: `develooper1994/configforge-doctor` exists with `action.yml` at its root, tagged, and listed on the Marketplace.
* **why**: "the GitHub Action in a repository of its own with `action.yml` at its root, as the Marketplace requires" (`docs/Roadmap.md`, "Distribution, as infrastructure"); today it is `actions/doctor` inside this repository (`ls actions/doctor`).
* **needs**: a decision to rename (the repository's name is the maintainer's); the maintainer's own access (creating a repository and accepting the Marketplace's terms)
* **size**: small (the maintainer's)
* **version**: 2.4.0
* **status**: parked: not now
* **Resume plan** (preparation only until the maintainer opens the card):
  * **Start when.** The maintainer chooses the repository and distribution model, and
    separately authorizes any Marketplace submission or repository changes.
  * **Prepare in the repository.** Draft the Action contract, an external test
    consumer, a compatibility/migration note and options for maintaining the mirror.
    Keep publishing/sync manual unless a separately reviewed, narrowly scoped
    automation is approved; do not add credentials in preparation.
  * **Record to close.** Record the Marketplace listing, a successful external
    workflow using the tagged action, and the source commit behind the release.
    Preserve the in-tree Action until the new route is verified.
* **decided**: **Waits on**: the maintainer. Steps for the maintainer: create the repository; the organiser then opens an agent card M-30a that copies `actions/doctor/*` into a staging directory, rewrites its self-references (`uses: ./actions/doctor` in `.github/workflows/ci.yml:478-505`'s job becomes the new repository at a tag), and adds a workflow to this repository that syncs the directory to the new repository's `main` on each release (deploy key or fine-grained token: a secret the maintainer creates). That card is not written until the repository exists.
* **files**: none now.
* **steps**: as above.
* **accept**: a workflow in another repository runs `uses: develooper1994/configforge-doctor@v1`.
* **stop if**: the maintainer prefers to keep the Action in this repository: drop and record as dropped.
* **docs**: after the card: `docs/Doctor.md`'s Action section, `docs/Roadmap.md` item.

<a id="m-37-m"></a>
## M-37-m - The serialization library as a repository of its own, with its own amalgamation (parked)

* **id**: M-37-m
* **goal**: `lib/serialize` lives in a repository of its own, a second amalgamation `configforge_serialize.c` of the serialization library alone ships with it, and this repository takes it from there.
* **why**: `docs/Roadmap.md` ("The serialization layer becomes a library of its own in two steps"): step 2, "a repository of its own once that library has users of its own, or at 2.0, whichever is first. A second amalgamation of the serialization library alone comes with it"; X-15 rejected the amalgamation for now as "a card X-21b if someone asks": `scripts/generate/amalgamate.py --only serialize`, a test that the output compiles alone with `-DCF_WITH_TEXT_FORMATS=OFF`, and a gate. Version 2.0.0 is released; no user of the library alone has asked, and a repository, its name and its account are the maintainer's.
* **needs**: X-21, M-13
* **size**: large (the repository split); the amalgamation alone is small
* **version**: 2.6.0
* **status**: parked: not now
* **decided**:
  * **Waits on**: the maintainer: that a user of the serialization library alone exists or that the maintainer wants the split anyway, the repository's name and account.
  * **The amalgamation may be taken first and alone**, with no repository: `scripts/generate/amalgamate.py` makes one file for the whole library today; an `--only serialize` option, a test that its output compiles alone (including with `-DCF_WITH_TEXT_FORMATS=OFF`, X-21's option) and a gate are the X-21b of X-15's text. A card for it alone is written when someone asks.
  * Doctor, the sources and the bindings stay in this repository (`docs/Roadmap.md`: Doctor is a package of its own already; the platform layer and the sources "mean nothing" without the core).
  * **TO DECIDE (maintainer)**: how history moves (a `git subtree split` of `lib/serialize` keeps it; a fresh repository does not); how this repository then takes the library (a submodule, a fetched release, a vendored copy); who owns the `gate.abi` list of the library alone after the split.
* **files**: none now.
* **steps**: written when the card opens.
* **accept**: written when the card opens; a program builds against the serialization library alone from its own repository, and this repository's tests still pass.
* **stop if**: the maintainer does not want a second repository (drop and record as dropped).
* **docs**: `docs/Roadmap.md` (the item "The serialization layer becomes a library of its own"), `docs/Maintaining.md`, `CHANGELOG.md`.
* **notes**: empty.


<a id="m-38-m"></a>
## M-38-m - Release day of 2.2.0: what `SECURITY.md` promises (parked)

* **id**: M-38-m
* **goal**: on the day v2.2.0 is published, the maintainer publishes any security advisory that is due with it, and the release notes agree with it.
* **why**: `SECURITY.md` promises a fix "with an advisory published when it is released": the same day, not later.
* **needs**: v2.2.0 published; the maintainer's own access
* **size**: small (the maintainer's)
* **version**: 2.2.0
* **status**: parked: not now
* **decided**: the same day as the final release and after it, never with a release candidate: an advisory names the version to move to, so that version must exist.
* **files**: `CHANGELOG.md`, only if a "### Security" section is due, and only with the release itself.
* **steps**: the maintainer publishes v2.2.0; then any advisory due, on GitHub, with 2.2.0 as the patched version; then checks that the release notes say the same.
* **accept**: any advisory that was due is public on the day of the release and names 2.2.0; with none due, the card closes with that said.
* **stop if**: the release is a candidate, or was not published: nothing is made public. Nothing about an unpublished advisory goes into an issue, a pull request, a commit or this file (`SECURITY.md`).
* **docs**: none before the release.
