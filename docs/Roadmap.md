# Roadmap

The state of the work, kept true in the same commit as the work - so that
whoever picks this up next, on whichever machine, knows what is next,
what is known to be wrong, and what has been thought of and not built.

Each item says **why** it matters and **what done looks like**, and
carries a mark for how far it has come. "At a glance" is the whole list
in one table; the sections after it are the detail.

The Roadmap says what is wanted and why; the order of the work and its
cards are in `docs/Plan.md` (its index is generated) and
`docs/plan/Layout.md` (stage 0, then each module). A card that lands
marks its Roadmap item here.

## Status

### Marks

Every item carries one mark, which moves one way as the work does:

| Mark | Stage | Means |
| :--: | ----- | ----- |
| ⬜ | idea | thought of; not chosen yet |
| 🟦 | chosen | accepted as work, or decided (a D-number), nothing built |
| 🟨 | under way | partly in the tree; the item says what is left |
| 🟩 | done | on `main`, verified at tier 1, CI green |
| ✅ | released | in a published version (the CHANGELOG names it) |

An item marked 🟩 stays here until a release has it. A released item is ✅:
the CHANGELOG names it, and [Features](Features.md) says what a user can do
with it, if it is something a user sees.

### At a glance

| Mark | Item | Where |
| :--: | ---- | ----- |
| ✅ | Ubuntu 26.04 for CI and the development machine | D-65, 1.2.0 |
| ✅ | 1.2.0 released | CHANGELOG |
| 🟩 | JSON5 and JSONC | D-66 |
| 🟩 | `doctor check --schema`, `doctor gen --schema` | D-67 |
| 🟩 | A format of one's own, on the builder | D-68 |
| 🟩 | The built-in YAML reader, on by default | D-69 |
| 🟩 | TOML 1.1.0 | Formats.md |
| 🟩 | Sizing: transient file bytes done; stream and dynamic modes for 2.0 | D-61 |
| 🟩 | Every C++ standard from C++98, cumulatively | D-72 |
| 🟩 | The Rust crate built by cargo and the `cc` crate | D-70 |
| 🟩 | `cf_diff_json`, the settle interval, limits in the report | CHANGELOG 1.3.0 |
| 🟩 | Signed release artifacts (attestations) | release.yml |
| 🟩 | Python examples; a table of format versions | examples/python, Formats.md |
| 🟩 | The format from the name, then the content, by several strategies | D-73 |
| 🟩 | One `define`, the type given or inferred: C, C11, C++, Python, Rust | D-74 |
| 🟨 | 1.3.1 released (1.3.0 tagged, not published) | CHANGELOG |
| 🟩 | Doctor checks a report's fingerprint against its contents (CFD019) | plan item 9 |
| 🟩 | Continuous fuzzing in CI (ClusterFuzzLite): every pull request and a daily batch on main, green with no finding open (read 2026-11-27) | `.clusterfuzzlite/`, cflite.yml |
| 🟩 | INI compared with `configparser` (36 of 36; `.properties` needs a JVM, left to its tests) | plan item 9 |
| 🟩 | Native OS sources: systemd's credentials (D-80) and macOS's user defaults (D-87), in C, C++, Rust and Python | plan item 9 |
| 🟩 | Go and .NET bindings, when asked: `bindings/go`, `bindings/dotnet`, their examples and CI jobs | plan item 9 |
| 🟩 | Binary configuration: a layout-driven TLV codec, BER-TLV, CBOR | D-91, D-93 |
| 🟩 | Every operation on a file's data, written back in its format | F-3a to F-3j |
| 🟩 | Converting between formats | D-94 |
| 🟩 | Code for each binding from a contract | D-95, D-96 |
| 🟩 | 2.0: what the sizing modes break, once | plan item 10 |
| 🟩 | Sizes and work predicted, then checked: the file buffer and the key space kept, three more measured and left | D-76, plan of the evening |
| 🟩 | A UTF-8 byte order mark read past by every text reader (`cf_blob_skip_bom`) | 1.5.0 |
| 🟩 | Checks at compile time where they can be, at run time always: Rust, C++, C11 and `doctor gen`'s output | D-75 |
| 🟩 | GitHub used for all it offers that fits | plan of the evening |
| 🟩 | A security pass: secrets in reasons, renames and Doctor's diff; bounds on references and YAML aliases; directories read whole or refused | 1.5.0 |
| 🟩 | One refusal model: a place and a reason on every refusal | A-10, D-107 |
| 🟩 | Build profiles, the C version per file, and the feature matrix made from the build | A-11, A-12, D-105, D-106 |
| 🟩 | A page of the project's limits; every pair of formats and what each can hold | A-13, W5-V2, D-109 |
| 🟩 | The other libraries measured beside ours; allocation measured | P-1b, P-4 |
| 🟩 | Static analysis, run-time tools and supply-chain checks in CI; cppcheck on both libraries | L-2, L-3, N-9, N-10 |
| 🟩 | EVA over `numeric`'s float half (bignum limbs, `cf_gen_digits`, `cf_f64_to_text`, `cf_text_to_f64`, `cf_f64_from_*bits`): a harness and precision work of its own, after L-3b | L-3b |
| 🟩 | The Linux musl release archive built twice, the bytes compared | N-2 |
| 🟩 | A reload names the keys it changed; `cf_usage` writes `--help` | N-7, N-6 |
| 🟩 | `configforge diff` by value: flat, nested and scalar-array; the Git difftool for JSON | N-1, N-5, N-8, N-3 |
| 🟩 | The 1.8.0 group's integration findings | I-1 |

### Left from the security pass

Nothing. The last of it went on 2026-11-12: the readers' name tables
are seeded a decode (D-81), and Dependabot's pull request 5 was merged
against the pin.

The marker-secret gate, the first of the ideas "From the security pass
of 2026-11-11", is built for the library's outputs; Doctor's formats
are its second half, below. Wave 3's Linux source is built; what is
left of wave 3 is under "Every item to done".

What the pass taught about the machines: a change is pushed as a branch
and its CI read before `main` moves, since CI has clang-format 22,
clang-tidy 21 and MSVC's analyzer where a machine may have none of
them; and CI's jobs name `ubuntu-26.04`, as `ubuntu-latest` is 24.04,
whose libfyaml (0.8) is under the floor and whose clang-tidy (18) is
not the one the code is held to.

### What can run at once

The open items grouped by the files they change: items in different
groups can be worked on side by side, each in its own branch, and
merged in any order; items in one group go one after another.

| Group | Items | Changes | Size |
| ----- | ----- | ------- | ---- |
| A | D-73, the format from the name and the content; `cf_builder_document` | `lib/serialize/src/codec.c`, `lib/config/src/bridge/file.c`, a new source, `cf_serialize.h` | large |
| C | D-76's rest: the key space and the index sized from the bytes or the last generation; the emitter's output sized in dump mode | `lib/config/src/core/keyspace.c`, `lib/config/src/core/define.c`, `lib/config/src/bridge/emit.c`, `bench/` | medium |
| D | Doctor checks a report's fingerprint against its contents | `tools/doctor/` | small |
| E | INI compared value by value with Python's `configparser` (`.properties` against Java's `Properties`, as `scripts/check/PropsDump.java` reads it) | `scripts/check/conformance.py`, `tests/conformance/` | small |
| F | Native OS sources | `lib/platform/src/`, a source each | large, and each system tested on itself |

Only A and B touch one file in common (a declaration each in
`configforge.h`), which merges by hand in a minute. Not in any group:
the release (it waits on a tag), 2.0 (it comes after all of these), and
the later ideas - TLV and CBOR, every operation on a file's data,
conversion, code for each binding - which wait until these are done. D
and E are the next pair, as they are small and share nothing.

### Every item to done (2026-11-07): the order, in waves

Every open item above, in waves; the items of one wave share no files
and run side by side, each in a branch of its own, written against a
specification and its tests; the wave is reviewed, merged one branch at
a time, verified (tier 1, the extra steps the change touches, Windows
quick) and pushed before the next starts. A unit is merged whole or not
at all, so wherever the work stops nothing is left half-done: a unit cut
short keeps its branch, unmerged, and says so here.

1. 🟩 **Wave 1**: D, Doctor's fingerprint check (CFD019); E, INI
   against `configparser` (36 of 36, 12 differences by design listed);
   ClusterFuzzLite; Rust's `const` keys (D-75).
2. 🟩 **Wave 2**: A, D-73 and `cf_builder_document`; C, D-76's rest,
   each prediction measured and kept only where it pays. **1.4.0** (ready; its tag is left).
3. 🟩 **Wave 3**: B, D-75: done (a `constexpr` Key's name, range
   and default are checked by the compiler from C++11, C11's
   `_Static_assert` in the define macros and the code `doctor gen`
   writes); F,
   the native sources: systemd's credentials (`$CREDENTIALS_DIRECTORY`)
   are done, `cf_builder_credentials` (D-80), tested on Linux and
   Windows, in C, C++, Rust and Python; the user defaults (`CFPreferences`) on macOS
   are done too, `cf_builder_preferences` (D-87), read on macOS in CI and
   offered in every language - Windows has its registry source already.
4. 🟩 **Wave 4**: CBOR (D-91) and TLV by a layout, BER-TLV included
   (D-92, D-93). **1.5.0.**
5. 🟩 **Wave 5**: converting between formats (`configforge codec convert`,
   D-94); code for each binding from a contract (`configforge gen --lang
   c|cpp|rust|python`, D-95) and a contract drafted from a sample
   (`configforge gen schema --from`, D-96).
6. 🟩 **Wave 6**: every operation on a file's data through its codec -
   read, add, change, remove, written back in its own format, keeping
   the layout where the format can: the editors (F-3b to F-3h),
   `configforge codec get`, `set`, `unset` and `uncomment` (F-3i) and
   `cf_docedit.h` (F-3j). **2.4.0.**
7. 🟩 **Wave 7**: Go (cgo) and .NET (P/Invoke) bindings, each with its
   tests, an example (`examples/go`, `examples/dotnet`) and a CI job on
   three systems (D-171, D-172). **2.6.0.**
8. 🟩 **Wave 8, 2.0**: the dynamic sizing modes and the breaks of 2.0, once (docs/Migrating-2.0.md); the stream reader moved to 2.4.0, additive
   (D-61), and what else waits for a major version (the image header's
   layout), together, once. **2.0.0.**

Which version each item makes is in `docs/Maintaining.md`, "Versions";
the numbers above are those of the table there.

### More formats, and what a format is (asked 2026-11-13; not yet cards)

After wave 4's CBOR and TLV. To be written as cards in
the plan, the library's own code first:

* 🟩 **Formats a configuration is really kept in**: Apple property
  lists (binary and XML) done (X-7, X-8, D-143), HCL (X-9, D-144), HOCON (X-10, D-145) and KDL (X-11, D-146) done.
* 🟩 **Fast, and without copying where it can be.** The benchmark measures
  every codec (X-15, X-16), and a
  reader hands the sink text where it lies in the document when the format
  stores it whole (X-17). Kept where measured, as
  D-76 was (D-149).
* 🟩 **Whole or as a stream, in every format that can.** One interface
  for reading in pieces, `cf_codec_decode_stream`, and `CF_STREAM` for a
  file source (D-173, D-174); every reader of the library's own but XML's.

Rules for these: a format may start on a dependency where one is truly
needed and lose it later; one that cannot be written in C89 may leave
C89, noted where it does - every format is an option of the build. The
reference libraries are used in tests: one document, written in each
format by that format's own library, must read to the same keys.

The serialization layer becomes a library of its own in two steps
(revised 2026-11-14; until then it was to be split last of all):

1. 🟩 **Before the first new format: a library target in this
   repository** (cards S-3, S-4, S-5): the target, its symbol list, its
   install, pkg-config file and Conan component (D-90). `src/serialize` is the largest part of the code (about
   9,900 lines of 29,000 on 2026-11-14) and has value without the rest:
   a C89 reader of YAML 1.2 that passes all of yaml-test-suite, JSON5,
   TOML, CBOR, TLV, with no dependency. `gate.layering` already holds it
   apart from the core. It gets its own CMake target and installed
   headers, its own symbol list in `gate.abi`, and its own version
   macros; `libconfigforge` keeps carrying it inside (linked
   statically), so no 1.x program loses a symbol. Every format added
   after this lands in that library and its promise, not ConfigForge's.
   With "What the 1.x promise covers, made smaller", which asks the same
   question: which functions stay public. Done when a consumer test
   builds a program against the serialization library alone, and one
   against ConfigForge alone, and `gate.abi` holds both lists.
2. **A repository of its own** once that library has users of its own,
   or at 2.0, whichever is first ([M-37-m](plan/M-maintainer.md#m-37-m), parked). A second amalgamation of the
   serialization library alone comes with it (S-4 left it out: a second
   distribution form to gate, for a library nobody asked for alone).

Doctor stays here as a package of its own (it already ships as its own
binary and depends only on the report's schema), and so do the Rust and
Python bindings, tested with the C they wrap. The platform layer, the
sources and diag are not split: without the core they mean nothing.

## Release follow-up

1.0.0 was published with three known round-trip defects, before the
agreed work was complete. Their corrections are in the unreleased
CHANGELOG section: long JSON/TOML values, literal references on emit,
and refusing a value/container key collision (D-57). The existing
1.0.0 archives still have those defects.

The report follow-up also found that sensitive defaults appeared in
blind reports' definition metadata, and an unsupported report mode
could expose values under a `blind` label. The unreleased fixes cover
both whole reports and single-key JSON. Reports made with an affected
build must not be assumed value-blind merely because of their label.
The existing 0.2.0, 0.3.0, 0.4.1 and 1.0.0 release notes now warn
about this; their tags and archives have not been replaced.

A deferred item remains open. Passing the release matrix does not
complete an unimplemented feature, and publishing a version does not
complete this roadmap. No further release is planned until the agreed
work and its validation are complete.

## Next: 1.x

1.0.0 is released: from here the C interface follows semantic versioning
(D-56), a patch fixes, a minor version adds, and `verify -DEXTRA=abi`
fails an incompatible change within 1.x.

### Resume here (2026-11-05)

1.1.0 is released: the release workflow published it, with the macOS
archive, when the tag was pushed - GitHub Actions runs again, so a
pushed `v*` tag *is* a release; tier 2 and `scripts/release/release_local.ps1` come
before it. The work from here is "The plan from 1.1.0" below, item 1
first.

Before that, on 2026-11-02: Doctor
history/blame (`a183b3e`), the MSVC sanitizer runtime fix (`7d2530d`),
default drift (CFD017, `5917bd5`), and read coverage in C (`fb383c4`)
and the bindings plus Doctor CFD018 (`ec24578`) are built. Their full
Linux and Windows verification passed. The Python binding tests also
passed against an older shared library without the read-tracking
symbols: existing calls remain usable, while requesting read tracking
fails explicitly (`ac26e6c`).

The organization pass is complete. Project CMake modules live in
`cmake/`, gates in `cmake/gates/`, and toolchains in `cmake/toolchains/`;
per-directory `CMakeLists.txt` files own their subtrees. Each generated
artifact has a consumer: build options, commit identity, and the SBOM
are build-specific; the API reference links declarations to source; and
the amalgamation is the tested no-build-system distribution. No
unnecessary generation step was found. The core stays C89: the public
header and compiler gates enforce it, and no C99 feature was needed to
complete the agreed work.

Before anything: read `CONTRIBUTING.md`, then run
`sh scripts/buildenv/dev-setup.sh --check` (Windows:
`pwsh scripts/buildenv/dev-setup.ps1 -Check`) and, if a tool is missing,
the same without the check.

The three items under "Accepted follow-up" are done. Four more were
accepted on 2026-11-05, after 1.1.0 (below them). The ideas further
down are not approved scope; if selected, each addition is a minor
version.

### Accepted follow-up

The agreed additions and organization review are complete; no release
is a substitute for the final review and verification.

Chosen on 2026-11-05, in this order. Each is a minor
version, so main's unreleased "1.0.1" - which already adds features - is
1.1.0 when it is released. Each item is done when its tests fail without
it, `verify` passes at tier 1 on Linux and Windows, and the CHANGELOG,
Guide and API reference say what it does.

1. **A reload on probation, rolled back by itself** - done. Probation is
   counted in polls, not time: the library has no clock (C89), and the
   program's poll interval is the unit. `cf_live_rollback` (the name
   `cf_live_reject` was taken by APPROVE) and `cf_live_confirm`, a
   `health` function and `probation` in `cf_live_options`,
   `CF_LIVE_ROLLED_BACK`, `rollbacks` and `probation` in the status;
   a poll does not swap back in the values a rollback came from. Guide
   section 10, scene 4 of the live examples, `test_live`.
2. **Doctor on a pull request** - done. The action takes `base` and
   diffs, writes Markdown (`doctor --format markdown`) to the job
   summary and, with `comment: true`, to one comment updated per push;
   `.pre-commit-hooks.yaml` and `actions/doctor/pre-commit.sh` lint
   staged reports. Non-secret values do show in a diff, as `doctor diff`
   shows them; secrets only by digest. `doctor.action` tests the
   scripts, the comment against a stub `gh`; the CI job runs the action
   when GitHub Actions does.
3. **The configuration's fingerprint where operators look** - done.
   `cf_fingerprint` is separate from `cf_digest`, which hashes secrets
   raw and stays internal to quiet swaps; a secret enters the
   fingerprint as its blind-report digest (`cf_ks_value_digest`, which
   the report now uses too). In the report, `cf_live`'s log events
   (`previous`, `fingerprint`), Doctor's `dump` and Markdown, the
   bindings, and the Guide's log-field and OpenTelemetry recipe.
   Found on the way: Rust's `Debug` printed `cf_digest`.

## The plan from the evening of 2026-11-06 (the order to follow)

Asked for: CI fixed, 1.3.0 out, GitHub used for all it offers, and
three principles over everything that follows - predict where a guess
can be checked, decide at compile time what can be decided there, and
use several strategies where each is simple enough that a failure still
names its cause. Each is a trade-off, measured before it is kept.

1. 🟩 **CI**: the one red run was GitHub Pages refusing a deployment
   ("try again later"); run again.
2. 🟩 **1.3.1** (released; 1.3.0 was tagged and its release failed on Windows; the tag cannot move): the CHANGELOG's date, tier 2 on Linux and Windows, then
   the tag, which publishes it (the tag is pushed by the maintainer).
3. 🟩 **GitHub, all of it that fits**: CodeQL code scanning (C and C++,
   Python, Rust, the workflows); Dependabot for the crate as well as the
   actions; `CODEOWNERS`; issue forms instead of free-text templates (done);
   private vulnerability reporting, Discussions, and a ruleset on
   `main` (all done, approved 2026-11-07): no deletion, no force push,
   and CI's gates, the three-system matrix, the sanitisers and clang
   required, with a bypass for the repository's administrators; release
   notes come from the CHANGELOG (done).
4. 🟦 **D-73, the format from the name and the content, by several
   strategies in turn**: the format the name gives is tried first,
   whatever it is; a cheap look at the first bytes orders the rest
   (`{` or `[` the JSON family, `<` XML, a `[section]` line INI or TOML,
   `key:` YAML, `key =` TOML or INI); each is then read in that order and
   the first that reads it, without a loose rival reading it otherwise,
   is taken. A file whose name names a format that cannot read it is
   still refused - with the format its content looks like, as a hint.
   Not only for files: for any source of bytes - standard input, a
   document the program holds (`cf_builder_document`), a whole document
   in one environment variable - by the same function over bytes.
5. 🟦 **D-75, checked at compile time where it can be, at run time
   otherwise**: a key's name, its range and its default against the
   range, checked by the compiler - `constexpr` in C++14 and later,
   `_Static_assert` in C11 for constants, `const` evaluation in Rust,
   and the code `doctor gen` writes - and by the library at run time
   everywhere, as now, so the same mistake is caught in every build and
   earlier in the ones that can.
6. 🟩 **D-76, sizes and work predicted, then checked** (the file buffer done): a file's buffer
   from the size the system reports; the key space and the definitions'
   index from the bytes (keys a line, about) or, on a reload, from the
   generation before; ~~an emitter's output sized from the key space~~
   (L-16a: measured, no sizing pass to remove);
   ~~branch hints on the readers' hot paths~~
   (L-16c: measured, nothing with GCC); ~~sequential read advice~~ to
   the system for a large file
   (L-16b: left out; the card's canonical
   trial, WSL with `hyperfine`, is not measured; a supplementary run on a
   cloud Linux VM gave +2.4% on a cold 256 MiB file).
   Each kept only where `bench/` shows it pays, and the numbers - the
   ones that did not pay too - go in Maintaining.md's "Measured".
7. Then the ideas in the table above, in its order.

## The plan from 2026-11-06 (accepted; the order to follow)

Items 1 to 7, 7d and 6 of the plan below are done. What is left, in this
order - each stage one or more verified commits, the CI run read after
each push:

1. ✅ **CI and the development environment on Ubuntu 26.04 LTS, together.**
   First a survey: every package `setup.sh` installs, looked for in an
   `ubuntu:26.04` container, before anything changes. Then `setup.sh`,
   the Containerfile and `wsl-distro.ps1` move to 26.04 (libfyaml comes
   from apt there, 0.9.4, and the version floor stays); a new WSL
   distribution is made beside the old one and passes tier 2; CI's jobs
   name `ubuntu-26.04` (`ubuntu-latest` still means 24.04), and one
   compatibility job stays on 24.04. The old distribution is removed once
   the new one is green. Done: 1.2.0 was built and tested there.
2. ✅ **1.2.0**, after tier 2 on the new environment: the version, the
   CHANGELOG's date, the tag (which publishes it).
3. 🟩 **7c JSON5 and JSONC** - done (D-66).
4. 🟩 Done (D-67): **`doctor check --schema app.schema.json app.toml`** - a file checked
   against a JSON Schema contract without writing C, in CI and in the
   pre-commit hook - and **`doctor gen --schema`**, the `cf_builder_*`
   calls generated from a schema, so a build without the JSON reader
   (embedded) has the same contract from the one source.
5. 🟩 Done (D-68), registered on the builder rather than in a table for
   the whole process: **A format of one's own, all the way**: `cf_codec_register`, and
   `conform` loading a codec from a shared library to score it.
6. 🟩 **7b, the built-in YAML reader** - done (D-69).
7. 🟩 **8, sizing modes, with dump and stream** - D-61: the transient
   dump, and the stream with `CF_STREAM` (M-9, D-174).
8. 🟩 **9, modern C++** - done (D-72, replacing D-71): every standard from
   C++98, cumulatively, with `CF_CXX_LEVEL`.
9. 🟨 **10, the ideas left**, in this order: Doctor checks a report's
   fingerprint against its contents; limits and the build id in the
   report and the image header; CFD012 against the contract (✅ Y-62); `cf_diff_json`;
   a settle interval in `cf_live`; continuous fuzzing in CI
   (ClusterFuzzLite, done 2026-11-27); INI and `.properties` compared value by value with
   Python's `configparser` and Java's `Properties`; signed release
   artifacts (GitHub attestations); native OS sources where the platform
   is at hand. Go and .NET bindings last, and only when someone asks.
   Done: `cf_diff_json`, the settle interval, the limits and the build id
   in the report (the image header keeps its layout until 2.0), signed
   release artifacts.
10. 🟩 **11, 2.0**: what 8 and 9 break, together, once: 2.0.0.
11. 🟨 **Then** new ideas while any is useful, and the clean-up of the
    development machine's scratch.

**After the plan, an assessment** (2026-11-06), once item 11 is reached:

* The project and how it is worked on, held to the standards each part
  has (the languages', the build's, the packaging's, the forge's).
* Every format read to its latest standard where that is possible, and
  a table of which version each reader follows, what it does not support
  and how it says so.
* The Rust crate and cargo: the open problem with them settled.
* The examples brought up to date, and new ones where a feature has
  none; each binding with an example of its own, Python's included.
* Optimisations recorded, the ones that paid and the ones that did not,
  with their numbers, in Maintaining.md's "Measured", so the next one
  starts from them.
* Binary configuration (2026-11-06). TLV has no one standard: BER-TLV
  (ASN.1 BER, ISO/IEC 7816-4, EMV) has one, with its tag classes and
  long lengths; the rest are layouts, as a device's `.cfg` seen here -
  a two-byte little-endian tag and length, values that are text, numbers
  or fixed records, and an `FF FF` end. So: a `tlv` codec driven by a
  layout (tag and length widths, byte order, BER, an end tag, which tags
  nest) and a map from tag to key and type, every value placed by its
  byte offset for explain(); and CBOR (RFC 8949, with its test vectors),
  the JSON model in binary. MessagePack only if asked; BSON and protobuf
  not (a database's, and schema-bound).
* Every operation on a file's data, through its codec: read, add,
  change and remove keys in a document and write it back in its own
  format (cf_edit and cf_write do it for a configuration and its stores
  today), keeping what can be kept of the document's layout.
* Converting between formats: read a file through its codec, write it
  through another's (`cf_emit`), saying what the target cannot hold
  (comments, nulls, arrays in INI) rather than dropping it quietly.
* Code for each binding from a contract: `doctor gen --schema` writes C
  now; C++ (`Key`s and a `Binding`), Rust (`Def`s and a struct) and
  Python (a dataclass) from the same schema, and a schema drafted from a
  sample file for whoever has no schema yet.

**Dump and stream** (2026-11-06). Today a file is read whole
into the configuration's own arena, and the key space copies every value
it keeps, so the file's bytes stay as long as the configuration though
nothing reads them again. Three modes: *dump* (today: file and values,
at the peak and after); *transient dump* (the file in an arena of its
own, freed when the reader is done: the steady footprint loses the file;
the default wherever there is a heap); *stream* (the reader fed in
chunks of a few kilobytes through an input callback, with a look-back
window: the peak no longer grows with the file - what a device without
room for the whole file needs). INI, `.properties`, `.env` and JSON read
in one pass already; TOML measures a string and reads it again, and
changes most. Places in `explain()` stay exact in every mode. Chosen per
builder at run time, with a default per profile, as D-61 decides for
the sizing modes; `bench/` measures the peak and the steady footprint
before and after.

## The plan from 1.1.0 (2026-11-05)

1.1.0 is released (the release workflow published it, macOS included).
Everything below is accepted, in this order; each is one or more
verified commits, and a release is cut where the order says so. The
1.x items are additive: 1.2.0. What breaks source or ABI waits for 2.0.

1. **Small fixes.** `verify -DEXTRA=abi` takes the last release before
   HEAD, not a tag on HEAD itself (it compared 1.1.0 with itself before
   the tag was pushed). `setup.sh` installs Rust with rustup, current
   stable, since Ubuntu's 1.75 cannot read the tree's `Cargo.lock`
   (version 4). `configforge.hpp` joins `gate.format`, written so both
   clang-formats agree. A pre-stage script: format, the API reference
   and the analyze build of what changed, in minutes, before a verify.
2. **The compiler's help where it is missing.** MSVC's analyzer
   (`/analyze`) - done, on every C target, tests included, in the
   Windows quick run; `CF_GC_SECTIONS` - done, on in `minimal`, -33%;
   `CF_LTO` - done, off by default, measured in Maintaining.md. Was: `minimal` with
   `-ffunction-sections -fdata-sections` and `--gc-sections` (`/Gy`,
   `/OPT:REF`), the size before and after written down; `CF_LTO`, off by
   default, measured on the release build, the stack budget measured on
   its result.
3. **A benchmark, not a gate** - done (`bench/`). It showed Doctor's
   lookup, as expected, and one nobody expected: defining keys was
   quadratic. Both are fixed and held by tests; the numbers are in
   Maintaining.md, "Measured".
4. **Arrays in INI** - done (D-60). C-style arrays were wanted first,
   then each format's own standard; INI's arrays, where it has any, are
   PHP's `name[] = v` and `name[i] = v`, and the second is C's element
   assignment, so both hold. A brace list was built first and dropped:
   it was a syntax invented here.
   4b. **A declared list splits an INI value too** - done (2026-11-06:
   should `ports=[80,443, 8443 ,22]` work?). Not as syntax: no INI reader
   knows brackets - it is TOML's, which this library reads - and old
   files with such text would change meaning. But INI carries no types,
   so the definition decides: a list declared with `list_separator`
   splits `ports = 80,443,8443,22` from an INI file as it does from the
   environment and `.env` today.
5. **Doctor `--only-changed`** - done: `lint --base B --only-changed`,
   in the library, the action, the hook and Python; findings about a
   source are kept when a touched key came from it.
6. **Done (2026-11-06): each reader held to its format's own
   standard**, starting from the best-known methods and improving on
   them. The method, for every
   reader: the specification's grammar, its official test suite as the
   bar (JSONTestSuite, toml-test, yaml-test-suite, pinned by commit),
   a differential test against the reference implementation, fuzzing.
   Measured first: JSON valid 95/95 and invalid 188/188 after its number
   grammar was made RFC 8259's (it accepted 01, 2. and .5); TOML 1.0 valid
   161/208, invalid 394/509 - no multi-line strings, datetimes, inf or
   nan, and lenient numbers, keys and table redefinitions. Now TOML is
   valid 208/208, invalid 509/509, values 208/208, and JSON's values
   95/95 against Python's json. YAML through libfyaml 0.9.1 or later
   (`CF_YAML_BACKEND`, D-62): valid 122/122, invalid 94/94, values
   110/110; through libyaml, which stays for MSVC and C89-only builds,
   100/133, 87/94 and 90/93. libfyaml 0.8 hangs on malformed input and is
   refused by the build; two defects in libfyaml's pre-C11 header were
   reported upstream (libfyaml issue 506). Done. tomlc17
   conforms fully but builds a tree without positions, and explain()
   needs file:line:col, so the built-in TOML reader is completed rather
   than replaced. Then YAML, and `verify -DEXTRA=conformance`. Record:
   D-62. The differential test starts from the project's own
   configuration - the project configures itself, hence the name:
   `.clang-format`, `.clang-tidy`, `mkdocs.yml` and
   `.pre-commit-hooks.yaml` (YAML), `CMakePresets.json` (JSON) and
   `pyproject.toml` (TOML), each read by its reader and compared, key by
   key and value by value, with the reference reader's (Python's json and
   tomllib, PyYAML where installed).
   Below, the item as first written:
6. **Dependencies behind one contract**: every
   reader a library supplies - JSON, TOML, YAML, XML, SQLite - sits
   behind the `cf_codec` / `cf_doc_sink` contract, and a conformance
   suite every implementation must pass (the same documents, the same
   events, the same refusals, the same limits), so a dependency can be
   replaced without a caller noticing. Then the best maintained library
   is chosen for each, by a written comparison (licence, maintenance,
   conformance, size, speed, fuzzing history): yyjson and tomlc17 are
   the candidates for JSON and TOML; libyaml, expat and SQLite are
   re-examined. The built-in readers stay, behind the same contract.
7. **Done: JSON Schema import** (D-64): definitions from a schema, the reverse of
   `cf_schema`; unsupported keywords refused by name. After 6, on the
   chosen JSON reader.
7b. **Done (D-69): a built-in YAML reader** (2026-11-06: why should YAML alone need
   a dependency?). INI, JSON and TOML are read here, streaming,
   allocation-free, every value with its place; YAML is read through
   libfyaml or libyaml, so it is off by default, cannot run in a fixed
   arena, and its positions come from someone else's events. The reader
   for the YAML configuration is written in: block and flow mappings and
   sequences, plain, quoted and block scalars with their chomping and
   indentation indicators, anchors and aliases, the core schema's tags,
   comments, directives. Held to yaml-test-suite with the same floors,
   libfyaml the differential reference rather than the parser, fuzzed;
   then on by default as TOML is, with libfyaml and libyaml kept behind
   `CF_YAML_BACKEND` for whoever wants a dependency's reading.
7c. **Done (D-66): JSON5, and with it JSONC** (2026-11-06: which other formats are
   worth reading for configuration, without overdoing it). JSON with
   comments and trailing commas is what `tsconfig.json`, VS Code's
   settings and Deno's configuration are written in, and a JSONC file is
   JSON5. JSON5 (json5.org) has a specification and an official suite
   (`json5-tests`), so it is held to it like the others; it is a mode of
   the JSON reader, the grammar shared, not a second reader. `.json5`
   and `.jsonc` choose it. Weighed and not taken: HCL (a language, with
   expressions), HOCON (the JVM's), plist (under native OS sources),
   KDL, RON, CUE, Dhall, Pkl (young or narrow). After 7c the format set
   is enough.
7d. **Done: the tree in order** (2026-11-06: the files looked
   scattered). `scripts/` keeps its entry points (`verify.cmake`,
   `prestage.cmake`, `format.cmake`) and puts the rest by purpose under
   `check/`, `generate/`, `release/` and `docs/`, one naming style;
   `cmake/` puts its templates under `templates/`; an in-source build,
   which left a `CMakeFiles/` at the root, is refused by the build.
8. **Sizing modes** (2026-11-05: full-dynamic, semi-dynamic, manual): today every limit is a fixed buffer (`CF_KEY_MAX` and its
   siblings, D-37) - manual. Semi-dynamic: buffers start on the stack
   and grow from the allocator up to a cap. Full-dynamic: no length or
   depth limit but memory, decoders iterating rather than recursing,
   with run-time caps still there for untrusted input. A decision record
   (D-61) first: build option or run time, the default per profile, and
   what `cf_error`'s fixed `key` and `message` do - truncate in 1.x,
   grow in 2.0. Then the buffers, one subsystem at a time, each under
   all three modes in the suite. The largest item here.
   With it, dump and stream (2026-11-06): today a file is
   read whole (`cf_blob_file`) into the configuration's own arena, the
   readers stream events from those bytes, and the key space copies
   every value it keeps - so the file's bytes stay, unused, as long as
   the configuration does. First, a transient dump: the bytes in an
   arena of their own, freed when the reader is done (a fixed arena
   keeps today's way), which takes the file off the steady footprint.
   Then a stream: readers fed in chunks through an input callback rather
   than a whole blob, so the peak does not grow with the file; the
   readers that look back (TOML measures a string and reads it again,
   INI looks back at an earlier array run) are reworked one at a time.
9. **Modern C++ only**: the header deprecates
   C++98 to C++14 in 1.x with a compile-time warning, and requires
   C++17 from 2.0, where `std::optional`, `std::string_view` and
   structured bindings simplify it. C++20 modules (`import configforge;`)
   come with 2.0 where the compilers in the matrix build them.
10. **The ideas, by use** - each its own commit, in this order:
    * A format of one's own, all the way (2026-11-06): today
      a caller's `cf_codec` is read through `cf_builder_file_codec` and
      nothing else knows it. `cf_codec_register` puts it in the table,
      so its extensions choose it, `cf_codec_by_name` finds it and
      `cf_emit` writes it; and `conform` loads a codec from a shared
      library, so its author scores it against its standard's suite
      with the same floors.
    * Doctor checks a report's fingerprint against its contents.
    * `cf_diff_json` for log pipelines.
    * a settle interval in `cf_live` for a burst of writes.
    * limits and the build id in the report and the image header -
      with item 8, since a sizing mode is a limit a reader must know.
    * native OS sources: gsettings, where the platform is at hand to
      test (macOS's user defaults are done, D-87).
    * the user defaults' other scopes (this host, any user, a managed
      profile): a scope prefix in `domain` (`"currentHost:..."`,
      `"anyUser:..."`, `"managed:..."`), each its own source at its own
      rank (D-87, option c).
    * Go and .NET bindings over the C ABI.
11. **2.0**: what 8 and 9 break, together, once.

## Ideas

Every idea written here before 2026-11-05 is now in the plan above, in
the order of its use. New ones go here until they are
accepted.

### From the security pass of 2026-11-11

* 🟩 **The readers proved, not only tested** (N-11, K-3a, K-3b: the blob, the BOM skip, `cf_fmt`, the integer conversions and the INI reader are proved, each to its bound; the other readers' tokenizers are under "Not yet proven" in Safety.md). The aim is the safety a
  language such as Rust or Go gives by construction, shown here by
  evidence: sanitizers, fuzzing and three analyzers find what an input
  happens to reach, and a bounded model checker (CBMC) shows that no
  input of a bounded size can read or write out of bounds or overflow a
  signed integer. Done when the blob, the BOM skip and one text reader
  (INI first, the smallest) each have a harness that CI proves, and
  Safety.md says what is proved and to what bound.
* 🟩 **`.properties` held to Java's `Properties`**, value by value, as
  INI is to `configparser`. It was left for want of a JVM; the
  development machine's WSL has OpenJDK 21 now. Done when
  `scripts/check/conformance.py` runs both and lists the differences
  kept by design.

### Found by porting tinyproxy (2026-12-24)

The fixes are in 2.4.0 (G-9's notes). What is left are ideas:

* 🟩 **The place of a value** (Y-52). `cf_where(cfg, key)`: `file:line:column` of
  the source that won, for a program's own warning.

### From a review of the whole, 2026-11-14

Read against the code: the secret digest, `--redact-all`, a mistyped
secret and a writable secrets directory are cards already (H-8a, H-6,
H-7, H-5); generated code from one contract is wave 5; editing a file
in its own format is wave 6; the reload events already carry the
generation and both fingerprints (`cf_log_event`, 1.1). SipHash-2-4
under a key, as H-8a has it, is a keyed pseudorandom function, which is
what a digest that cannot be tested against guesses needs; an HMAC over
SHA-256 would add a hash to the library for no gain here. What was new:

* 🟩 **A file written whole or not at all** (F-1a, F-1b, F-2b, F-3j). The library wrote no file
  then, but wave 6 will, and `examples/c/settings.c` already writes its
  settings with `fopen(..., "wb")` over the old ones: a crash or a full
  disk halfway leaves a file that is neither, and the next start reads
  it. One function in the platform layer: a temporary file in the same
  directory, written, flushed to the device (`fsync`,
  `FlushFileBuffers`), put in place by one rename (`rename`,
  `MoveFileExW` with `MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH`),
  the directory synced where POSIX needs it, the temporary removed on
  every failure, the original's mode kept. Done when wave 6 and every
  example that saves use it, and a test that fails the write at each
  step finds the old file intact.
* 🟩 **An override file the library owns** (F-2a, F-2b). Between the store (SQLite,
  transactional, D-42) and wave 6 (a user's file changed in place, its
  layout kept) there is the common case `settings.c` shows by hand: a
  program keeps what its user changed in a file of its own, read last,
  written whole by `cf_emit` with `CF_EMIT_CONFIGURED`. As a writable
  source, `cf_write` would commit to it through the function above, and
  the provenance would name it like any other file. Done when
  `settings.c` is that source's example and no longer writes a file
  itself. Done: `cf_builder_overrides` (D-128), and `settings.c` sets a
  value with `cf_write`.
* 🟩 **Measured against the libraries a program would otherwise use.**
  `bench/` measures this library against itself. The same documents read
  by inih, libconfig, cJSON, toml++ (or tomlc99), libyaml, and this
  library - time to parse, time to look up, peak memory, the stripped
  size each adds to a program - with the numbers in Maintaining.md's
  "Measured" whichever way they come out. The "Fast, and without
  copying" benchmark of the formats above uses the same harness. Done
  when CI runs it on Linux and the table is generated, not written. The
  readers' half is `bench/compare/` (D-111). Whole libraries, with layers
  and a contract, are its `whole/` (D-281): ConfigForge, libconfig,
  libConfuse and libucl, in one table that CI writes. What the table says
  ConfigForge is behind in is the work of "The aim: beat the others at
  everything" below.
* 🟨 **Used by a program not written for it.** Every example here was
  written for the library. One small open-source daemon whose
  configuration code is replaced by this library, in a fork, shows what
  the guide does not: what is awkward, what is missing, how much code
  goes. Done when the change is published with what it found, and each
  finding is a fix or an idea here. tinyproxy is ported and what it found is
  below and in 2.4.0 (G-9); publishing it is [G-9-m](plan/G-guides.md#g-9-m).
* A format is added for what it brings: each card in "More formats"
  says which of the categories (D-97) it fills that no codec here fills
  yet, or which programs keep their configuration in it, and what it
  costs - its lines, its fuzz target, its suite. The order inside each
  group follows from that.

Weighed and left: automatic migration of old files beyond what
`replaced_by` already does on read is wave 6's work once a file can be
written back in its format, and a value policy per profile ("no debug
log in production") is a jq expression over a full report today
(Doctor.md, 7a).

### From reading the project as a newcomer, 2026-11-14

Measured on that day: no package registry carries the library
(crates.io, PyPI, vcpkg and ConanCenter all answer "not found", though
`packaging/` holds the recipes), each 1.5.0 archive was downloaded
once, and 345 functions are exported under the 1.x promise, five minor
releases in nine days. Nothing below is a format; most of it is what a
first user meets. In the order proposed:

* 🟨 **Published where programs get their libraries.** The crate on
  crates.io, the wheel (with its shared library) on PyPI, the vcpkg and
  ConanCenter recipes submitted upstream, a Homebrew tap; each from the
  release workflow, after the GitHub release. The jobs, a wheel for
  each platform and the Homebrew formula are in the tree (D-183); each
  registry is set up once by the maintainer. Done when `cargo add configforge`,
  `pip install configforge` and `vcpkg install configforge` work on a
  clean machine, and CI installs each in a job of its own. Go and .NET
  (wave 7) wait for this.
* 🟨 **Byte order, word size and a bare-metal target in CI.** (The jobs
  are in CI; that they are required is [L-17-m](plan/L-tools.md#l-17-m).) CI ran
  x86-64 and arm64, both little endian: the swaps in CBOR, TLV and the
  image (always little endian, ImageFormat.md) never run on a host that
  needs them, and nothing 32-bit runs. Jobs under qemu-user for s390x
  (big endian) and i386 or armv7 (32 bit), running the suite (job
  `targets`, L-17, D-156); and an
  `arm-none-eabi` build of the `minimal` preset for a Cortex-M, with
  the size of each `CF_WITH_*` part from that build in the README's
  table. Done when the three jobs are green and required.
* 🟨 **Trust that can be checked from outside.** The OpenSSF Scorecard
  workflow is done (L-2; its badge shows after its first run on `main`),
  and so is the job that builds the Linux musl archive twice and
  compares the bytes (N-2). The OpenSSF Best Practices badge is not.
  Done when the badges are in the README.

### Tools, distribution and digests, 2026-11-14

* 🟨 **Distribution, as infrastructure.** (The workflows, the wheels, the recipes and their CI are in the tree, D-183 and D-263; the accounts and the submissions are the maintainer's.) Publishing from the release
  workflow by trusted publishing (OIDC: PyPI and crates.io accept it,
  so no token is kept in the repository), wheels for each platform;
  recipes submitted to vcpkg, ConanCenter, Meson's WrapDB, the Bazel
  Central Registry and conda-forge, a Homebrew tap; for embedded
  targets the ESP-IDF Component Registry, PlatformIO's registry and a
  Zephyr module; the GitHub Action in a repository of its own with
  `action.yml` at its root, as the Marketplace requires. Discussions
  open; downloads, traffic and issues counted once a month into
  Maintaining.md. Done when each channel installs a release on a clean
  machine in CI.
* 🟨 **Being found.** (The playground is done, G-8; the rest is [G-12-m](plan/G-guides.md#g-12-m).) A playground on the documentation site: the
  library built to WebAssembly, a few files and a contract pasted in,
  `explain()` and the provenance shown, nothing installed (G-8). An honest
  comparison page (libconfig, inih, toml++, figment, .NET's
  `GetDebugView`); a short terminal recording; two articles - "why is
  the production value what it is" and a C89 YAML reader that passes
  all of yaml-test-suite; then the C, C++, Rust and embedded
  communities and the curated lists (the page, the recording, the articles
  and the posts: [G-12-m](plan/G-guides.md#g-12-m), parked). Written in the project's voice, as
  every document here. Done when the playground is live and the
  articles are published.
* 🟩 **One digest a purpose, and a door for the program's own.** A
  digest does one of four jobs, and each wants its own kind: telling a
  change (the fingerprint: FNV-1a, fast and stable), hiding a secret
  that is compared (keyed SipHash-2-4, H-8a), deciding something - a
  fingerprint used to approve a configuration or allow it through a
  gate, where FNV-1a's collisions can be made on purpose (SHA-256, as an
  option of the fingerprint, `sha256:`), and a rule or a device that
  names its own (FIPS asks for HMAC-SHA-256; many microcontrollers hash
  in hardware): a function the program gives, with the name the report
  writes before its digests. Not a menu of algorithms: one default for
  each job, and the prefix every digest already carries (`fnv1a:`,
  `sip24:`) keeps old reports readable. One algorithm for the
  fingerprint within a report, so that a diff compares; H-8b's "cannot
  be compared" covers two reports that differ. Done when a gate built on
  a SHA-256 fingerprint is in the Guide, and a test gives a digest
  function of its own and reads its name back from the report.
* 🟩 **Recipes, not code**, in the Guide (G-7): the
  fingerprint as an OpenTelemetry resource attribute, the reload events as
  its log records, and a report as input to OPA (Rego) and CUE for rules
  about values per profile.
* 🟩 **"Start here", one page a language.** [C](start/c.md), [C++](start/cpp.md),
  [Rust](start/rust.md), [Python](start/python.md), [Go](start/go.md) and
  [.NET](start/dotnet.md) (G-3). Design.md, Decisions.md and
  API.md are 11,000 lines between them; a newcomer needs one page that
  goes from the build to `explain()` in C, C++, Rust and Python, and
  links on from there.
* 🟩 **The contract on hover, with the report's origins.** (D-219,
  Y-40-m) Hover through the schema, no server of
  ours: `configforge gen hover` writes the schema with each key's
  description, default and range and, from a report, what set it.

### Critical-system standards, and large files (asked 2026-11-16; not yet cards)

* 🟨 **Critical-system standards, checked by machine** (cards N-9 and N-10 for
  the first step, cppcheck on the libraries with every class, none left: done;
  N-19: `gate.misra` runs the MISRA addon over the `misra` profile's sources
  and every one of the 6,337 reports is recorded, in
  `docs/compliance/deviations.txt`, as a deviation, a tool error or a backlog
  line a later card lowers; L-12a: no backlog in a public header (D-151);
  L-12b: the matrix of every rule, `docs/compliance/Matrix.md` (D-152);
  L-12c: the compliance report attached to each release (D-153)). MISRA C first,
  then SEI CERT C's rules no tool sees, a CWE table (L-29), and MISRA C++:2023
  for the wrapper ([L-30-m](plan/L-tools.md#l-30-m), parked); each rule's status in a matrix, each deviation in a
  record, and a gate (`gate.misra`, cppcheck's MISRA addon on a `misra`
  profile build) that fails a violation with no record. Standards
  disagree (MISRA's no-heap and single-exit rules against CERT's
  practice; MISRA's no-stdio against reading files), so each conflict is
  decided once, and the standards left out are named with why
  (`docs/Compliance.md`). Nothing is called "certified" until a
  qualified tool has run. Done when the gate is in CI and the
  compliance report is attached to a release. Belongs with 1.9.0's
  "outside trust checks". Found on 2026-11-16: the library's own
  sources have never run through cppcheck (the `configforge` target is
  made before `configforge_setup_cppcheck()`; only tests and tools are
  checked), and a first run on the serialization sources reports
  `uninitvar` and `variableScope`; turning it on for both libraries, and
  answering what it finds, is this item's first step.
* 🟨 **Large files, and SIMD as an option** (cards P-1, P-2, P-3 for the
  measurement and SWAR; SIMD a card after them). Configuration is small, but
  a format library is also handed documents of megabytes (data in CBOR,
  MessagePack, JSON exports). First measure: 1.8.0's benchmark gains
  documents of 1, 16 and 256 MiB and says where time goes. Then, if the
  scanning (UTF-8 validation, whitespace and escape search) is where it
  goes: a portable word-at-a-time (SWAR) path in C89, for every target;
  and after it, SIMD behind a build option (`CF_WITH_SIMD`, off by
  default), for the targets that have it (SSE2/AVX2, NEON) and not
  required of the rest. The scalar path stays the reference: every
  vector path is tested against it on the same inputs, and the fuzzers
  run both. Not before the measurement says so. Measured (P-1): the
  benchmark reads documents of 1, 16 and 256 MiB and `docs/Performance.md`
  has the baseline. P-4 measured allocation on Linux and Windows. Faster
  arena wiping cut a 16 MiB JSON builder load from 1.16 s to 1.04 s on
  Linux. All three sizing trials exceeded the memory limit for acceptance.
  [Allocation measurements](Performance.md#allocation)

### Suggestions of 2026-11-17 (not yet cards)

* 🟩 **verify sees the version CI sees.** A staged `verify` copy carries
  its base commit ID before pending changes are committed, and
  `gen.version.id` requires it. A plain directory copy can still report
  no Git ID (L-13).
* 🟩 **Tests that are known to catch** (card L-11). Coverage says a line ran, not
  that a wrong line would fail a test. Mutation testing (mull, for C
  through LLVM) on the core and the readers, its score reported beside
  coverage; evidence `docs/Compliance.md` can cite.
* 🟩 **The serialization sources, laid out by what they share.** (The single-file build waits for a user.) Today
  `lib/serialize/src/` is one file per format (about 10,900 lines; `toml.c`,
  `yamlparse.c`, `yaml.c`, `json.c` and `tlv.c` over 1,100 each). To
  weigh, each split or merge kept only if it removes duplicated code or
  lets a build leave a part out:
  * **Split by stage**: each large format as its lexer, its parser and
    its printer (`toml_lex.c`, `toml_parse.c`, `toml_emit.c`), so a
    read-only build links no printer, a review reads one stage, and the
    MISRA matrix and coverage count per stage. The printers are apart
    (X-19); the lexer/parser split was weighed and not taken (D-150).
  * **Merge what repeats**: UTF-8 validation, escape decoding, number
    text to value (integer and real), whitespace and comment skips, and
    the line/column count are likely written once per format; one
    internal `scan.c`/`text.c` holds each once, tested once, and is the
    one place P-3's word-at-a-time scans go.
    Done (X-20): what is left in a reader differs on
    purpose, or costs more than 1% as a call (`docs/Layout.md`).
  * **Group by family**: the text formats (JSON, YAML, TOML, INI,
    properties, XML) and the binary ones (CBOR, TLV, blob) as two
    groups a build can take apart (`CF_WITH_TEXT_FORMATS`,
    `CF_WITH_BINARY_FORMATS`, beside the per-format options).
  * **A single-file build**: a generated amalgamation
    (`configforge_serialize.c`, as SQLite ships), for embedded users who
    drop one file into their build; produced by a script and checked to
    compile alone, never edited.
  Before MISRA (`docs/Compliance.md`) and before the P cards: moving the
  code after they have touched it is moving it twice. First step: a
  table of the duplicated helpers across the readers, with line counts:
  table done (`docs/Layout.md`, kept true by `gate.helpers`; X-18).
* 🟨 **Infrastructure behind abstractions.** Decided on 2026-11-19,
  every layer at once, in `docs/plan/A-architecture.md` (D-100 to
  D-108: the components under `lib/`, the vector library, one copy of
  each text helper, composed codecs, the build-time layers, profiles,
  the C version per file, one refusal model, every text UTF-8 inside);
  built from 1.8.0 (A-1b, A-7, A-8, A-9 and A-10 done). As first
  written: Every capability the
  readers lean on - the byte scans, number parsing, memory, the
  processor's features - is reached through an internal interface with
  a scalar reference behind it, never called directly from a format.
  A format asks "find the next of these bytes" or "parse this number";
  which implementation answers is the layer's business. This is what
  lets one optimization serve every format, a backend be swapped or
  turned off at build time, and the MISRA profile keep only the scalar
  forms. It is the shape the items below build on, and the sources'
  new layout (above) is where it starts.
* 🟩 **Where optimization learns from: the fastest libraries, all of
  their good parts.** Read before the P cards' forms are chosen, and
  cited in each card's notes. What each is known for, to confirm by
  reading its code:
  * **yyjson** (ANSI C89, MIT): an immutable document held in two
    contiguous areas, one for values and one for strings, with a
    mutable document beside it; exact reading and writing of int64,
    uint64 and double; a caller's allocator. The closest in language
    and aim to ConfigForge, so the first to read. Not confirmed from
    its pages (2026-11-19): that it reads in a single pass with no
    separate tokenizer, and how its numbers and its pool are done -
    read in its source before citing.
  * **simdjson** (C++, Apache-2.0 or MIT): a two-stage design
    (Langdale and Lemire, "Parsing Gigabytes of JSON per Second", VLDB
    Journal 28(6), 2019) - stage 1 finds every structural character
    with SIMD into an index, stage 2 walks the index; On-Demand parsing
    that reads only what is asked; a parser for the processor chosen at
    run time; number parsing
    (`include/simdjson/generic/numberparsing.h`: eight digits checked
    and read at a time with SWAR, `is_made_of_eight_digits_fast` and
    `parse_eight_digits_unrolled`; reals by a 128-bit multiply against
    a table of powers of five, after Mushtak and Lemire, "Fast Number
    Parsing Without Fallback", the Eisel-Lemire line).
  * **RapidJSON** (C++, MIT): SAX and DOM over one reader, SSE2 and
    SSE4.2 whitespace skips; in-situ parsing (strings decoded in the
    input's own buffer), NEON and Grisu2 for printing reals are
    remembered but not confirmed from its pages (2026-11-19).
  * Read in their pinned source (P-10, D-166): `docs/Performance.md`,
    "What the fastest libraries do", a row for each idea with its
    verdict. yyjson's reader is one pass with no tokenizer, and its
    "pool" belongs to the mutable document; RapidJSON's in-situ flag and
    NEON are real, and Grisu2 has no NEON.
  * *Hacker's Delight* (Warren) for the word tricks.
  Their ideas are taken, not their code (C++, and licences differ).
  **Not only JSON**: each idea is restated as an operation of the
  shared layer (a structural index, in-situ strings, number parsing,
  a byte-class scan), so YAML, TOML, INI, XML, CBOR and the rest gain
  from it too; a JSON-only trick is the exception, and named as one.
* 🟨 **The aim: beat the others at everything, and say where it does.**
  The benchmark (P-1, and 1.8.0's comparison) runs the same documents
  through yyjson, simdjson and RapidJSON for JSON, and through each
  format's best-known C or C++ reader for the others (to be listed:
  libyaml and rapidyaml, toml++ and tomlc17 (tomlc99's successor;
  tomlc99 calls itself obsolete), tinycbor and libcbor,
  inih, expat and pugixml). Each measure is its own line - parse speed,
  print speed, memory, code size - per format and size. Winning every
  line may not be possible; the README leads with the lines it wins,
  and the page shows all of them, losses included, with the machine and
  compiler. Built (P-1b), first round: 11 libraries in 6 formats; the
  README's lead lines wait for the first weekly run. Print speed: JSON,
  three libraries (P-11, D-167); ConfigForge's own line waits for a
  compact JSON encoder. Whole libraries (D-281): a lookup is the fastest of
  the four, and so is one load since P-19 (2.9.0): 14.0 µs against libconfig's
  15.6 with GCC, 13.9 against 14.1 with Clang. Behind still: the peak memory, about
  80 KiB above libconfig's with TOML alone, and the size of the code.
* 🟨 **A SWAR and SIMD backend, in C89/C99, possibly a library of its
  own** (the `lanes` library, A-2, da0dd49, with a scalar form and a SWAR backend, P-2, e0c0904; the SIMD tiers and run-time dispatch remain). The gap, as checked on 2026-11-19 against the libraries'
  own pages: every piece exists somewhere, the whole does not.
  Highway (C++17), xsimd (C++17), EVE (C++20), libsimdpp (C++14) and
  qlibs/swar (C++20, SWAR only) are C++. SIMDe (C99) maps one
  instruction set's intrinsics onto another and chooses at build time.
  nsimd (MIT) comes closest: C89 where it can, C99 otherwise, one
  portable vocabulary over SSE2 to AVX-512, NEON and SVE, and a scalar
  target - but its extension is chosen when it is built, and it has no
  SWAR tier. VOLK (LGPL-3.0) and Simd Library (MIT, a C API over C++)
  dispatch at run time over scalar bases, for radio and image kernels.
  simdutf has a C11 API for text only; cpu_features (C99) only
  detects. Among those checked, none combines a C89 SWAR tier, a
  scalar reference per operation, C99 SIMD tiers and automatic
  run-time dispatch behind one C API for byte-oriented operations
  (find any of a set, run length, eight digits to a number). "Among
  those checked": the search was not exhaustive, and nsimd's activity
  is unconfirmed. Its shape:
  * **Operations, not instructions.** Each operation (find a byte of a
    set, a run below a value, a byte-class mask, eight digits to a
    number, compare, count) has a scalar form (the reference), a SWAR
    form in C89 (32- and 64-bit words) and SIMD forms in C99.
  * **Lanes.** A register is a vector of lanes whose width the caller
    picks: a 512-bit register as 64 bytes, 32 16-bit, 16 32-bit or 8
    64-bit integers; SWAR does the same within a word. The operations
    are written per lane width, so a number parser and a byte scanner
    share one vocabulary.
  * **Detection, at build time and at run time.** The build knows the
    architecture (x86, x86-64, Arm, AArch64), the endianness and what
    the compiler can emit; the run finds what the processor has (CPUID
    and XGETBV on x86, the auxiliary vector or the system's query on
    Arm). Endianness matters only where a mask is turned back into a
    byte's index; that step has a form per byte order, tested on a
    big-endian target (s390x or PowerPC under QEMU in CI).
  * **Choice in two stages.** First manual: the program names the
    backend (the build option, or a call at start-up), on the
    assumption that the programmer knows the target. Then automatic:
    the best the processor has, falling back in order - AVX-512, AVX2,
    SSE4.2, SSE2 on x86; SVE, NEON on Arm - then SWAR, then scalar.
  * **Every part on or off at build time.** `CF_WITH_SIMD`,
    `CF_WITH_SWAR`, and one option per instruction set and per lane
    width, so an embedded build carries only what its target runs, and
    the MISRA profile carries the scalar forms alone.
  * **Tested against the scalar form**, every operation, every backend
    the CI machine has, with the fuzzers comparing them.
  * **Inspiration**: SIMDe (portable intrinsics in C), xsimd and
    Highway (one source for many instruction sets; Highway's run-time
    dispatch), qlibs/swar (the SWAR vocabulary).
  It grows out of P-2's `swar.h` rather than ahead of it: built inside
  ConfigForge first, split into its own repository only if a second
  project wants it (the shared-tools rule: upstream only what is
  repeated).
* 🟨 **A live optimization and benchmark page.** `docs/Performance.md`
  (P-1 opens it) becomes a page CI keeps current: every push to main
  runs the benchmark, appends its numbers to a history kept on a branch
  of its own or in the Pages site, and the page draws each format's
  line over time against the other libraries, with the commit of each
  point and the machine. A change that moves a line shows on it the day
  it lands; the instruction-count gate (P cards, "What keeps a gain")
  stays what fails a build, the page is what shows the trend. Each
  optimization tried, kept or reverted, is listed on it with its
  numbers, so the page is also the log of what was learned. Built
  (P-1b), first round: 11 libraries in 6 formats; the README's lead lines
  wait for the first weekly run.
* 🟨 **Benchmarks fair, and without mercy.** Fair: every library is
  built with the same compiler and flags, at its own recommended
  settings, from a named version; each is asked for the same work (a
  library that validates is not set against one that does not, or both
  are run both ways); the documents, the scripts and the raw numbers
  are published so anyone can run them; the machine and its state
  (frequency scaling off, pinned cores) are recorded. Without mercy:
  the documents are chosen to hurt - all-escape strings, numbers at
  every edge, nesting to the limit, one huge array, many tiny files,
  invalid input that fails late, 256 MiB and beyond, a cold cache and
  a warm one, one thread and every thread; memory and code size are
  counted, not only speed; and a case ConfigForge loses is kept on the
  page, not dropped. Built (P-1b), first round: 11 libraries in 6
  formats; the README's lead lines wait for the first weekly run.
* 🟩 **The other libraries' CVEs and bug reports, as tests here** (2.2.0,
  K-2: 81 rows, `docs/compliance/known-weaknesses.md`). The
  readers this project is compared with have public histories: CVEs and
  issue trackers of libyaml, PyYAML, SnakeYAML, yaml-cpp, rapidyaml,
  RapidJSON, cJSON, json-c, Jansson, yyjson, simdjson, expat, libxml2,
  tinyxml2, inih, toml++, tinycbor, libcbor and others. Each known
  weakness becomes a regression test or a fuzz seed here, named after
  its CVE or issue, with the rule that holds it: billion-laughs and
  other alias or entity expansion, stack exhaustion from deep nesting,
  integer overflow in a length or a count, quadratic time on crafted
  input (hash collisions, repeated keys, long escapes), a read past the
  end on a truncated document, NUL inside a string, invalid UTF-8 and
  overlong forms, numbers that overflow or lose precision silently,
  duplicate keys resolved differently than another reader would (a
  confusion attack), and the type tags that let a YAML reader build
  objects (not applicable here, said so in the table). The table,
  `docs/compliance/known-weaknesses.md`, goes beside the CWE table
  (`docs/Compliance.md`), each row naming the source, the test and its
  state, and `gate.cwe` (L-29) checks that each named test exists. First
  step: the NVD and each project's tracker searched, and the list
  counted.
* 🟩 **Ways to read: DOM, SAX, lazy, in-situ.** Done in 2.4.0 (M-14 to M-17, and M-6 to M-9 for streams): `docs/Formats.md` has which format is read in which way, `docs/Performance.md` what each costs. Corrected on
  2026-11-19 against the code: the readers today give **events**, and
  that interface is already public (`cf_doc_sink` in `cf_serialize.h`,
  a callback per table, array and value); the configuration library
  flattens them into its key space, which is deliberately not a tree
  (`docs/Architecture.md`, "What is deliberately not here"). So the
  modes are, all on the same lexers:
  * **Events (SAX)**: done; the base the others are built on.
  * **A document tree (DOM)** for the serialization library alone:
    W5-V1 builds one inside `configforge codec convert`; made a public
    type of the serialization library, read once and walked many
    times, for programs that want a document rather than a
    configuration.
  * **Lazy / on-demand** (simdjson's): a structural index first, values
    parsed only when asked for; for reading three keys of a large
    document.
  * **In-situ** (RapidJSON's): strings unescaped in the caller's own
    buffer, which the caller gives up for the document's life; no copy,
    no allocation for strings.
  Each mode is measured on the benchmark page, and each is a
  `CF_WITH_*` option, so a small build keeps only the one it uses.
  Which formats support which mode is a table; a binary format (CBOR,
  TLV) is in-situ by nature.
* ⬜ **Arm supported well, added as devices can be reached.** Today CI
  runs arm64 as macOS (`macos-latest`) and as Linux (the `arm64` job, the suite and the sanitizer preset), and the entry above adds armv7 and a
  Cortex-M build under qemu. The aim: AArch64 and 32-bit Arm (Cortex-A
  and Cortex-M) as first-class targets - NEON in the SIMD backend, SVE
  where present, unaligned access and alignment faults handled (the
  `memcpy` rule), big-endian Arm considered, and the `minimal` build's
  size per Cortex-M class in the README. Because not every device or a
  working qemu is always at hand, the support is listed per target with
  how it was shown: **tested on hardware** (named board, date),
  **tested under qemu**, **built only**, **not tried**. A target moves
  up the list as a device or an emulator run becomes available, and a
  test run on hardware or under QEMU is recorded with its date and the
  commit it ran (L-19b, D-158). Built-only
  targets are still built in CI so they do not rot. Its per-target list is
  `docs/targets.txt`.
* 🟩 **Formats registered, with what each can do.** What each writer can hold is one table the converter, the tests and the page read (D-109), and `cf_format_reads` gives the ways each is read (K-7b). `docs/Limits.md` links the pair table and does not copy it (A-13). The codecs already
  are a table (`cf_codecs[]` and `cf_formats[]` in
  `lib/serialize/src/codec.c`, read through `cf_codec_by_name` and
  `cf_codec_at`). What is left is the capabilities beside each entry:
  the ways it can be read (DOM, events, in-situ, lazy) and what it
  cannot hold (the pair test reads the list through `cf_format_at`, D-139; `detect.c`'s order tables are held to it by a test). `detect.c`, Doctor, `codec convert` and the pair test
  (W5-V2) then read one table, and the pair table is generated from it
  rather than kept by hand (`docs/Limits.md` links it). To
  check first how much of this `cf_format_info` holds today.
* 🟨 **Differential fuzzing against the other readers** (card N-12, d8a0cfa: YAML against libyaml, a nightly exploratory target; card K-4a: JSON against yyjson, the `diffs` job, with the rule file and line buffer the targets share in `tests/fuzz/diff_known.c`; card K-4b: TOML against tomlc17; card K-4c: CBOR against tinycbor; card K-4d: XML (well-formedness) against libxml2's SAX2 parser; other formats remain). The same input
  goes to ConfigForge and to another library's reader for the format
  (yyjson or RapidJSON for JSON, libyaml for YAML, toml++ for TOML,
  expat for XML, tinycbor for CBOR). Where one accepts and the other
  refuses, or both accept with different values, there is either a bug
  or a confusion an attacker can use (two programs reading one file
  differently). Each such case found is a test here, with the decision
  of which reading is right and why. Built on the fuzz targets that
  exist, in a CI job of its own, since it links the other libraries.
* ⬜ **OSS-Fuzz.** ClusterFuzzLite runs on every change (`cflite`);
  OSS-Fuzz would fuzz the project continuously on Google's machines,
  report crashes privately, and give a public, checkable "fuzzed by
  OSS-Fuzz", a claim the README can make. An application to the
  project, with the existing fuzz targets and their build script.
* 🟩 **An evidence pack with each release.** (Attached since 2.2.0.) The local assembler and
  manifest are M-20, the tag-gated attachment
  M-21. The archive collects the MISRA compliance summary and deviation records, the CERT,
  CWE and known-weakness tables, statement, branch and MC/DC coverage,
  the mutation score, fuzzing hours and corpora sizes, the benchmark
  against the other libraries, the safety manual, and the provenance
  and reproducible-build results. Everything an integrator's safety
  case asks the library for, from one place and for one commit.
  Built by the release workflow from what the gates already produce
  (`docs/Compliance.md`).

### For the people who change configuration (side discussion, 2026-11-19; not yet cards)

Most of the people a configuration library touches do not write code:
they change configuration, and the incidents they live with start
there. ConfigForge is to be a **lens over the stores they already use**
(git, files, Consul, etcd), not a store of its own: a configuration
server would turn a C library into a service to run, against the
critical-system aim, and the field of stores is crowded (Consul, etcd,
AWS AppConfig, Spring Cloud Config; the name "Vault" is HashiCorp's).
The lens is meaning: a diff of values rather than of text, provenance,
the contract's checks, secrets kept out. Four first steps, each mostly
from parts that exist:

* 🟨 **Drift across many hosts.** What exists: `doctor diff` compares
  two environments, origin drift is CFD002, and `doctor drift` (N-17,
  1.9.0) reads two to 1024 reports, one a host, and says for each key the
  hosts do not all agree on which reports hold which value, the odd ones
  first; a secret is never shown, and the exit status says whether the set
  is the same. C-4a adds `--by-source` to compare
  source kinds and `--files-from` to read a list of reports.
  `configforge diff --all` (C-4b) does the same
  over N configuration files; ~~the Python binding~~
  (C-4c) is done, and with `--schema` it says
  which files hold a value the contract refuses and whether the key is
  secret (C-12, D-247).
* 🟨 **Market research before the next step.** Done on 2026-11-19 in
  [Market.md](Market.md): fields 1 (a diff that knows the contract) with
  3 (pull requests) and 5 (embedded configuration checked at build time)
  look open; structural diff and Kubernetes policy are crowded, so the
  project adds the contract and provenance to dyff, conftest and gitleaks
  rather than competing with them. Done on 2026-12-12 (G-10): every row
  read on the tool's own repository or vendor page, and confdiff's licence
  and features read in its repository; the two studies read in their
  papers; 3 marks remain unconfirmed, each with its reason. The question, as asked:
  who already sells what to these people, and where nobody does: configuration languages (Cue,
  KCL, Pkl), policy (OPA and conftest), diff tools (dyff, graphtage,
  difftastic), stores (Consul, AppConfig), and GitOps (Argo, Flux).
  Candidates for a field with no rival, to test against that list:
  a diff that knows the contract (units, ranges, secrets) and says why
  a value is what it is; and configuration for embedded firmware,
  checked at build time with its provenance.

### Considered, and decided against for now: a GitHub wiki

The documents live in `docs/`, are reviewed with the code, checked by
the gates (`gate.apiref`, the wording check) and published by the docs
workflow to GitHub Pages. A wiki is a second repository outside all of
that, and would drift from the code it describes. Questions go to
Discussions (Q&A).

### Considered, and decided against for now: TOON

TOON, Token-Oriented Object Notation (github.com/toon-format/toon, spec
v4.4, MIT), was weighed on 2026-11-06. Its own description answers it:
a compact encoding of the JSON data model, produced by programs from
JSON, suited to uniform arrays of objects and advised against for
deeply nested data, which is what configuration is. The reference is
TypeScript, there is no C implementation, and the spec calls itself an
idea in progress. As a configuration source it would be a reader to
keep for files nobody writes by hand; anyone who wants a report in it
can convert the report's JSON with the TOON CLI already.

Revisit if configuration files in TOON appear in the wild.

### Considered, and decided against for now: a jq-like query language

jq's lesson is one data model and small tools that compose over it. The
provenance report is already that model - JSON, with a published schema
- so jq itself answers questions about a configuration today, with no
code here; Doctor.md, section 7a, has the recipes, each run against a
real report. Writing a second query language inside the library would
be a parser to maintain for a question jq already answers, and a reason
to read *two* documents to use one tool. Keys are flat dotted paths, so
`upstream.1.host` already is the path syntax a selector would offer.

Keep jq for existing provenance reports. The
[query design proposal](research/query.md) asks a broader question: use
standard SQL to read native documents and databases in one query, without
a JSON export or a second query language in the core. It is research,
not a release card or a replacement for the Doctor recipes.

### Next after 1.8.0 (2026-11-24)

The eight items that would help users most, from the sections marked
"not yet cards", in this order. None needs a decision from the
maintainer; each is a card to write.

1. **Differential fuzzing against the other readers** (card N-12;
   Suggestions of 2026-11-17). Begun: YAML against libyaml (N-12,
   d8a0cfa); JSON, TOML, XML and CBOR remain. The libraries of P-1b are already built beside ours, so
   the same input can go to all of them; a disagreement is a bug in one
   of them, found before a user finds it.
2. **One diagnostic model: severity and weakness ids** (card N-13)
   (Suggestions of 2026-11-17). A-10 gave every refusal a place and a reason; the rest
   makes "the same bad input refused the same way in every format" a
   test that can be written.
3. **`configforge diff` with the contract** (People who change
   configuration). Arrays of tables (N-14) and one level of arrays of
   arrays (C-1a) are done, and so are units compared as
   values (`30s` is `30000ms`, C-1b) and the flags `out-of-range` and `secret` (C-3a); N-1, N-5 and N-8 did the scalar cases.
4. **A pull request that changes configuration, reviewed without a
   report** (People who change configuration). Done in 1.9.0 (card N-15):
   the comment lists the changed keys. Done with `schema:` (card C-3b): the
   contract read by `configforge diff` says which keys are out of range and
   which touch a secret.
5. **Mutation testing on the core and the readers** (Suggestions of
   2026-11-17). Coverage says a line ran, not that a wrong line fails a
   test; the score beside coverage shows where the tests are weak.
   Done in 2.1.0 (card L-11).
6. **`gate.misra` on the `misra` profile** (Critical-system standards).
   Done in 1.9.0 (card N-19): the addon runs on every commit in the
   `profiles (misra)` job, and a report the record lacks, or a record line
   that matches no report, fails it. What waits is the matrix of every
   rule, the public headers with no `backlog` line, and the compliance
   report.
7. **Drift across many hosts** (People who change configuration).
   Done in 1.9.0 (card N-17): `doctor drift` groups N reports by value, per
   key. C-4a adds source-kind comparison and
   report lists; `configforge diff --all` (C-4b)
   does it over N configuration files; ~~the Python binding~~
   (C-4c) is done.
8. **Git's `textconv` driver for configuration** (card N-16) (People who change
   configuration). N-3 gave the difftool for flat JSON; a driver makes
   `git diff` and `git log -p` show changes by value in every format.

* **A literal block scalar whose last line ends the input, "to decide"**
  (card K-8, its first part, stopped): clip at the
  end of input keeps no line feed since PR #50, as the card decided and as libyaml
  reads it, but yaml-test-suite's L24T/01 (`foo: |\n  x\n   `) is
  `"x\n \n"`, so `yaml-values` is 109/110, below its floor. Which reading
  the library follows goes to the maintainer. The other two differences
  (a block scalar's header at its key's column, a property glued to a flow
  indicator) keep their refusals with messages that say why (the card's other two
  parts, D-140). A lone CR inside a comment, once listed here, is closed by N-20:
  the comment skip ends it at LF or CR, and rows hold that.

After the features above (the maintainer, 2026-11-24):

* **The vector library carried further** (the maintainer, 2026-11-24: it
  can pay). P-2 (on its branch, waiting for 1.9.0) gives lanes a
  word-at-a-time backend; four of six operations won by 1.4 to 7 times on
  their own. How it ended (2.4.0): the readers' scans are word loops of
  their own, not lanes' (D-258), and SSE2 and NEON do not pay (D-169). As it was planned: P-3 puts those operations under the readers'
  own scans (JSON strings, YAML plain scalars, the UTF-8 check) and keeps
  each only where the readers' benchmark shows it; then a measured case
  for SSE2 and NEON backends (P-13, then P-17 behind `CF_WITH_SIMD`) behind the same `lanes_ops` table (both are
  the baseline of their targets, so no detection is needed there), which
  is the `CF_WITH_SIMD` decision listed below as the maintainer's. The
  numbers decide each step, as for P-4.
* 🟨 **Profiling after every benchmark, and the optimisations it points to.**
  A benchmark says how fast; a profile says where the time goes. Each
  weekly benchmark keeps a callgrind profile on the same documents
  (P-5), and a change is made only where the
  profile shows the cost and kept only if the benchmark shows the win (as
  P-4 found the wipe, not the allocator, was 70% of a small load). The
  profile is also read for the library's own faults: a cost that should
  not be there is a bug before it is an optimisation. The comparison reports
  size and per-byte outliers (P-6).
* 🟨 **The OpenSSF Scorecard score raised** (low priority). The weekly
  [Scorecard review](Scorecard.md) records each published check, the release
  workflow change and the settings that remain with the maintainer (P-14).

Left for the maintainer, because each needs a decision: OSS-Fuzz (an
application to Google), the evidence pack with each release (a release
step), ways to read (DOM, SAX, lazy, in-situ: a new public interface),
SIMD behind `CF_WITH_SIMD` (a new build option and its targets), and a
Go or .NET binding (a new binding).

### From the maintainer, 2026-11-26 (not yet cards)

* 🟩 **Reads and writes at the same time, guarded by choice** (D-186 to D-188,
  D-227: Y-2 to Y-5). A write checks that the file is what it read and
  is applied again when it is not; a read that a writer crossed is made again;
  and, as options the program asks for, an advisory lock on the file written
  (`flock`/`fcntl`, `LockFileEx`, or the program's own) and how long a write
  waits before it is `CF_E_BUSY`. A reload takes no lock.
* 🟩 **Compression** (the interfaces and their bound done: `lib/compress`,
  Y-15a, D-196, D-197; gzip and zstd read, Y-16, Y-17, D-198, D-199, and through the file, directory and image sources, Y-18, D-200, and in `configforge codec`, Y-19; the stream and the chain, Y-15b; written, Y-20, D-201; the flags in every binding). A document or an image read from, and written to,
  a compressed file (gzip, zstd), chosen by name or by magic bytes, as a
  byte layer under the codecs (D-221) so no reader changes; a new optional dependency
  each, behind its own build option. The library's own numbers first
  (Y-48); a zstd dictionary from a directory of files (Y-49); OpenZL as
  an optional backend, when asked ([Y-50-m](plan/Y-asked.md#y-50-m), parked).
* 🟩 **A configuration compiler** (`gen build`, D-205 to D-207: ranks, an image, a
  report, a written file or C, the open keys, defaults and secrets out, the manifest,
  every diagnostic at once, relations between keys). Not only merge, parse and convert,
  but compile: sources, contract and rules in, one checked artifact out,
  with what a compiler gives (a front end, an intermediate form, passes
  that check and fold, diagnostics with places, a target chosen). Not yet
  defined, and its competitors not yet known. What exists here to start
  from: the image format (docs/ImageFormat.md), a baked configuration
  read with no parser linked (D-104, layer 1), `configforge gen`. Research
  first: CUE, Jsonnet, Dhall, Nickel, Pkl, KCL, HCL with Terraform's
  planner, Nix, and what each compiles to.
* 🟩 **Threads and processes made easier.** Programs that read
  configuration will use threads and processes; to weigh what the library
  can give them: a configuration shared by many threads and swapped on
  reload without a lock on the read path, a child process handed the
  same configuration (an image in shared memory or a file descriptor),
  workers told of a reload. Research first: what other libraries and
  runtimes do (RCU-style swaps, Go's atomic.Value, Java's
  volatile-reference reload, systemd's socket and file-descriptor
  passing, nginx's master and workers).
  Built: Y-7 to Y-12 (D-190 to D-194); the reader handle (Y-11) and the
  shared image (Y-13-m) are later cards.

### After 2.7.0 (2026-12-25): the cards of 2.8.0

The order and its reasons are in [Layout](plan/Layout.md).

* ✅ **The codec tool reads by a schema**, `--schema` and `--message`
  (X-27).
* ✅ **TOML numbers of any length** (X-28).
* ✅ **Protocol Buffers extensions**, when asked (X-29).
* ✅ **`cf_field` with lists of values and the program's own check**
  (Y-57).
* ✅ **`cf_field` with a list of structs** (Y-58).
* ✅ **Lists in the C++ structs that `gen` writes**
  (Y-59a).
* ✅ **Lists in its Rust and Python structs**
  (Y-59b).
* ✅ **Arrays of tables from `gen build --target c`**
  (Y-60).
* ✅ **Arrays of tables in the draft of `gen schema --from`**
  (Y-61).
* ✅ **Doctor holds a report to a contract**
  (Y-62).
* ✅ **At most one of several keys** (Y-64).
* ✅ **An environment variable of a chosen name** (Y-63).
* ✅ **An include that may be absent, and one of several files**
  (Y-65).
* ✅ **A text in a contract has a format** (Y-66).
* ✅ **`$ref`, `uniqueItems` and `multipleOf` in a contract**
  (Y-67).
* ✅ **A contract for tables whose names the user picks**
  (Y-68).
* ✅ **Whole libraries compared** (P-18a,
  P-18b).

### After 2.8.0: what other libraries have (compared 2026-12-25; not yet cards)

Fifteen libraries were gone through feature by feature: libconfig, libucl,
libConfuse, toml++, glaze, Viper, koanf, figment, config-rs, clap, Dynaconf,
pydantic-settings, Hydra, Spring Boot, SmallRye Config, .NET's configuration,
node-convict and cosmiconfig. What the cards of 2.8.0 do not have is here, the most
useful first. Before P-19, since speed is measured last.

* ✅ **A map of structs in the program's own struct**, C and C++
  (Y-69).
* ✅ **The same in Go, Python, Rust and .NET, and in what `gen` writes**
  (Y-70).
* ✅ **A struct read under a prefix**: one table of fields for `cache.a` and
  `cache.b` (Y-71).
* ✅ **A part of a file as a source, and a file under a key**: `[tool.myapp]`
  of a shared file (Y-72).
* ✅ **A path relative to the file that gives it**
  (Y-73).
* ✅ **Positional arguments, `-vvv` and `-abc`** where the contract says which
  letters are flags (Y-74).
* ✅ **Subcommands**, each with its keys (Y-75).
* ✅ **A program's struct written back** (Y-76).
* ✅ **A search up to the project's root**, asked for by the program
  (cosmiconfig) (Y-77).
* ✅ **A fallback in a reference**, `${key:-value}` (SmallRye)
  (Y-78).
* ✅ **A function of the program's that decodes one value**, an encrypted one in a
  readable file (SmallRye) (Y-79).
* ✅ **A file chosen by a key's value**, `db = mysql` (Hydra's config groups)
  (Y-81).
* ✅ **Sections for one profile inside a file** (Spring, SmallRye)
  (Y-80).
* ✅ **Hidden keys and headings in the usage** (clap)
  (Y-82).
* ✅ **`null` as absence** for a key whose schema allows it: pydantic and serde write
  such documents (Y-83).
* ✅ **A table that may be null inside a list's table or under a name**, with required
  keys, and relations within such a table (Y-84).

### 2.11.0: the settings inside an HTML page (accepted by the maintainer, 2026-12-26; not yet a card)

A page is not a configuration: `<p>a <b>b</b></p>` is mixed content, which has no
key (D-23), so reading HTML as XML is read would refuse nearly every page. What a
page does carry is data for a program, and that is what is read:

* the JSON of `<script type="application/json">`, by the JSON reader;
* `<meta name="..." content="...">`, each value a text.

`.html` and `.htm` are one format, and it is read only. Nothing is fetched and no
script is run. The rest of the page is passed over, and only as much of HTML's
syntax is known as it takes to pass it safely: comments, quoted attributes, and
the elements whose content is text (`script`, `style`, `textarea`, `title`). A
tree of the page, HTML5's error recovery and writing are not part of it.

To settle in the card, with what is proposed: `meta` is a table of that name; a
script's data is under its `id`, and one script without an `id` is the top level;
two that give one key are an error. The hardest inputs to keep as tests: `</script>`
inside a JSON string, `<!--` inside a script, an attribute without quotes, a page
cut short. Speed is measured against a reader of HTML (lexbor, gumbo) that is asked
for the same two things.

### 2.11.0 and 2.12.0: between SQL and the documents (accepted by the maintainer, 2026-12-26; not yet cards)

SQL is a bridge and not one more document format: a document is a tree, SQL is
tables. `configforge query` (D-246) stays read-only, and no part of this writes to a
database.

**2.11.0, a result as a document.** `query --format` takes every format that is
written, not only `table`, `json` and `csv`, straight from the rows. A format with no
list at its top (TOML, XML) needs a name for it. A value that the format cannot hold,
such as NULL in TOML, is an error that names its row and column.

**2.12.0, a document as SQL.** `convert --to sql` writes a script of `CREATE TABLE`
and `INSERT` in one transaction, for `--dialect sqlite` or `postgres`; the reader of
it runs it, the tool does not. Two shapes:

* *records*: a list of tables is a table, one row an element;
* *nodes*: the `(path, type, value, present)` of `query`, which any document has and
  which gives the same document back.

Column types come from the contract when there is one, else from every value of the
column; a column of mixed types is an error. Names and values are always quoted by
the dialect's rule. `COPY` for PostgreSQL is a later step, for speed.

**How tables that are related, or not, stand in a document:**

| In SQL | In a document |
| --- | --- |
| tables with nothing between them | one key each at the top, each a list of records |
| one to one | a table inside the record |
| one to many, the many owned by the one | a list inside the record; in SQL a child table with the parent's key and the position |
| many to many, or a row that several share | each table its own list, and the key's value where it is referred to |

From SQL the flat form is the default: each table a list, a foreign key the plain
value it is. It loses nothing and holds cycles. Nesting is asked for by name, and only
for rows that one parent owns; a shared row is never written twice. From a document,
what is nested becomes a child table by itself, but a plain value that refers to
another list is a foreign key only where the user says so: nothing in the document
does. A record's key is the one the contract or the user names, else one is made and
is marked as made.

Not part of it: reading `.sql` files. Each database has its own dialect, so that is a
SQL engine; load the file into SQLite and ask `query`.

To settle in the cards: how the several tables of one document are named on the
command line, and how the made keys are marked so that the way back leaves them out.

## Open decisions

None. Two were decided on 2026-11-11:

* **Response files become opt-in.** `@file` arguments are expanded by
  default in `cf_app`, so an untrusted positional argument can inject
  configuration and probe for files. Decided: a program asks for them.
  Built in 1.5.0 (D-79): `cf_builder_response_files`.
* **Repository settings.** Dependabot alerts, secret scanning and its
  push protection are on, since 2026-11-11.

The last decision before these, arrays in INI, was made on 2026-11-05:
C style; the plan above, item 4.
