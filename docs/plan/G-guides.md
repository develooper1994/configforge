# G - documents a reader can use

This group is for the reader who is not the author: documents short enough
to open (G-1a, G-1b, G-2), a page that takes a newcomer from the build to
`explain()` in each language (G-3 to G-6), the recipes that remain (G-7),
a playground on the documentation site (G-8) and the study of a program
not written for the library (G-9). Each card is read cold against the tree
before it opens (docs/Plan.md, "Read again after the layout changes"). The
gates that check documents are `gate.links` (lychee, local links), `gate.codemap`, `gate.limits`,
`codespell` and, in CI's `docs` workflow, `mkdocs build --strict` followed by
`scripts/check/check_docs.py`. Line numbers are those of `main` at 94602a2.

**How a test script runs here (read cold 2026-11-26).** The tests under
`tests/work/` are not `unittest` modules: each is a script whose `main()` reads
`sys.argv` and is registered in `tests/work/CMakeLists.txt` (`work.brief` runs
`test_brief.py <scripts/work/brief.py> <tests/work/data> <build dir>`; the fixture
tree is `tests/work/data/`, copied into a temp directory by the script). Every new
test script below (`test_decisions.py`, `test_split_decisions.py`,
`test_move_done.py`, `test_start.py`) is written the same way: arguments
`<script under test> <build dir>`, its own `TemporaryDirectory(dir=<build dir>)`
trees, registered as `work.decisions`, `work.split_decisions`, `work.move_done`,
`work.start` in `tests/work/CMakeLists.txt` under the same `if(Python3_Interpreter_FOUND)`.
It is run with `ctest --preset default -R "work\."` (never `python -m unittest`).
A python gate (`gate.decisions`, `gate.start`) is registered in
`cmake/ConfigForgeGates.cmake` with its own
`find_package(Python3 COMPONENTS Interpreter QUIET)` as `tests/work/CMakeLists.txt:1-4`
does, skipped with a `message(STATUS ...)` when Python is absent (that file has no
such lookup today). The Roadmap's marks paragraph is `docs/Roadmap.md:24-26`.

Order: G-1a, G-1b, G-2 (documents; G-1b before G-2 because both edit
`mkdocs.yml`), then G-3 to G-6 (G-3 first: it builds the gate the others
use), G-7, G-8, G-9. G-1a, G-1b and G-2 belong to 1.9.0 (the Roadmap places
them in no later row, and they change no code); the rest belong to 2.3.0
(docs/Maintaining.md:109, the row "more languages, and being found").
For a 2.3.0 card, the CHANGELOG heading is `## 2.3.0 — unreleased`: if
`CHANGELOG.md` lacks it, create it directly above `## 1.9.0 — unreleased`
with the same sub-headings. A new decision after G-1b is a new file
`docs/decisions/D-<n>.md` (its first line `## D-<n> — <title>`, the shape of
the preface of `docs/Decisions.md`) and a row in the index of `docs/Decisions.md`.
Before G-1b it is a section appended to `docs/Decisions.md` and a row in the
index (the index of `docs/Decisions.md`).

<a id="g-9-m"></a>
## G-9-m - Publishing the fork and what it found

* **id**: G-9-m
* **goal**: the ported daemon is published and the findings are written up where people read them.
* **why**: the Roadmap's "done" is "the change is published with what it found" (docs/Roadmap.md:693-694); publishing is the maintainer's.
* **needs**: G-9
* **size**: small (the maintainer's own steps)
* **version**: 2.4.0
* **status**: parked: not now
* **Resume plan** (preparation only until the maintainer opens the card):
  * **Start when.** G-9's evidence is complete, the upstream licence and attribution
    have been checked, and the maintainer approves the publication location and
    public content.
  * **Prepare in the repository.** Prepare the write-up privately: ConfigForge
    version/commit, setup, findings and limitations. Check the proposed tree and
    narrative for credentials, private URLs and unpublished data; do not push or
    contact upstream during preparation.
  * **Record to close.** Record the public immutable fork ref and
    licence/attribution, then verify the Guide/Roadmap link and run the documentation
    link gate. Keep findings tied to the measured example; do not infer wider
    compatibility.
* **decided**: a public repository under the maintainer's account, a README of the fork stating what changed and what was found (G-9's notes), a link from the Roadmap and the Guide's examples list (docs/Guide.md:26-54). Waits on: the maintainer's account and the choice of place.
* **files**: none in this repository but `docs/Guide.md` and `docs/Roadmap.md` (a link).
* **steps**:
  1. The maintainer pushes the clone's branch `configforge-port` to a public repository.
  2. A worker adds the link and one paragraph to the Guide's examples section and marks the Roadmap item 🟩.
* **accept**: the link resolves (`ctest -R gate.links`).
* **stop if**: the upstream's licence forbids a published fork carrying the change (read the licence file first).
* **docs**: Roadmap "Used by a program not written for it." 🟩.

<a id="g-12-m"></a>
## G-12-m - Being found: a comparison page, a terminal recording, two articles, and the posts (parked)

* **id**: G-12-m
* **goal**: an honest comparison page of ConfigForge with libconfig, inih, toml++, figment and .NET's `GetDebugView` is on the documentation site, a short terminal recording is in the README, two articles (why a value is what it is; a C89 YAML reader that passes all of yaml-test-suite) are written, and the maintainer has posted them where the C, C++, Rust and embedded communities and the curated lists read.
* **why**: `docs/Roadmap.md`, "Being found": only the playground is carded (G-8); the rest of the item ("An honest comparison page ...; a short terminal recording; two articles ...; then the C, C++, Rust and embedded communities and the curated lists") had no card. Posting, accounts and what is said in the maintainer's name are the maintainer's.
* **needs**: G-3, G-8, L-15b
* **size**: medium (the page, the recording and the drafts; posting is the maintainer's)
* **version**: 2.6.0
* **status**: parked: not now
* **Resume plan** (preparation only until the maintainer opens the card):
  * **Start when.** The maintainer says which venues and which of the two articles first, and that the playground (G-8) is live.
  * **Prepare in the repository.** The comparison page `docs/Comparison.md` (name to be confirmed when the card opens) from the numbers of `docs/Performance.md` and `bench/compare` (L-15a, L-15b: what is measured, with the libraries' versions) and from each library's own documentation read for the features compared (what each reads, whether it explains a value's origin, its licence and last release, as G-10 reads them); drafts of the two articles in `docs/articles/` as Markdown, each claim linked to a test, a number or a gate; the recording made with a tool the maintainer names, with the commands written out so it can be made again.
  * **Record to close.** Each venue, the date and the address of the post, written by the maintainer; a venue that declined is recorded as declined.
* **decided**:
  * Not decided: the page's name and place in `mkdocs.yml`; the recording tool; the venues. **TO DECIDE (maintainer)**: those three, when the card opens.
  * The page says where another library is better (a smaller footprint, a longer history, a different grammar): honesty is the point of the card, and every sentence about another library cites the page it was read from, with the day.
  * Written in the project's voice, as every document here.
* **files**: none by an agent now; known so far: `docs/Comparison.md` (new), `docs/articles/` (new), `mkdocs.yml`, `README.md` (the recording), `docs/Roadmap.md`.
* **steps**: written when the card opens.
* **accept**: the page builds (`mkdocs build --strict` where mkdocs is installed) and passes `check_docs.py`; each article draft has every claim linked; the maintainer's record of the posts.
* **stop if**: a library the page compares has changed its licence or its features since the day read (reread it first); the maintainer prefers no comparison page: drop and record as dropped.
* **docs**: `docs/Roadmap.md`, "Being found": 🟩 when the playground is live and the articles are published.
* **notes**: empty.
