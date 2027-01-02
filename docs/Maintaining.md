# Maintaining

What the code, the decisions and the roadmap do not say: how the work
is done here and what each machine it has run on needs. Read after
`CONTRIBUTING.md`, and keep it true in the commit that changes what it
says, as `docs/Roadmap.md` is.

## How the work is done

* **Verified units go to `main`**, and a release is a tag
  (`CONTRIBUTING.md`, "A release"). Code, commits and documents are in
  English.
* **The bar** (2026-10-29): SOLID, state of the art, each language with
  its own tools and packaging (clippy and rustfmt, `pyproject.toml`,
  `py.typed`); ideas only where they are genuinely useful; the machine's
  resources watched. A maintained library behind a `CF_WITH_*` option
  rather than one written here (2026-11-01), the default build still
  needing none.
* **Complete the agreed work before publishing.** 1.0.0 was released
  on 2026-11-01 with known defects and unfinished work; that was not
  completion. Deferred work stays open, and the next release waits for
  the agreed scope and its checks. A fix to a released
  version is a patch and an addition joins its milestone, a minor
  version once the milestone is done ("Versions", below); the plan is
  `docs/Roadmap.md`, "Next: 1.x".
* **GitHub Actions runs again** (2026-11-01; billing blocked it through
  2026-10): the v1.0.0 tag was built and published by the release
  workflow, macOS included. Every job is still run locally before a
  push - `scripts/verify.cmake` by tier (D-50) - and
  `scripts/release/release_local.sh` and `.ps1` remain the way to release when
  Actions cannot run.
* **Commits and files carry their maintainers' names only.** Suspended
  by the maintainer on 2026-11-19, while the work moves between two
  machines: the working notes are in `CLAUDE.md` at the root, and
  commits may carry a co-author line.
* **"Authorization"** means the Policy section of
  the original idea document (outside the repository,
  `ProjectIdeas/ideas/library/ConfigForge.md`, sections 8, 22 and 46).
  The read side is D-33, the write side D-42 (`cf_write`). Still open:
  automatic propagation to several targets (sections 23-24) and a
  policy file (section 12).

## Versions

**How one is written.** `MAJOR.MINOR.PATCH`, semantic versioning. The
number is written by hand in one place, `lib/config/include/configforge/cf_version.h`
(`CF_VERSION_MAJOR`, `_MINOR`, `_PATCH`); CMake and the Conan recipe read
it. `cmake -DTO=x.y.z -P scripts/release/version.cmake` rewrites it, and
the copies that cannot read it: `packaging/vcpkg/configforge/vcpkg.json`,
`bindings/rust/Cargo.toml` and its `Cargo.lock`, `pyproject.toml` and
`bindings/python/src/configforge/__init__.py`. Minor and patch stay below
100 (`CF_VERSION_NUMBER` packs them in two digits each). The tag of a
release is `vX.Y.Z`; the release workflow refuses a tag that disagrees
with `cf_version.h`. After the GitHub release exists the same tag publishes the Rust crate to crates.io and the Python wheels to PyPI, each once the maintainer has set its registry up ("Publishing to the registries" below); until then those jobs are skipped and nothing goes to a registry. The release's notes end with "How each archive was built", one record a job from `scripts/release/buildinfo.cmake`, read from that build's own cache. In `CHANGELOG.md` the work not yet released is under
`## X.Y.Z — unreleased` (the script opens it), and a release is the same
heading with its date, `## X.Y.Z — YYYY-MM-DD`. `gate.version` fails
unless the header, the project version, the vcpkg manifest, the Rust and
Python manifests and the CHANGELOG's newest heading name one version
(the heading may be dated or "unreleased"), and unless the Conan recipe
carries no version of its own.

**What moves which number.**

The 1.x promise includes the names returned by `cf_reason_name`.
The text of diagnostic messages remains outside that promise.

* **Patch**: only a fix to a version already released, made because the
  defect cannot wait for the milestone. Nothing new.
* **Minor**: a milestone of the table below, released when every card
  of it is done and CI is green - not a feature at a time. Work on
  `main` gathers under the one unreleased heading until then. A changed
  default, or an input refused that was accepted, goes in that minor's
  "### Changed" with its D-number.
* **A version without a new feature gathers** (the maintainer, 2027-01-02:
  "if no feature is to be added, bring the new version out by gathering
  meaningful gains in speed and changes"). Such a version is not cut for one
  gain: it waits until together they are worth an update. That is when at
  least three kinds of document, or one that programs meet every day, are read
  or written 1.2 times as fast as by the last release, with GCC and with
  Clang, or when there is a change a user would update for. Until then the
  work stays on the batch branch. A fault in a released version does not
  wait: it is a patch.
* **The scope is dynamic** (the maintainer, 2026-12-12: "fixes and new
  tests go into the version before it ships, without waiting; versioning
  is dynamic"). Until its tag is cut, a version takes every fix and every
  new test that is ready: the card's `version` moves to it, its entry goes
  under that version's CHANGELOG heading, and it lands by the usual PR,
  `ci full` and review; one more `ci full` on dev then precedes promote.
  A card is never held back for the next milestone only because its
  planned number was later. Only a card that is not ready waits; no
  release waits for one (rule 6b). The heading's date is the day the version
  reaches `main`; its tag may follow on a later one.
* **The order at the end of a version** (the maintainer, 2026-12-23).
  When every card of the version is done, and before its tag, always these
  three, last: a search for bugs (edge cases and the fuzzers), the CWE table
  read against what the version changed, and optimization, measured against
  the last release. What they find is fixed. Then the version is released,
  and the next one is begun without a pause and without being asked for.
  The round looks for problems; it opens no feature, and a gain that is
  not ready does not hold the release. A parked card (one that waits on
  hardware, an account or the maintainer) does not count as open.
* **Major**: made when the promise must break. What breaks it waits
  for the next major and is done there together, so a major is rare
  and holds every break at once. 2.0.0 is the first, and the numbering
  goes on after it (2.1.0, 2.2.0, ...): a major marks a break, not the
  end of the plan.
* **Experimental** (`CF_EXPERIMENTAL`): a function may come in outside
  the promise for its first minor; the card that opens the next minor
  makes it `CF_API` or removes it - `gate.abi` fails until one is done.
* A new item of work joins the milestone it belongs to; it does not
  make a new version number. An item no row fits goes under "Later",
  below the table, until the maintainer gives it a row. Only the
  maintainer adds or moves a milestone.
* **Planned ahead, not to the end.** The table holds what can be
  planned now; it is not the whole future. Rows are added at the end
  as work is asked for, and the last row is never "everything else".
* The version is opened once per milestone - the first card that needs
  a CHANGELOG entry runs `version.cmake`, as 1.6.0 was opened on
  2026-11-16 - and is not touched again until the release.

**Release candidates** (the maintainer, 2026-12-11; from 2.1.0 on;
the form after SemVer 2.0 and the practice of Python, Rust and
Kubernetes).

* **Never released unchecked.** A version is released only after the
  standard checks: every card of its milestone done and the full CI
  tier green on the commit tagged. A release candidate skips none of
  them; it only does not wait for a check of hours (a mutation run, a
  benchmark of a day) or, in an emergency, for one that cannot finish
  in time.
* **The tag.** `vX.Y.Z-rc.N`, N from 1 (the dot is SemVer's: `rc.10`
  sorts after `rc.9`, `rc10` would not). `cf_version.h`, the packages
  and their registries keep `X.Y.Z`; nothing goes to crates.io or PyPI
  for an rc.
* **One more rc for each fault.** A fault a check finds in rc.N is
  fixed on `dev` through the loop, and the fixed commit, green again,
  becomes rc.N+1. The fix and the dated CHANGELOG are all that may
  separate the final release from its last rc: no card, no feature.
  `dev` may move on meanwhile; the final tag then goes on the last rc's
  commit, or on a branch `release/X.Y` cut from it that holds only the
  fixes.
* **Where it lives.** An rc may stay on `dev`; its CHANGELOG section may
  still say "unreleased". The release workflow publishes it as a
  prerelease that is never the latest and opens no announcement.
  `promote.yml` and the ABI base count only plain `vX.Y.Z` tags. Its
  assets named by the tag (amalgamation, compliance report, Windows and
  macOS archives) say `X.Y.Z-rc.N`; those named by the build itself
  (the musl archive, its SBOM, the evidence archive) say `X.Y.Z`, as the
  final release's will: the release they sit on tells them apart.
* **The final tag** follows when the long checks have passed on the
  last rc's code, never before. A fault in a version already released
  is a patch, `X.Y.Z+1`, which may have rcs of its own the same way.

**The milestones** (decided 2026-11-16, laid out again 2026-11-19; on
2026-11-20 the three 1.7.0 items that had no card - digests, trusted
publishing, `doctor graph` - moved to 1.10.0, beside the newcomer's other
distribution items, so that 1.7.0 is the tools its cards built).
Each item of the Roadmap is in one row.

| Version | Theme | Holds | Released when |
| ------- | ----- | ----- | ------------- |
| 1.6.0 | hardened, and native | every hardening card: H-2 the contract `doctor gen` writes, checked by the compiler; H-5 a directory others can write to (done); H-6 `--redact-all`; H-7 an undefined key named like a secret; H-8a a digest that cannot be tested without a key; H-8b Doctor tells digests of different keys apart. Wave 3's rest: the native sources - W3-F2a the platform capability for macOS's user defaults, W3-F2b `cf_builder_preferences`, W3-F2c reading CFPreferences on macOS, W3-F2d user defaults in C++, Rust, Python and the Guide, W3-F3 `cf_builder_credentials` in every language | every card above is done, CI green, the macOS job included |
| 1.7.0 | tools and a smaller promise | Doctor kept to reports, the `configforge` front door, `configforge gen`, the serialization library's own tool; wave 5: W5-V1 `convert`, W5-S1 `schema --from`, W5-G1, W5-G2 and W5-G3 code generation in C++, Rust and Python; the smaller 1.x promise (internals fenced, an experimental tier) with the serialization layer as a library target of its own, before the first new format | each item is done and a consumer test builds against the serialization library alone and against ConfigForge alone |
| 1.8.0 | measured, and laid out | P-1, the benchmark of large documents, and the comparison with other libraries, its page kept by CI; the layers of docs/plan/A-architecture.md: one directory per component under `lib/` (D-100), the vector library with its scalar reference and its choice of backend (D-101), composed codecs for what is almost a format (D-103), a refusal's place and reason (D-107), every text UTF-8 inside with another encoding read only by name and `configforge codec recode` (D-108); the helpers each reader writes again (UTF-8, escapes, numbers, whitespace, line and column) as one internal layer behind an interface, with a scalar reference; the serialization sources laid out by what they share; build profiles by name (`CF_PROFILE`); the C version raised per file, with a warning, (the cumulative C99 and C23 layers of the old list are D-104's layer for C and this); the feature matrix made from the build; `docs/Limits.md`; the formats' table with what each can do; one diagnostic model, its breaking part kept for 2.0.0; W5-V2 every pair of formats; W5-G4 generators outside the tree; T-5 Doctor's aliases removed | each item is done, and the benchmark's numbers before and after the layout are on its page |
| 1.9.0 | trusted, on every target | outside trust checks: cppcheck on the library, the `misra` profile, the public headers with no violation, the deviation records and `gate.misra`; the CERT matrix, the CWE table and the known weaknesses of other libraries' CVEs as tests; mutation testing; the release built twice and compared; differential fuzzing against other readers; OSS-Fuzz; proofs with CBMC; the safety manual and the evidence pack with each release. A baked configuration, read with no parser linked (D-104, layer 1 for C). Big-endian, 32-bit, Arm and bare-metal CI, each target with how it was shown; the embedded presets and the `minimal` build held to numbers | `gate.misra` and the three CI jobs are green and required, and the release carries its evidence pack |
| 1.10.0 | what a newcomer misses | publishing to the registries by trusted publishing (each registry set up once by the maintainer); one digest a purpose, SHA-256 for a fingerprint that decides, a digest the program gives; `doctor graph`, if asked for; the platform's file locations with profiles; misreads noticed; help and completions from the contract; durations and sizes; value migrations; `.properties` against Java's own reader | each item is done |
| 2.0.0 | ways to read, and what breaks once | wave 8: the stream reader, the dynamic sizing modes, the image header's layout. The ways to read designed with the stream: the events as a public API (SAX), in-situ strings, lazy reading. The diagnostic model's breaking part, and whatever else 1.x held back | each break is done and listed under the release's "### Changed" with its D-number |
| 2.1.0 | more formats | "More formats, and what a format is": MessagePack first, then BSON, UBJSON, Smile, Ion, Bencode, property lists, HCL, HOCON, KDL, Avro, Protobuf, Thrift, FlatBuffers, Cap'n Proto, TLV as embedded devices write it, a stream; each on the shared layer and under the `misra` rules from its first line | each format has its reader, writer, vectors and fuzz target, and is on the benchmark's page |
| 2.2.0 | files written back | wave 6: every operation on a file's data written back in its format; a file written whole or not at all, with `examples/c/settings.c` moved onto it; an override file the library owns; a reload that names the keys it changed | each item is done |
| 2.3.0 | more languages, and being found | wave 7: Go and .NET. The build-time layers for C++ (tiers 11 to 26) and Rust, and the facade that chooses between them and the core (D-104). A report asked of a running program; the OpenTelemetry and OPA recipes; a "Start here" page a language; distribution and being found, the WebAssembly playground first; one program not written for the library moved onto it; the language server | each item is done; Go and .NET each have tests, an example and a CI job |
| 2.4.0 | speed | P-2 and P-3, word at a time; the vector library's SWAR and SIMD backends (D-101), chosen at build time and at run time, by hand first and then automatically; build options (LTO, PGO) measured; threads for documents that split. Last, so it measures the code as it will stay (the maintainer, 2026-11-17) | each change kept is on the benchmark's page with its numbers, and the `misra` and `minimal` profiles are no slower |

**Laid out again, 2026-11-26** (the maintainer): from 1.9.0 on, the
versions are those of `docs/plan/Layout.md`, "Interim releases"
(2.0.0's breaks early; 2.1.0 onwards one module each). The rows above
from 2.0.0 down keep their themes until a card moves them.

**Later**, no row yet: the SIMD backend as a library of its own, if a
second project asks for it; the GPU, if a user brings the load
(`docs/plan/P-word-at-a-time.md`).

1.0.0 to 1.5.0 came in two weeks, a feature a version. From 1.6.0 a
version is a milestone. Until 2026-11-19, 2.0.0 was to be the end of
the plan; since then it is the version that breaks, and the numbering
goes on after it, so the table plans as far ahead as is useful and no
further (the maintainer, 2026-11-19).

## Publishing to the registries

`release.yml` has two jobs that run after `publish` on a tag that is no
release candidate (M-22, D-183):

| job | publishes | runs when the repository variable | its environment |
|---|---|---|---|
| `publish-crates` | the crate `scripts/release/package_rust.cmake` stages and tests | `PUBLISH_CRATES` is `true` | `crates-io` |
| `publish-pypi` | the five wheels of `wheels` and the source distribution of `sdist` | `PUBLISH_PYPI` is `true` | `pypi` |

Each registry trusts the workflow's identity (OIDC): it is told once, by the
maintainer, the repository, `release.yml` and the environment (M-23-m), and
no token is kept. crates.io wants a crate's first version published by hand.
`gate.publish` fails when one of the two reads a secret, when another job
asks for an identity token, and when an action is not pinned by its commit.

`registries.yml` then installs that release from each registry on a clean
machine and reads a value with it, after every release and once a week; a
failure opens an issue, or adds to the open one. Its `vcpkg` job waits for
the variable `VCPKG_PORT_MERGED` (M-25-m).

`wheels` and `sdist` run in every rehearsal, so a wheel that does not build
or does not load is found before the tag. A wheel is `py3-none-<platform>`:
one for every Python 3. The Homebrew formula is `packaging/homebrew`; the
`homebrew` job of `ci.yml` builds and tests it from the checkout.

The recipes for Meson, Bazel, conda-forge, ESP-IDF, PlatformIO and Homebrew
name the last release (D-263). After a release, in one commit:

    gh release download vX.Y.Z -p '*-amalgamation.tar.gz'
    curl -sSLO https://github.com/develooper1994/configforge/archive/refs/tags/vX.Y.Z.tar.gz
    python3 scripts/release/packaging.py release --version X.Y.Z \
      --archive configforge-X.Y.Z-amalgamation.tar.gz --source vX.Y.Z.tar.gz

`gate.packaging` holds them to one version and one archive. CI builds each
from the checkout (`recipes`, `conda`, `zephyr`, `esp-idf`). What runs there:
the ESP-IDF component is compiled for an ESP32 and not run on one; Zephyr runs
its `native_sim` board; PlatformIO its `native` platform.

## Lessons made into checks

**Every bug found is recorded before it is fixed** (the maintainer,
2026-12-12). A fault found in code already on `dev` or released, by a
fuzzer, a review, a test or by chance, gets a GitHub issue labelled
`bug` first: the input that shows it, what happens, what should, and
the cause when known. The fix's PR says `Fixes #N` and adds the test
that fails without it. A fault found in a PR's own new code is fixed in
that PR, its review thread being the record. A fault in a library the
fuzzers compare against is reported upstream, once confirmed at the
library's current head and not already reported, and the `.known`
rule's reason links that report.

Since 2026-10-30 the way the work is done is improved with the code,
every round. After each verified commit:

1. **Look back.** What failed, what was redone, what cost time or
   resources - a check that passed when it should not have, a mistake
   made twice, a tool that fought back.
2. **Make it impossible, not remembered.** Prefer, in this order: a
   gate or a test that fails on it; a script that does the step right;
   a rule in `CONTRIBUTING.md` ("Things that have bitten") or here. A lesson
   that lives only in someone's head is lost when they move on.
3. **Apply the improvement to the improving.** When a lesson keeps
   recurring despite a rule, the rule is the wrong kind: promote it one
   step up the list above.
4. **Record it** in the same commit, so whoever works next - on any
   machine - starts from the improved process.

The first round:

| Found | Made into |
| ----- | --------- |
| heredocs lost backslashes, more than five times, and a NUL byte reached C source twice | the rule in `CONTRIBUTING.md`; then, promoted when the rule kept being broken, `gate.text`: a NUL byte or a carriage return in a tracked text file fails the build, naming the file and line. It also found `docs/API.md` and the symbol list written CRLF on Windows, now LF |
| the wrapper never compiled above C++98, unseen for years | `gate.headers` compiles it under every standard |
| a thread test hung the single-threaded preset | `CONTRIBUTING.md`; the test skips under `CF_SINGLE_THREADED` |
| the full `EXTRA` verify ran only at the end of a round, and found a clang error late | next: run `EXTRA=clang` with every unit that touches tests, not only at the end |
| C: filled from WSL traces, twice | one script per unit check; the cleanup noted below |
| a script that restaged formatted files also pulled the next unit's edits into the index | the verify scripts never restage; format before staging, and `gate.format` refuses what was not; a unit's version of a shared file is built into the index with `git hash-object` and `update-index` |
| `cmake -DSRC=. -P ...` run from PowerShell lost its value, and `gate.abi` wrote the symbol list to the root of the drive, twice | the gate refuses a `SRC` that is not the repository; `-D` scripts run from a POSIX shell |
| `cf_live`'s lock livelocked, and tcc builds had no atomics while claiming thread safety | a ticket lock; `cf_port.h` refuses a threaded build without atomics; `CONTRIBUTING.md`. and one step up, a per-test timeout in `verify` (`TEST_TIMEOUT`, 900 s), so the next hang fails in minutes, not hours |
| a full Windows verify stopped every test of MSVC's sanitize preset at a dialog for a missing DLL | `ConfigForgeAnalysis.cmake` copies AddressSanitizer's runtime beside each program; the note on the Windows verify below |

The round of 2026-11-05 (probation, Doctor on a pull request, the
fingerprint):

| Found | Made into |
| ----- | --------- |
| two mutations "survived" because the mutant did not compile (`-Werror` on a variable left unused) and the old binary ran | the habit below, made concrete: a mutation script stops with `NO BUILD` when the build fails, and the mutation uses a condition false at run time |
| a mutation survived because the test checked a value at the one point where the broken code happened to produce it too | check a value at a step where a wrong implementation would give a different one: after a sequence, not at its start |
| GCC's analyzer (`-fanalyzer`) found two things only in tier 1's analyze build, an hour into the round | build new C with `cmake --preset analyze` before staging it, not only the default preset |
| `docs/API.md` links each function to its line, so every C edit after regenerating it failed `gate.apiref` | regenerate the reference last, after the final edit to any header or source, then stage |
| clang-format 22 (Windows) and 18 (WSL) wrapped a call's arguments differently; `gate.format.c` failed on one system only | first a rule (write lines neither wraps); then, when `configforge.hpp` showed layouts no line satisfies both ways, promoted: one major version, 22, is the only one the gate or `format.cmake` uses (`ConfigForgeClangFormat.cmake`), pinned from PyPI by `setup.sh` and CI |
| a patch script in Python turned `"\n"` in C source into a line break | patch scripts use raw strings (`r"""..."""`) for C, and the build is the check |
| Rust's `Debug` for `Config` printed `cf_digest`, a hash of the secrets themselves, while its comment said it kept secrets out of logs | `cf_fingerprint`, and a test that `Debug` contains no digest |

The round of 2026-11-06 (each reader against its standard's suite):

| Found | Made into |
| ----- | --------- |
| readers were tested against cases written here, and JSON and TOML accepted what their standards forbid | `verify -DEXTRA=conformance`: each standard's own suite, values compared as well as verdicts, against floors that only rise (`tests/conformance/floor.txt`) |
| a new YAML parser passed the whole suite, then hung on 149 random bytes | a dependency is fuzzed before it is trusted; the reproducer is kept (`tests/conformance/data/`) and read under a timeout by test_yaml |
| a minimum version written only in documents does nothing: a program built against libfyaml 0.9.6 loads 0.8, which has the same soname | a version floor is enforced at every entry point from one value: the build, the run time (ask the loaded library), and the package file (`Requires.private`) |
| `dev_verify.sh` piped verify into `tail`, so its exit status was always `tail`'s | it writes the log to a file and exits with verify's status; read "all green", never a pipe's status |
| CI's clang-tidy job failed for four commits, on an assignment in an `if` that tier 1 does not lint, and nobody read the result | after a push, the CI run is read before the next unit starts (`gh run list`); a unit that adds C runs `EXTRA=tidy` with tier 1 |
| a defect found in a dependency | reproduced on its latest release and master, searched for in its tracker, then reported with the reproducer and the fix (libfyaml issues 101, known; 506, filed) |
| a `b != NULL ?` test in a new branch made MSVC's analyzer (C6011) read the rest of the function as dereferencing a NULL builder, and CI's Windows job failed after a green Linux tier 1 | a commit with C runs the Windows quick verify too before it is pushed; a guard returns early rather than testing inside an expression |
| a file written into the tree while the stage-and-verify script ran was staged half-formatted, twice | nothing is written into the tree from the staging to the end of the copy; new work goes to a scratch directory meanwhile |
| YAML went on by default, and incremental verify runs kept their CMake caches, which kept `CF_WITH_YAML=OFF`: tier 1 passed without building the new default, and a stack-use-after-scope in the alias replay (`yaml.c`) waited for a sanitised build made by hand | `verify.cmake` starts from nothing when the options, the presets or `cf_build_options.h` change |
| the header gate's new check expected `#pragma GCC warning` to fail a `-Werror` compile, which GCC does and clang does not; tier 1 ran it with GCC only, and CI's clang and macOS jobs failed | a gate that reads a compiler's output looks for the message, not the exit status; a change to a gate runs `EXTRA=clang` too |
| a new parser was developed against the suite's own event streams (`test.event`) with a scratch harness, apart from the library: 256 of 308 at the first run, 308 of 308 and 94 of 94 after nine fixes, in an hour | a reader is first held to the suite's events, where a difference names the construct, then to the values through the library |
| staging with `git add -A` took in an editor's local settings file, and the wording check passed it, since the file's words were clean | the wording check fails a tracked editor-settings path whatever it holds, and such directories are excluded locally (`.git/info/exclude`) |
| a request read one way ("modern C++ only") was built as a deprecation before it was confirmed; it meant "modern C++ as well" (D-71, replaced by D-72 before a release) | a change that takes something away from users is stated back in one line before it is built, and kept unreleased until it is answered |
| finished work was deleted from the Roadmap as it landed, so what was done could be seen only in the CHANGELOG, apart from what was not | every item keeps a mark (idea, chosen, under way, done, released) and the Roadmap opens with all of them in one table |
| the release's Windows job built Doctor from a list of targets; `doctor.gen`, added in 1.3.0, was not on it, its test did not run, and the release failed on its tag - the tag could not move, so 1.3.0 was never published | the job builds the whole tree, and the release workflow runs as a dry run - every artifact built and tested, nothing published - on each push to main that changes what it builds |

The round of 2026-11-16 (H-5, the first card carried out from the plan):

| Found | Made into |
| ----- | --------- |
| a card gave a helper a 1024-byte buffer, and the `minimal` preset's stack check (1024 bytes a frame) refused it an hour in, at the fourth preset of the full verify | a card that puts a buffer in a frame says the frame's size; a unit with a new local array runs `cmake --preset minimal` and its build before the full verify |
| the single file put `posix.c`'s feature-test macro after every header, and only CI's newest gcc, where an implicit declaration is an error, said so | `amalgamate.py` writes the macro before the first header; a function a file calls is declared by a header that file includes, checked by reading where no local compiler refuses it |
| the card named no answer for wasm32-wasi, which has no users and no `pwd.h` | a card that touches `lib/platform/` says what each platform does: POSIX, Windows, none and WASI |
| the CHANGELOG had no unreleased section and `gate.version` wanted one, so the card's commit had to open a version and change files the card did not list | a version is opened once a milestone ("Versions"); a card's "files" names the CHANGELOG section it writes under |
| the card's first rule refused a Kubernetes secret mounted under a pod's `fsGroup`, found by reading the finished diff against the mounts the card named | a rule about files others own is checked, before it is built, against each real layout the card claims to read: its owner, group and mode written out |
| two branches were worked at once in one checkout's copies, and the formatter's regenerated `docs/API.md` stayed behind in the copy | a second piece of work gets a worktree of its own (`git worktree add`); after the last verify the copy is compared with the checkout and what differs is brought back before the commit |
| `gate.format.c` failed in CI on a unit formatted with clang-format 18, the only one on that machine | CI's `format-patch` job keeps the difference: `gh run download <run> -n format-patch`, `git apply format.patch`, then the API reference regenerated; a machine without 22.1.8 costs one push, not a guess a line |
| `gate.amalgamation` failed under pcc alone, and verify printed only "FAILED" | verify runs ctest with `--output-on-failure`, so a job's log holds what the test said |
| the failure was pcc 1.2's preprocessor: re-reading a guarded header at some byte offsets it writes a stray character, so the gate passed or failed by where an edit moved a line | the amalgamation includes each system header once outside an `#if`; under pcc the gate puts a comment before the file and tries again, and a real error is reported from the first try. tcc and pcc are installed on the workstation's WSL, so `EXTRA=compilers` runs before a push |

The round of 2026-11-16 to 17 (H-2 to T-2, 1.6.0 released, 1.7.0
begun):

| Found | Made into |
| ----- | --------- |
| clang-tidy read a string literal continued over two lines, inside an array of lines, as a missing comma | no literal is continued over lines inside an initializer array; the generated checks are one line each |
| a `#define` continued with a backslash in generated code stopped pcc's preprocessor | each generated definition fits on one line, its messages and conditions short macros of their own |
| a gate script using `IN_LIST` failed only on alpine: `cmake -P` starts with every policy unset | every gate script begins with `cmake_minimum_required`, as `GateAbi.cmake` did |
| `gen.version`'s pattern wrote `\(`, which a quoted CMake argument reads as a plain `(` (`\\(` is the escape), and passed locally only because verify's copy has no commit id | the pattern escapes as `doctor.version`'s does; verify's copy without an id is a blind spot the Roadmap names |
| the `configforge` target is made before `configforge_setup_cppcheck()`, so the library's own sources never ran through cppcheck | both libraries now take the tests' cppcheck classes (`CF_CPPCHECK_LIBRARIES`, card N-9) and `gate.cppcheck` fails a library made without them; the style class's 58 findings are a later card |
| a branch rebased onto `main` could not be force-pushed | a rebased branch is pushed under a new name, `work/<card>-r`, and the old one deleted |

## Measured

What a build option costs or saves, measured rather than assumed, so a
default can be argued from a number.

| Option | Where | Effect |
| ------ | ----- | ------ |
| `CF_GC_SECTIONS` | minimal preset, GCC 13, x86-64, 2026-11-05 | `tier0` text 105,689 -> 70,655 bytes (-33%); `embedded` 106,839 -> 72,133 (-32%); 107 of 107 tests pass. On in the minimal preset |
| defining keys, hash and `qsort` | `bench/`, GCC 13 Release, 2026-11-06 | 10,000 definitions 1,148 -> 16 ms; 20,000: 3,960 -> 38 ms. Was a scan per definition and an insertion sort |
| Doctor key index | the same | `doctor diff` of two 10,000-key reports 1,740 -> 553 ms; 20,000: 6,778 -> 1,335 ms. What is left, about 60 us a key, is reading the report: linear, and left until something needs it faster |
| `cf_get_int`, a report | the same | 140 to 200 ns a read at 100 to 20,000 keys (a binary search); a report about 3 us a key. Nothing to do |
| `CF_GC_SECTIONS` + `CF_LTO` | the same | `tier0` 60,656 (-43%); `embedded` 56,373 (-47%), its bss 22,592 -> 4,128; tests pass; MSVC Release with both: 140 of 140. Off by default: the stack budget cannot measure inlined frames. Speed: the benchmark (Roadmap, plan item 3) is the place to measure it |
| a file's first buffer from the size `fseek`/`ftell` report, the chunked loop kept (D-76) | scratch harness, GCC 15 -O2, WSL, 2026-11-06, base64 files | 1.4 KB: 0.010 -> 0.005 ms, arena 4,096 -> 1,392; 138 KB: 1.03 -> 0.26 ms, 520,192 -> 138,336; 1.4 MB: 8.98 -> 2.65 ms, 4.19 -> 1.38 MB; 13.8 MB: 73.5 -> 27.9 ms, 33.6 -> 13.8 MB. A real pipe falls back to the chunks: 520,192, as before. Kept |
| the key space sized from the document: the lines that start like a key (not blank, not `# ; ! /`, not `[ ] { }`) counted, the array sized once (D-76) | `bench/` (`cf_bench files`), GCC 15 -O2, WSL, 2026-11-07, INI, median of 9 runs, three rounds, bytes asked of the allocator for one load | 1,000 keys (18 KB): 0.42 -> 0.36 ms (-14%), 331 -> 239 KB asked (-28%); 10,000 (200 KB): 4.6 -> 3.9 ms (-15%), 4.56 -> 2.37 MB (-48%); 100,000 (2.2 MB): 59 -> 54 ms (-9%), 39.5 -> 23.9 MB (-39%); 100,000 with 107-byte lines (10.7 MB): 81 -> 84 ms (+4%: the count of 10 MB costs what the growth saved), 56.2 -> 40.6 MB (-28%); 100 keys flat. Tried first and dropped: bytes / 32 (-14% memory on the 2.2 MB file, +12% on the 10.7 MB one) and every line counted (350 KB asked for a 200 KB file of one key, `test_bytes_are_transient`). A heap arena only, 2^20 candidates at most, a minified document gets the doubling as before. Kept, for the memory more than the time |
| the key space sized, on a reload, from the generation before (D-76) | the same (`cf_bench reload`), INI and 1-line JSON | 1,000 keys: 0.50 -> 0.48 ms, 1-line 0.57 -> 0.48 (-16%); 10,000: 5.05 -> 4.35 (-14%), 1-line 5.10 -> 4.35 (-15%); 100,000: 60.3 -> 55.5 (-8%), 1-line 58.4 -> 53.2 (-9%). Alone it does as well as with the line count (the count is skipped work once the size is known, and still runs). Kept: the only guess that is exact |
| the definitions' table and index sized once (D-76) | the same (`cf_bench define`), the table at 131,072 and the index at 524,288 from the start, an upper bound on what a hint could give | 1,000 definitions 1.3-1.5 -> 7.4-9.1 ms (a 4 MB zeroed index); 10,000: 18.4-19.8 -> 17.9-23.0 (flat); 100,000: 198-236 -> 180-212 (-9%, inside the run to run spread of 15%). The doubling and rehash are not where the time goes (copying a definition, checking it, the seal's `qsort` are). Not kept: nothing to hand the caller that pays |
| the emitter's output sized from the key space, one pass (D-76) | the same (`cf_bench emit`), INI | measuring call / writing call: 100 keys 0.034 / 0.040 ms; 1,000: 0.59 / 0.58; 10,000: 9.2 / 9.4; 100,000: 94 / 96. `cf_emit` writes into the caller's buffer and allocates nothing, so there is no internal output-sizing pass to drop: a caller that needs the exact size makes two separate calls, measure then write, and each costs about the same (the filter's definition look-up per entry and the encoder, not the sizing). A caller with the last size (a reload, a save) writes once into a buffer a fifth larger and the return value says when it was too small. Not kept: a predictor would walk the same entries with the same filter for little under a pass, and would be a new function on the C, C++ and Rust surfaces ([L-16a](plan/Done.md): no sizing pass to remove) |
| branch hints (`CF_LIKELY` / `CF_UNLIKELY`, already in `cf_port.h`, empty where the compiler has none) on the key space's push and `cf_key_valid`, and the flattener's scalar | the same (`cf_bench files`), hints on against off | 1,000 keys 0.345 -> 0.341 ms; 10,000: 3.92 -> 3.89; 100,000: 54.0 -> 53.3 (-0.3% to -1.3%, with 3% between runs of one binary). GCC already takes an early `return CF_FALSE` for the cold side. Not kept, and not added to the readers |
| sequential read advice (`posix_fadvise(..., POSIX_FADV_SEQUENTIAL)`) for a regular file of 1 MiB or more opened by `cf_platform_fopen` (D-76, L-16b) | Supplementary, not the card's canonical trial (WSL with `hyperfine`, not measured): GCC 13 Release, ext4 on a 4-core cloud VM, 2026-12-12; `configforge codec check` of a 256 MiB generated JSON file, its pages dropped (`POSIX_FADV_DONTNEED`) before each of 10 runs, two rounds interleaved; no `hyperfine` here, the same rule by a script | median 2.948 -> 3.020 s (+2.4%), slowest 3.510 -> 4.163 s. A cold read of the file is 0.10-0.14 s of the three seconds, so the advice cannot move the median 5% while parsing is the cost. Not kept; a disk slow enough to make the read the cost would be a different measurement |
| Native mixed 16 MiB typed lookup (D-155, L-15a) | [Performance](Performance.md#a-local-lookup-sample-l-15a) | All eleven supported rows matched 1,000/1,000 typed paths; no time recorded for the one TOML refusal. |
| (numbers of this kind now go to `docs/Performance.md`, with the machine, the compiler and the commit; the comparison with other libraries and its history are there too, D-111) | `docs/Performance.md` | see that page |
| `fdatasync` in place of `fsync` for a replace on Linux (F-6), removed | `cf_bench replace`, 1000 replaces of a 4 KiB file, GCC Release, a cloud VM's ext4, 2026-12-12, two sessions, 10 and 6 runs | fsync 0.307 / 0.309 / median 0.39 s, fdatasync 0.324 / 0.347 / median 0.38 s: within the noise, short of the card's 10%. The VM's disk is mounted `nobarrier`, so a flush costs little there; on a disk that honours flushes fdatasync saves no more, because the temporary is a new file whose size changes, and a size change makes fdatasync commit the metadata as fsync does. Removed; `F_FULLFSYNC` on macOS kept (correctness) |
| `FUZZ_COST_EMPTY` (`test_fuzz.c`, H-4): the arena an empty or one-byte input costs a reader | `cf_arena_used` in `feed_codec`, GCC 15 Debug, WSL, 2026-11-13, every format `fuzz_from_nothing` feeds | JSON, JSON5, INI, XML 3,072 bytes; `.properties` 3,152; YAML 3,080; TOML 5,376 (the largest). Rounded up to 8,192 and doubled: 16,384. The costliest input of the whole deterministic run was 9,480 bytes (YAML, 324 bytes of input) |
| branch hints (`CF_UNLIKELY`) on the readers' end-of-input, capacity and refusal branches (L-16c) | instructions of `bench/compare`'s 4 MiB documents under callgrind, Release, GCC 15 and Clang 21, x86-64, 2026-12-24; one build with the hints in `json.c`, `toml.c` and `yamlparse.c`, one with them in `utf8.c` | GCC: JSON 0.00 to -0.03%, TOML +0.01 to -0.86%, YAML +0.01 to -0.21%. Clang: JSON -0.01 to -3.05% (records -1.68, numbers -3.05), TOML +0.03 to -0.00%, YAML -0.00 to -0.29%. `utf8.c`: not one instruction with either. Left out: a fall of 2% with both compilers was asked for, and only Clang has it, for JSON |

## Counts

One row a month, added by the `counts` workflow's pull request on the
2nd (M-31: `scripts/release/counts.py`). Downloads are the running count over assets still present when the row
is collected, not a calendar-month total. Deleted assets and collection
time can affect differences between rows. Views and clones need a token that may administer
the repository; the workflow's token may not, so they read "not
collected" unless the script is run by hand with `--traffic` and such a
token. GitHub keeps 14 days of traffic: a partial count labels how many
dates were returned; no dates means "not collected" rather than zero.
Issues are those created and those closed in the month, pull requests
left out. An incomplete issue search prevents writing a row.

| month | downloads to date | views | clones | issues opened | issues closed |
| ----- | ----------------- | ----- | ------ | ------------- | ------------- |

## Where the tokens go

Measured 2026-11-23 from this project's session transcripts (the five
largest sessions and their 45 subagents; characters / 4 ≈ tokens):

| Session | Turns | Context re-read (cache) | Tool results | Output |
| ------- | ----- | ----------------------- | ------------ | ------ |
| organiser, longest | 3,630 | 1,827 M | 1.2 M | 2.9 M |
| organiser, second | 2,206 | 1,137 M | 0.67 M | 1.9 M |
| organiser / its 19 subagents | 552 / 1,538 | 203 M / 341 M | 0.14 / 0.83 M | 0.3 / 1.1 M |
| organiser / its 26 subagents | 580 / 2,848 | 235 M / 610 M | 0.09 / 1.17 M | 0.3 / 1.7 M |

What it says:
* The bill is turns times the context carried. An organiser that runs
  thousands of turns at ~500k tokens of context reads that context back
  each turn; tool results themselves are a thousandth of it. Fewer
  turns and a shorter context are the levers, then the size of reads.
* Workers spend ~18 calls and ~18k tokens on orientation before their
  first edit, and the median worker ran 76 turns (the longest 383).
* The planning documents are read again by nearly every worker:
  `A-architecture.md` by 20 workers (873k characters), `Plan.md` by 32,
  `Decisions.md` by 27, `Roadmap.md` by 25, often in 28k-character
  chunks.
* Shell commands used as a file viewer (`cat`, `sed -n`) were a third
  of what workers read; reading a file again after editing it, 135
  times in one session; one file read 15 or 16 times in one transcript.

The rules that follow from it are in CLAUDE.md, "Habits" (Tokens).
`docs/Codemap.md` lists line ranges for source definitions and planning
headings, so a worker can find a range before opening a file.
`gate.codemap` checks those ranges. Find decisions with
`cat docs/decisions/D-<n>.md`.
`python scripts/work/brief.py <card>` prints the worker instructions,
the card and its cited excerpts, including decision sections.

Sources: the Claude Code costs page (long sessions re-read their
history every request; clear or compact between tasks; delegate);
the prompt-caching documentation (a cached read is cheap per token but
paid on every turn); aider's repository map (a symbol map in a small
token budget).

## Working habits that paid

* **Negative proofs on MSVC** must disable a check with a condition
  false at run time (`x == -77777 && ...`), never a constant: `/WX`
  turns C4127 into a build failure, the old binary stays, and the test
  "passes". Treat any build error as "proof not run".
* **Undo a mutation by writing the file, or touch it after a copy**:
  `Copy-Item` and `cp -p` keep the saved file's older time, the build
  takes the mutant's objects as current, and the restored code "fails".
* **A new build type or toolchain is worth one real run**: `-O3` Alpine,
  MSVC Release and FreeBSD clang each found a bug no preset could.
* **A native Clang pass is not clang-tidy.** CI runs both. A broad native
  addition also needs `EXTRA=tidy` and `EXTRA=compilers`, not only the
  tier-1 compiler run. The list unit passed Clang but missed a
  multilevel-pointer byte copy in tidy and a PCC preprocessing defect.
  PCC 1.2 moved a `?` near its input-buffer boundary to the start of an
  included header; `pcc -E` proved the corruption, and an equivalent
  `if` in response-file argument growth avoids it. Inspect preprocessed
  output before treating a reported header line as the faulty source.
* **A guess is tried on the worst document, not the typical one.** Bytes
  divided by a typical line looked right on one file and was off by a
  factor of 5 on the next; every line counted reserved more than the
  file held for a file of comments. `cf_bench` writes both kinds, and a
  guess that wastes memory fails a test (`test_bytes_are_transient`)
  before it is measured at all. On a shared machine the median of a run
  moves 30%; read the minimum and the bytes asked of the allocator.
* **Batch the checks of a unit into one script per shell call** - fewer
  calls, and on Windows each `wsl` call costs disk (below).
* **A feature that lands gets its line in `docs/Features.md`**, marked with
  its version, in the commit that marks its Roadmap item.
* **Write source through a file, not a heredoc**: heredocs lost
  backslashes again and again here (`'\0'`, `"\n"`, a line
  continuation). Check the result byte for byte.
* **`work.py verify` does not run the format gates; CI does, in every
  job.** Before a push: `python scripts/work/work.py format`, then
  `cmake -P scripts/generate/apiref.cmake` last (docs/API.md cites source
  line numbers, so any change to a C file can make `gate.apiref` fail).
  Regenerate API.md on Linux, as CI does. When CI still names
  gate.format.c, its `format-patch` artifact applies with `git apply`.
* **include-what-you-use stops at the first file it refuses**, so CI
  shows one finding per push. Run it locally over the whole library at
  once (`-DCMAKE_C_INCLUDE_WHAT_YOU_USE=...` as ci.yml's `iwyu` job,
  `cmake --build ... -- -k`) and fix them together.
* **Watch CI with `gh run watch --interval 60`**: several agents with the
  default 3 s interval spent the API's 5000 requests an hour (2026-11-22),
  and every `gh` call failed until the hour turned.
* **A card cut from another card's branch is landed by tree, not by
  `git merge --squash`**: the squash re-applies the earlier card and
  conflicts (a4ea9e1 reached main with merge markers in two documents;
  bc7d29c made it whole). On main: `git checkout <branch> -- .`, check
  `git diff --quiet <branch> -- . ':!docs/Plan.md'`, commit. Never pipe a
  landing step into another command: `set -e` does not see it fail.
* **Codex as a second worker** (when it is installed; `scripts/work/codex-card.sh` runs one card through it and back: Codex, format, the line-citing files and the style gates on Linux, commit, push, CI, one summary): `codex exec -s
  workspace-write -C <worktree> -o <report.md> - < prompt` carries a
  card that is decided in full. Its sandbox builds and tests with CMake
  and MSVC (build directories under the system temporary directory, not
  D:), but cannot write the git index, start Python, reach WSL or the
  network: it leaves the card uncommitted and the organiser commits,
  formats, regenerates API.md and pushes. Its limits are in the newest
  `~/.codex/sessions/**/rollout-*.jsonl` (`"rate_limits"`, 5-hour and
  weekly). Ask it to begin its report with `STATUS: DONE` or `STATUS:
  STOPPED`; a stopped card is answered in the card itself, under
  "Organiser's answers", and the run started again on the same tree.
  Its model and effort follow CLAUDE.md's hierarchy (`-m <model>`, `-c
  model_reasoning_effort=low|medium|high`): `codex exec --help` and its
  config list the models of the day; the smaller for a decided card, the
  larger for a large or subtle one. Trust
  its report only as far as the builds and CI confirm it: it can stop
  early and say little about why, so the report's STATUS line, its
  "see it fail" lines and a build of its tree are what count.
* **Pace the two budgets against each other** (the owner, 2026-11-22):
  many subagents started at once spend a fresh 5-hour window in
  minutes. As the Claude window fills, start fewer Claude subagents (one
  at most past half of it, none past ~70%) and give the cards to Codex;
  keep the last ~10% of Claude's window for committing and pushing,
  which Codex's sandbox cannot do. When one side runs out, the other
  goes on: Codex's chain runs alone, and Claude commits what it left.
* **Copilot CLI on the free plan answers nothing** (2026-11-24): the
  installed `copilot` 0.0.362 lists only premium models, and each
  (`claude-haiku-4.5`, `gpt-5.1-codex-mini`, `gemini-3-pro-preview`, the
  default) returns `model_not_supported`. A newer CLI may offer the free
  models; until one does, it is not a worker. Gemini CLI is not
  installed. When either works, give it read-only cold reads of cards
  (`--deny-tool write --deny-tool shell`), never a card to carry.
* **One Codex job at a time, its limits read first.** On 2026-11-26
  three card-writing runs in parallel at its larger model and high
  effort spent its whole weekly allowance in one afternoon; it was
  closed until 2026-11-29 09:47 and Claude carried everything. Before
  each run read its `rate_limits` (above); run one job, the next only
  when it has reported.
* **Codex's window can end the night early.** On 2026-11-23 it reached
  100% at 03:20 after one hour, and its next window opened at 08:02,
  after the machine's stop: give it the cards that matter first in a
  fresh window, have it report each finished item in `outbox.md` as it
  finishes (not at the end of the run), and keep its half-done card
  where Claude can pick it up (the A-13 hand-over: its uncommitted diff
  applied as a patch on the card's base in a new worktree).
* **cmake-format empties a file that says `# cmake-format: off` and
  never `on`**: a matrix test fixture was cut to its first line
  (2026-11-23, A-12, `matrix.tables` red in every job). A CMake file
  whose lines are data (a profile, a fixture another script parses) is
  fenced with both lines, `off` first and `on` last.
* **Profile the path the card is about.** `cf_bench docs` and
  `profile.py` time the codec's events into a sink, which never touches
  the arena or the key space; P-4's allocation questions needed a
  driver through `cf_builder_document` and `cf_config_free`. Its answer
  was not the allocator (under 1%) but the byte-at-a-time wipe (up to
  86% of a small document's load; 47f6aa0 on `work/P-4`).
* **The bench gate pays for itself**: it caught A-10's JSON strings
  78% dearer (a helper no longer inlined, memcpy per byte) before the
  card landed; callgrind_annotate on the two builds named the function.
* **A fuzzer's round-trip finding is checked in both directions**: the
  chain fuzzer's "written one digit short" near DBL_MIN was the reader's
  double rounding (80db71d); the writer was right.

### CI in two tiers (L-22)

Every push used to run about 40 jobs, and the squash onto `main` ran them
again on the same tree. Now a first job, `changes`, reads what the push
added (`git diff` from the push's `before`; the first push of a branch,
from `origin/main`; a pull request, from its base) and each other job
has an `if:` on its output:

* **gates**: `gates` alone, always (it runs `work.*` and `gate.*`), so a
  change to `scripts/` or `tests/work/` costs one job. `gate.matrix` requires a
  named CI job, date and commit for each QEMU target record.
* **core**: the six required checks (`gates`, `matrix` on three systems,
  `sanitize`, `clang`) with `portable`, `minimal`, `lint` and
  `format-patch`, when a path under `lib/ tools/ bindings/ cmake/
  examples/ tests/` (not `tests/work/`), a build file, `packaging/`
  or `.github/` changed.
* **full**: every other job. Only by hand (`gh workflow run ci --ref
  work/<id> -f tier=full`, which `work.py land` does and waits for
  before it squashes; a green full run of the same commit is not run
  again) and on the nightly, when `main` moved since the last green
  nightly (`head_sha` compared).

A push to `main` whose subject is `ID-n: ...` or `Plan: ... done (...)`
(what `land` makes) runs nothing: its tree was tested whole on the
branch. A skipped job counts as passed, so the required checks stay
reporting; the workflow's `paths:` is not used for this, because a
required check that never starts waits for ever.

### Mutation testing in three tiers (L-11, L-11b)

Mull's mutants of `lib/*/src` are run where each can be afforded; none of
the three is a gate on a merge or a release.

* **A pull request's diff** (minutes): a change under `lib/*/src` runs
  the `diff` job of `mutation`. `scripts/check/mutation.py diff` builds
  with Mull's incremental mode (`gitDiffRef` the merge base with the
  base branch) and prints, into the job's summary, the score of the
  mutants on the changed lines and each survivor.
* **The weekly shards** (hours): `mutation`, eight shards of every unit
  test but seven, held to the floors in `.mutation-floors.txt`. Each test
  has 60 minutes under Mull (the maintainer, 2026-12-12): one still
  running then is stopped with its mutants, left out of the score and
  named in the report ("Stopped at the 60-minute limit"). It is not a
  failure; whoever reads the run moves a test named there week after
  week into `SKIPPED` and `mutation-long.txt`.
* **The long pieces** (as long as they take): the eight unit tests
  `SKIPPED` in `mutation.py` are too long for a shard. `mutation-long`
  (Saturdays) runs them in the 193 pieces of
  `scripts/check/mutation-long.txt`, one test against the mutants of
  one component (`<test> <component>`, or `<test> <component> <file>`),
  at most eight at a time, each inside one job (358 minutes, the step
  330). The report is by component and not held to a floor; the
  summary lists the pieces that did not finish (no `finished` line in
  their `piece.txt`, or no artifact). Nothing waits for the run.

**A piece that did not finish** is replaced, by whoever reads the run,
with one line per file of its component (`find lib/<component>/src
-name '*.c' | sort`, the path below `src/`), in one commit with a line
under card L-11b's notes; a one-file piece that still does not finish
goes to the maintainer, not split further. `python3
scripts/check/mutation.py pieces` prints the piece numbers.

**What a finding means**: a survivor is a test that does not catch a
wrong line, not a fault in the library; the card that raises the floors
reads them. A test that fails unmutated, a crash of the library under a
test or a sanitizer report is a fault: it gets a card under K at once
and its fix lands as a patch release (an rc first only as under
"Release candidates"), the run linked from the card.

## The tools that check the code

Every kind of tool that finds a fault the others miss. The rule: a tool joins
when it is free and finds what nothing else here finds; it never replaces one
that works (formatting churn is the cost of a swap, not of an addition). Where
a tool runs: CI (`.github/workflows`) or verify (`scripts/verify.cmake`, a
preset or an `EXTRA` step).

| Group | What it finds | Today | Also |
| ----- | ------------- | ----- | ----- |
| 1. Formatting | layout that differs from the rule | clang-format 22.1.8 (CI, verify, `scripts/work/format.sh`), cmake-format (verify) | - |
| 2. Linters, per language | mistakes a language's own checker knows | C: cppcheck, clang-tidy (CI, verify); Rust: clippy (CI); CMake: cmake-lint (verify); shell: shellcheck, Python: ruff, workflows: actionlint (verify, CI `lint`; L-1) | - |
| 3. Static analysis, path-sensitive | a fault on one path through the code | clang-tidy's `clang-analyzer-*`, GCC `-fanalyzer` (analyze preset), MSVC `/analyze` (CI), CodeQL (CI), Infer (`EXTRA=infer`, CI `infer`; L-3) | - |
| 4. Static analysis, sound | the proof that a class of fault cannot happen | CBMC (verify `EXTRA`) | Frama-C EVA on `port`, the integer half of `numeric` and `base` (`EXTRA=eva`, CI `eva`; L-3b, 4c3ce8c); IKOS was weighed and not chosen |
| 5. Rules and standards | a rule a safety standard writes | semgrep for the project's own rules (`gate.semgrep`, `.semgrep/`; verify, CI `lint`; L-3) | cppcheck's MISRA addon (`gate.misra`), CERT and CWE tables |
| 6. Compilers | what one compiler accepts and another refuses | GCC, clang, MSVC, tcc, pcc, musl, FreeBSD clang (CI `compilers`, matrix) | - |
| 7. Run-time checks | memory and thread faults while tests run | ASan, LSan and UBSan's default checks (sanitize preset, GCC and MSVC), TSan (CI), Valgrind (verify `EXTRA`; CI `valgrind`), MemorySanitizer (the `msan` preset, `EXTRA=msan`, CI `msan`), clang's extra UBSan groups (the `ubsan-strict` preset, `EXTRA=ubsan-strict`, CI `ubsan-strict`), fatal and wider sanitizer options in the test presets (L-2) | - |
| 8. Fuzzing | input no test thought of | libFuzzer (CI), ClusterFuzzLite (cflite), AFL++ on the same targets (`EXTRA=afl`, CI `afl`; L-2) | OSS-Fuzz (project files in `oss-fuzz/`; the application is [M-19-m](plan/M-maintainer.md#m-19-m)) |
| 9. Coverage and mutation | tests that run code without checking it | gcov (CI `coverage`) | mutation testing with Mull (`EXTRA=mutation`, workflow `mutation`; L-11) |
| 10. Interface | a release that breaks callers, a header that includes what it does not use | abidiff (verify `EXTRA`); include-what-you-use on `lib/*/src` (CI `iwyu`; L-4) | - |
| 11. Supply chain and security | a leaked secret, a weak dependency, an untraceable build | Dependabot, an SBOM with the release, reproducible-build check (CI), REUSE (verify), gitleaks (CI `secrets`), osv-scanner (CI `osv`), OpenSSF Scorecard (`scorecard.yml`, weekly; the badge in the README) (L-2) | - |
| 12. Documentation | a dead link, a misspelling | mkdocs build (CI `docs`); codespell (verify, CI `lint`; L-1); lychee: the links inside the repository (`gate.links`, verify, CI `lint`) and, weekly, those to other sites (`docs.yml` job `links`; L-4) | - |
| 13. Profiling and measurement | where the time and the memory go, so that a speed-up starts from data | `cf_bench` (P-1, CI `bench` runs it); `scripts/work/profile.py` (L-5): perf, callgrind, cachegrind, heaptrack or massif, GCC's vectorization notes on Linux, Visual Studio's collector and xperf on Windows, each where it is present | Intel VTune and AMD uProf (free, vendor-bound) where the maintainer has them |

Wished for, paid (open-source projects may get them free; to be asked for
only by the maintainer): Coverity Scan, PVS-Studio, Polyspace, LDRA,
Parasoft C/C++test - each with a MISRA checker of its own, which would be a
second opinion beside cppcheck's.

## The machines

### The maintainer's Windows workstation

* **C: fills.** WSLg writes traces to
  `%TEMP%\DiagOutputDir\RdClientAutoTrace\*.etl` - 2 GB in a day under
  load, and C: filled twice mid-write. Only the machine's user can delete them
  (they are outside the repository and not the build's). WSL's own `ext4.vhdx` on C: only
  grows; compacting it needs an administrator (`fstrim -av`, `wsl --shutdown`,
  diskpart `compact vdisk`).
* **Build on D:.** The WSL distribution `configforge-dev` lives at
  `D:\cf-wsl` (`scripts/buildenv/wsl-distro.ps1`), root, with every
  tool `setup.sh` lists, Rust among them (`dev-setup.ps1` makes or
  updates it). Linux verify:
  `wsl -d configforge-dev -- cmake -DSOURCE=index -DJOBS=4 -DWORK=/root/cfv -P scripts/verify.cmake`
  run from the checkout under `/mnt/c/...`; `CARGO_TARGET_DIR=/root/rt`.
  The staged copy carries the base Git commit ID, which `gen.version.id`
  checks; the pending index changes themselves have not been committed.
  With `$` variables in the command use `wsl -d configforge-dev -e bash -lc '...'`:
  `wsl --` hands the line to a shell that expands them first, to nothing.
* **Windows verify** with temporary files on D::
  `$env:TEMP=$env:TMP='D:\cf-tmp'`, `-DWORK=D:/cf-work -DMODE=quick`.
* **MSVC's sanitize preset** links AddressSanitizer's runtime DLL, which
  sits beside `cl.exe` and on no PATH. A program started without it
  does not fail: Windows opens a dialog per test and waits for OK.
  `cmake/ConfigForgeAnalysis.cmake` copies the DLL beside every
  program, so a full Windows verify runs unattended; the quick run is
  still the per-commit one.
* **The Linux and Windows verifies can run at once** since D-50 (each
  writes its tree from a private copy of the index); before that, the
  second failed on `index.lock`.
* The old `Ubuntu` distribution holds a `~/vcpkg` checkout that is not this project's: never
  write there, never build there.
* The old `Ubuntu` distribution's disk is the large one on C: (over
  300 GB of virtual size). Moving it to D:
  (`wsl --manage Ubuntu --move D:\wsl\Ubuntu`, WSL 2.3 or later) frees
  C: without losing anything in it.
* The loop's checks run from `scripts/work/` (see `scripts/README.md`),
  the same on every machine; `D:\cf-work` holds their copies and builds.

### The profiling VM

A VMware Ubuntu guest on the workstation (the maintainer, 2026-11-22),
for perf, heaptrack, massif and callgrind where WSL has no access to the
CPU's counters: `ssh cfvm` (`~/.ssh/config`: developer@192.168.238.128,
key `~/.ssh/id_ed25519_cfvm`; never a password). 4 cores, 3 GB: copy the
tree in with `git archive | ssh cfvm tar -x -C <dir>`, build there, and
bring back only the numbers. Measure on Windows first (MSVC, cf_bench,
the library's allocator hook), then here.

QEMU may serve as well where it does the job (the maintainer,
2026-11-27): `qemu-user` in configforge-dev for other architectures
(s390x, i386, armv7, arm64: byte order, word size, instruction counts
under callgrind) and a `qemu-system` guest where a whole machine is
needed and the VMware guest is not at hand. Hardware counters (cycles,
cache misses) need real hardware or the VMware guest: under QEMU they
are not the CPU's, so a number from QEMU says which architecture, never
how fast.

### Another machine

Nothing above is needed to continue. Clone, then run
`scripts/buildenv/dev-setup.sh` (Linux, macOS) or `dev-setup.ps1 -WslDir
<a drive with room>` (Windows): it installs every tool the build, the
gates and the `EXTRA` steps use, the Rust toolchain included
(`-DCF_RUST=ON` turns its checks on), and `--check` says what is there.
Then follow `CONTRIBUTING.md`.

Where the work stands is on `origin`, never on a machine: `main` holds
every finished unit; a unit under way is its branch, `work/<card id>`,
pushed, with a `HANDOFF.md` at its root when it was left between two
steps; planning under way is a branch `plan/<name>`. So, on any
machine: `git fetch --prune`, `git branch -r`, then `docs/Plan.md`,
"The loop", from its first step - it says what to do with a
`HANDOFF.md` and which card is next. Before leaving a machine: commit,
push the branch, and leave nothing that matters in a scratch directory
or a second worktree.
