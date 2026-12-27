# scripts

Developer scripts: things that build, generate or check. The three run
day to day sit here; the rest by purpose - `check/` (what a gate or a
verify step runs), `generate/` (what the build writes from the sources),
`release/` (versions and packages), `docs/` (the documentation site),
`buildenv/` (the development environment).

| Script | What it does |
| ------ | ------------ |
| `verify.cmake` | everything that has to be true before a commit; `-DTIER=1` (every commit) or `-DTIER=2` (a release) picks the steps (D-50), `-DSOURCE=index` checks only what is staged, `-DTEST_TIMEOUT=s` bounds a test (default 900), `-DEXTRA=kqueue;tidy;clang;shared;components;valgrind;proofs;wasm;abi;tsan;msan;ubsan-strict;afl;infer;yaml;profiles;sizes;compilers;fuzz;coverage;conformance` adds builds, `-DJOBS=N` bounds the parallelism of builds and tests, `-DWORK=dir` puts the staged copy in `dir` (under WSL, keep it off `/mnt/c`), and the copy with its build directories is kept from run to run, so a run rebuilds what changed; `-DFRESH=ON` (and every `-DTIER=2`) starts from nothing |
| `prestage.cmake` | before staging, in minutes: format what changed, regenerate `docs/Codemap.md` and `docs/API.md`, run the text check and the analyze build (GCC's `-fanalyzer`, cppcheck). `-DWORK=dir` for the build, `-DANALYZE=OFF` to skip it |
| `format.cmake` | formats and lints what changed, rewrites `docs/API.md` when C changed and regenerates `docs/Codemap.md` (`-DALL=ON` everything, `-DCHECK=ON` report only) |
| `check/stack.cmake` | every library frame against a budget, by feature; the build runs it after linking, and `-DOBJDIR=build/CMakeFiles/configforge.dir -DBUDGET=N` asks "what if" (D-37) |
| `release/version.cmake` | prints the version, or changes it everywhere it is written: `-DTO=x.y.z` rewrites `cf_version.h`, the vcpkg manifest, the Rust crate's and the Python package's, and opens a CHANGELOG section (D-40) |
| `check/conformance.py` | each reader against its standard's suite, and the project's own configuration against reference readers (`EXTRA=conformance`, docs/Conformance.md) |
| `check/proofs.cmake` | the bounded proofs of `tests/proofs` under CBMC (`EXTRA=proofs`, docs/Safety.md) |
| `check/wasi_run.js` | runs a test built for wasm32-wasi under Node's WASI (`EXTRA=wasm`) |
| `generate/buildid.cmake` | writes the commit a build comes from into `cf_build_id.h`; the build runs it on every build |
| `generate/matrix.cmake` | regenerates the five feature tables of `docs/Build.md` |
| `check/sizes.cmake` | measures library code by part and profile with GNU size (`-DWRITE=ON`), or checks the recorded measurements (`-DCHECK=ON`) |
| `generate/apiref.cmake` | regenerates `docs/API.md` from the public headers' comments; `gate.apiref` checks it is current |
| `generate/codemap.cmake` | regenerates `docs/Codemap.md` from source definitions and document headings. `gate.codemap` checks the line ranges |
| `work/brief.py <card id>` | prints the standard worker instructions, the card and its cited sections. `--max-bytes N` reports briefs over the byte budget |
| `check/ready.py <card id>` | says whether a card is ready to be carried out: its fields all there, status `open`, nothing `TO DECIDE`/`TBD`/`TODO`, no `?` or "either" in decided, every `cf_*_options` with its default, every `path:N-M` citation true (the file has the lines, a named identifier stands near them), every need done and not in a later version. One line `<id>: <check>: <what>` per failure, exit 1; `--all` reports every open card and exits 0; `--root <dir>` runs it on another tree. `work/brief.py` runs it first and refuses a card that fails (`--force` for a card being repaired) |
| `work/scorecard.py` | prints the public OpenSSF Scorecard checks in score order; `--file <json>` reads a saved result without the network (P-14) |
| `work/index.py` | writes docs/Plan.md's index from the card files and `docs/plan/Layout.md`. `--check` fails when the index is not what it would write (`gate.index`); `--done <id> <hash>` marks a card done and writes the index (`work.py land`, `land.sh`); `--root <dir>` runs it on another tree |
| `generate/limits.cmake` | `-DWRITE=docs/Limits.md` regenerates the limits page's generated blocks from the build options and the sources; `gate.limits` checks the page is current and that the decisions, tests and links it names exist |
| `generate/amalgamate.py` | generates the single-file distribution |
| `check/fetches.py`, `check/permissions.py` | every download in a workflow or a script listed in `check/fetches.txt` with how it is held, a commit or a SHA-256 (`gate.fetches`); every workflow's top-level token read-only (`gate.permissions`) |
| `check/check_formats.py`, `check/check_text.py` | every format string against what `cf_fmt` supports (`gate.formats`); every tracked text file without a NUL byte or a carriage return (`gate.text`) |
| `release/release_local.sh`, `release/release_local.ps1` | the release workflow's jobs run on this machine, from a tag: amalgamation and static musl Linux (podman), and Windows (MSVC) - for when Actions cannot run |
| `release/evidence.py` | `--out <dir>` assembles a deterministic evidence archive and a manifest that distinguishes missing items from unverified local evidence; does not publish (M-20) |
| `release/buildinfo.cmake` | `-DBUILD=<build dir> -DNAME=<archive> -DOUT=<file>` writes how an archive was built (compiler, generator, build type, every `CF_*` option) as Markdown, for the release notes (L-23) |
| `release/package_rust.cmake` | `-DWORK=<new-directory>` stages the C sources and examples inside a standalone crate, runs `cargo package --locked` with verification, then tests the unpacked package; never publishes |
| `docs/docs_site.py`, `check/check_docs.py` | MkDocs reads the existing repository Markdown with its original relative paths; the check requires rendered pages and searchable API entries before Pages deployment |

The usual sequence before a commit:

```sh
cmake -P scripts/format.cmake
git add -p
cmake -DSOURCE=index -DJOBS=2 -P scripts/verify.cmake
```

## Releasing without CI

When GitHub Actions cannot run (as in 2026-10, blocked by billing), a release
is the same steps by hand. After `version.cmake -DTO=x.y.z`, the dated
CHANGELOG heading and the tag pushed:

```sh
sh scripts/release/release_local.sh x.y.z dist             # Linux, with podman
pwsh scripts/release/release_local.ps1 -Version x.y.z -Dist dist   # Windows, with MSVC
cd dist && sha256sum * > SHA256SUMS
awk -v v=x.y.z '$0 ~ "^## " v "( |$)" {on=1; next} on && /^## / {exit} on' ../CHANGELOG.md > ../notes.md
gh release create vx.y.z * --title "ConfigForge x.y.z" --notes-file ../notes.md
```

The macOS archive needs a Mac; without one the release says so in its
notes. When Actions runs, the workflow is the way: pushing the tag
builds and publishes every archive, macOS's included (v1.0.0 was).

GitHub supplies the source zip and tar archives from the tag. Do not
upload another source archive; `SHA256SUMS` covers only the uploaded
amalgamation and platform archives. Use an empty `dist` directory so
an old artifact or checksum file cannot enter a new manifest.

The line against `tools/` is what ships: `tools/doctor` is a program a
user runs, so it is built and installed. Nothing here is.

## Language packages

From the repository root, `python -m build` uses the root
`pyproject.toml` to make a source distribution and a wheel built from it.
The wheel carries the shared library; no separate library installation
is needed. After installing the wheel, run
`python -I tests/python/test_package.py`.

For Rust, `cmake -DWORK=<new-directory> -P scripts/release/package_rust.cmake`
copies the native sources into the crate only while packaging, rather
than maintaining another copy. Cargo verifies the package and runs its
tests offline. `WORK/target/package/` holds the resulting `.crate`.
The shared CI jobs check both package forms on Linux, Windows and macOS.
Neither command publishes a package or creates a release.

## Documentation site

Markdown is the complete documentation; building or serving the site is
optional and is not needed to build, use or maintain the library.
`apiref.cmake` extracts header comments and implementation links into
`docs/API.md`; it does not generate library source code.

From an activated Python virtual environment:

```sh
python -m pip install -r scripts/docs/requirements.txt
python -m mkdocs build --strict
python scripts/check/check_docs.py build/docs-site
python -m mkdocs serve
```

The site reads the root README, contributor documents and `docs/`
directly, without maintained copies. Their repository-relative links
and edit links still point at the right files; the root documents are
also watched by `serve`. Search and code highlighting are built into
the static output, without a hosted search service, remote fonts or
browser-side highlighter downloads.

The `docs` workflow checks the generated API, builds with strict links
and anchors, verifies the search index, and deploys `main` to GitHub
Pages. Pull requests build and validate but cannot deploy. Pages must
be configured to use GitHub Actions in the repository settings. This
publishes development documentation, not a library release.

## work: a card from its worktree to main

The loop's steps 7 to 10 (docs/Plan.md), each one only if the one before
succeeded, on any machine: on Linux directly, on Windows in the WSL
distribution `buildenv/wsl-distro.ps1` makes. `CF_WORK` (a directory with
room; `D:\cf-work` when D: exists) and `CF_DISTRO` (`configforge-dev`)
change where.

`work/work.py` does all of it, one subcommand per step (Python 3.8+, the
standard library only; on Windows its Linux half runs through `wsl.exe`).
The `.sh` and `.cmd` files beside it (`verify.sh`, `verify-in.sh`,
`format.sh`, `ship.sh`, `land.sh`, `win.cmd`, `env.sh`) are being replaced
by it and will go. Every wait has a limit (`CF_STEP_MINUTES`,
`CF_LOCK_MINUTES`, `CF_VERIFY_MINUTES`, `CF_CI_MINUTES`); every failure is
one line and a non-zero exit.

| Command | Does |
| ------- | ---- |
| `work/work.py verify <id> [full\|quick]` | the staged tree, copied inside the machine's one lock (a queued run never deletes a running one's files), formatted with the pinned clang-format, built with clang as CI's clang job; in a full run also CI's `yaml` configuration (libyaml, XML, SQLite; skipped with a reason when a library is missing), then `verify.cmake` with the old compilers (`EXTRA=compilers`, plus `CF_EXTRA`). `STYLE=1` formats nothing and runs clang-tidy first: a milestone's end |
| `work/work.py format` | the files changed against `origin/main`, formatted: C and C++ with the pinned clang-format, CMake with cmake-format |
| `work/work.py ship <id>` | `verify`, and only if it passes the push and CI; a failed style step does not fail it, any other step does; a CI run still going after `CF_CI_MINUTES` is cancelled |
| `work/work.py land <id> "<subject>" [--dry-run]` | from the main checkout: main merged into the branch, `format`, `ship` (`SKIP_SHIP=1` skips it when the last commit passed), the branch squashed onto main with its tree checked, the index updated (the card done, the cards that waited only on it open), pushed, the worktree and branches removed; `--dry-run` prints the steps and does none |
| `work/work.py win <worktree> <id> [regex]` | the MSVC build and tests, found with vswhere, built under `CF_WORK`; `gate.format` is left to Linux |
| `work/check-all.sh [lane...]` | the organiser's check of a group of cards before its one full CI run: the tree copied to `/root/fc/src`, then the lanes (default, misra, clang, none, tidy, iwyu, ubsan, analyze, ruff) each in its own build directory, `LANES` (4) at once with `JOBS` (2) compile jobs each, under `nice`/`ionice`, so the machine stays usable; logs in `/root/fc/log` (`FC=<dir>` for another place) |
| `bench/fetch.cmake` (`cmake -DLIBS=<dir> -P`) | the libraries of the benchmark's comparison, each at the commit `bench/compare/libraries.cmake` pins: `git init`, a shallow fetch of the commit, checkout; one already there is left alone. The way `verify.cmake` fetches the conformance suites; never FetchContent (D-111) |
| `bench/run.py --scope quick\|full --build <dir> --cfbench <cf_bench>` | the comparison's cells: speed, instructions (callgrind), memory, size, probes; one JSON file (schema 1). `--check touch\|probes` is what `bench.touch` and `bench.probes` run |
| `bench/gate.py <results> [<baseline>]` | the gate on instructions: exit 1 when a 16 MiB read costs more than 110% of `bench/baseline/instructions.json`, 3 when the runner's compiler or C library is not the baseline's; `--write` makes the baseline from a CI artifact (D-111) |
| `bench/page.py --check\|--write <page>`, `--history <checkout> --out <dir>`, `--validate <results>` | `docs/Performance.md`'s generated blocks and the charts (`gate.perfpage` runs `--check`); the history is the branch `bench-history`, read when the site is built |
| `bench/lead.py --cut <results>`, `--write\|--check docs/Performance.md` | the "Lead lines" block of `docs/Performance.md`, written from `bench/lead.json` (`gate.readmelead` runs `--check`; `bench.lead` is its test) |
| `bench/changed.py`, `bench/publish.sh`, `bench/counted_run.sh`, `bench/check_docs.cmake` | whether the comparison's files changed (CI's `bench-smoke`); adding results to `bench-history`; the check `bench.docs` of the documents' checksums |
| `bench/profdiff.py old.json new.json` | compare the stored callgrind tables: shifts of five percentage points or more, appearances and disappearances |
| `bench/accepts.py --exe <cfb_compare> --libs <dir>` | the rivals' own test documents, some 2,000 in the trees that `bench/fetch.cmake` brings, through every reader: each one on which this library and a rival differ. By hand; it found a TOML document that three readers took and this one refused |
| `bench/counters.py --check`, `--exe <cfb_compare> [--exe <another>] --lib a,b --doc <file>...` | why a document is slow: cycles, instructions, wrong guesses and cache misses a byte beside a rival, the functions that have them, and for two builds a verdict that needs nine rounds of ten; `--check` says what the machine can do. Linux; docs/Performance.md, "Why a document is slow" |
| `bench/scaling.py results.json --expected bench/compare/scaling.expected` | report cost growth and per-byte outliers; exit 1 for a new finding or 2 for malformed input |
| `bench/check_survey.py docs/Performance.md bench/baseline/instructions.json` | check the form of the "What the fastest libraries do" table: eight cells a row, a baseline cell or `-`, a verdict of D-166's list (`bench.survey`) |
| `work/profile.py [--host H]... [--wsl] [--windows] [--json path] <format>...` | the profile of `cf_bench docs <format>` from HEAD, on every place it can reach (this machine, WSL, each ssh host; on Windows MSVC with Visual Studio's collector and xperf): perf, callgrind, cachegrind, heaptrack or massif and GCC's missed-vectorization notes where present; a missing tool or host is one `skipped:` line. One Markdown file in `CF_WORK`, optional JSON tables, one summary line per format; exit 1 when no profile was taken |

## buildenv: the environment, as a file

Every tool the build, the gates and the `EXTRA` steps use, written down
once so that "works on my machine" has a machine to point at.

| File | What it makes |
| ---- | ------------- |
| `buildenv/dev-setup.sh`, `buildenv/dev-setup.ps1` | the whole environment in one command, on the machine it runs on: setup.sh's list through apt, Homebrew's on macOS, the container elsewhere; on Windows MSVC, CMake, Ninja, Git, Python and LLVM through winget, and the WSL distribution below. `--check` / `-Check` names each tool and the verify step it serves, changing nothing |
| `buildenv/setup.sh` | the list itself: Ubuntu 26.04 packages, the pinned clang-format, shellcheck, ruff, actionlint, codespell and semgrep as CI runs them (each file by its hash, from `buildenv/*-requirements.txt`, which `buildenv/requirements-lock.py` makes from the `.in` files beside them), and the locales the suite asks for. Run as root, by the two below |
| `buildenv/Containerfile` | a container image from it, for `docker build` or `podman build` |
| `buildenv/wsl-distro.ps1` | a WSL distribution from it, `configforge-dev`, whose disk lives on the drive you name (`-Dir D:\cf-wsl`) - for a Windows machine where C: has no room or there is no container runtime |
| `buildenv/freebsd.sh` | a throwaway FreeBSD virtual machine, run from inside the environment, that builds the staged tree and runs the unit tests against the real kqueue |

These are the only scripts here that use the network, and only when you
run them: each downloads from the project that publishes the thing -
Canonical's base image, Ubuntu's archive, FreeBSD's CI image. The
`ubuntu-base` tarball and the FreeBSD image are checked against the
checksums those projects publish before anything uses them; the
container's base image is checked by the container runtime against its
registry digest, and packages by apt against Ubuntu's signatures.
Everything else in this directory, `verify` included, stays offline.

```sh
pwsh scripts/buildenv/wsl-distro.ps1 -Dir D:\cf-wsl
wsl -d configforge-dev -- cmake -DSOURCE=index -DWORK=/root/cfv -P scripts/verify.cmake
wsl -d configforge-dev -- sh scripts/buildenv/freebsd.sh /root/cf-freebsd
```

Without KVM - inside WSL there usually is none - the FreeBSD machine is
emulated, which takes tens of minutes and is still exact: the kqueue it
tests is FreeBSD's kernel, not the emulator.

`verify.cmake` is CMake rather than a shell script because a shell
script covers half the platforms this library claims, and the other half
would need a batch file kept in step with it. CMake is already required
to build.

`amalgamate.py` is Python because it is a build-time generator that
never reaches a user, so a dependency here costs nothing a consumer
pays. It runs in CI on every commit through `gate.amalgamation`.
