# Contributing

The way into this repository for anyone continuing the work, on any
machine. Read this first, then follow the links; nothing here repeats
what a linked document already says. One rule stands above the others:
**a claim the build does not check is a claim that decays** - so most of
what follows is a check rather than a request.

## What this is

ConfigForge is a configuration library for C (C89, with one C++ header from C++98 to C++23)
whose one distinguishing promise is that every value can answer **why it
is what it is**: which source won, which lost, and where each was set.
ConfigForge Doctor (`tools/doctor`) reads the provenance reports the
library writes and finds configuration mistakes before deployment.

If a change makes a value harder to explain, it is the wrong change.

## Where things are

Start with the [component map](docs/Components.md) for public CMake targets,
standalone tests, and where to place component-specific documents.

| Path | What | Read |
| ---- | ---- | ---- |
| `lib/<component>/` | one directory a component (D-100), each with `include/configforge/` (its public headers), `src/` and a build file; `configforge.h` is the facade | the header comments are the API reference; `docs/API.md` collects them; `docs/Architecture.md` says what each holds |
| `lib/port`, `numeric`, `base`, `text`, `platform` | the compiler's door, numbers, value model, error and allocation, the text the readers share (UTF-8, a hex digit, a table's hash), and the only code that knows the operating system | |
| `lib/serialize` | blob, sink, and the INI, JSON, TOML, YAML, XML and properties codecs | |
| `lib/config/src` | `core` (key space, definitions, validation, `cf_config`), `sources` (defaults, memory, environment, command line, compatibility shims, entries, snapshots), `bridge` (file, `.env`, drop-in directory, image, emit, flatten, registry, secrets, store), `diag` (`explain()`, provenance report, Report Replay, diff) | |
| `lib/cxx` | `configforge.hpp` | |
| `doctor` | the library of Doctor's rules, `cf_doctor.h` | `docs/Doctor.md` |
| `tools/doctor` | the Doctor CLI and its adapters | `docs/Doctor.md` |
| `lib/<component>/tests` | one C program per area, in the lowest component that holds every `configforge/` header it includes (port, numeric, base, text, platform, serialize, config, cxx; a C++ test is cxx's); also the best usage examples | |
| `tests/support` | the helpers every test program shares (`cf_test.h`, `cf_fixture.h`, `cf_kv_codec.h`) and the test data | |
| `tests/doctor` | Doctor's fixtures and CLI tests | |
| `examples/c`, `examples/cpp`, `examples/rust` | programs the README, `docs/Guide.md` and `docs/AI.md` quote, one directory a language, run by the suite and checked for their output (`expect.cmake`) | `docs/Guide.md` |
| `bindings/rust`, `bindings/python` | the Rust crate (`build.rs` builds the library) and the Python package (ctypes over a shared build), each with its own tests; the root `pyproject.toml` includes native sources in Python distributions | `docs/Guide.md`, section 13 |
| `cmake/`, `cmake/gates/` | build modules, and the gates that enforce the design | `docs/Architecture.md` |
| `bench/` | the benchmark, built with `-DCF_BUILD_BENCH=ON`: timings at 100 to 20,000 keys, the place an optimisation starts | `docs/Maintaining.md`, "Measured" |
| `scripts/` | verify, format, stack, apiref, amalgamate, version, buildid, proofs, the text and format checks, the local release, `buildenv/` | `scripts/README.md` |
| `conanfile.py`, `packaging/` | the Conan recipe and its test package; the vcpkg overlay port | docs/Build.md, "From a package manager" |

The documents, and what each is for:

* `docs/Architecture.md` - the layers, the rules between them, and
  **recipes**: adding a format, a source, a definition attribute, a
  Doctor rule, a platform capability.
* `docs/Conventions.md` - house style, memory rules, the forbidden list,
  what a good test looks like. Rules marked **[gate]** are enforced.
* `docs/Decisions.md` - every design decision with the options weighed.
  Check it before changing behaviour; add an entry when you decide one.
* `docs/Design.md` - the full specification.
* `docs/Doctor.md` - the rule catalogue and Doctor's design.
* `docs/Dependencies.md` - every dependency and licence; the build
  generates an SPDX SBOM to match.
* `docs/Safety.md` - what is guaranteed about memory and threads, what
  holds each guarantee, and what is not yet proven.
* `docs/Maintaining.md` - what the code does not say: how the work is
  done here, where it stands, and what each machine needs. Read it
  second.
* `docs/Roadmap.md` - **the state of the work**: what is next, what is
  known to be wrong, and the ideas not yet built. Update it in the same
  commit as the work.
* `CHANGELOG.md` - what changed, and why it mattered.

## Build, test, verify - on any OS

CMake is the only tool every step needs; each script is `cmake -P`, so it
runs wherever the build does.

```sh
cmake --preset default && cmake --build --preset default && ctest --preset default
cmake -P scripts/prestage.cmake                     # before staging: format, API.md, text, analyze
cmake -P scripts/format.cmake                       # format and lint what changed
cmake -DSOURCE=index -DTIER=1 -DJOBS=2 -P scripts/verify.cmake   # every commit: GCC presets and Clang
cmake -DSOURCE=index -DTIER=2 -DJOBS=2 -P scripts/verify.cmake   # before a release: every extra step
```

`verify.cmake` runs five presets (default, sanitize, portable, minimal,
analyze) and stops at the first failure with that step's output. Use
`-DMODE=quick` for the default preset alone. The tiers (D-50): tier 1 -
GCC, Clang, and MSVC's quick run on Windows - for every commit, started
together on both systems; tier 2 before a release. Ninja and ccache
make a rerun cost what changed. Use `-DJOBS` - five
unbounded parallel builds have filled a workstation's memory.

The environment is one command, run again whenever it changes:

```sh
sh scripts/buildenv/dev-setup.sh            # Linux (apt) or macOS (Homebrew); else a container
pwsh scripts/buildenv/dev-setup.ps1 -WslDir D:\cf-wsl   # Windows: MSVC and tools, and the WSL side
```

Each takes `--check` (`-Check`) to name every tool and the step it
serves, changing nothing. The list itself is `scripts/buildenv/setup.sh`,
the same for CI, the container (`Containerfile`) and the WSL
distribution (`wsl-distro.ps1`). `freebsd.sh`, run inside it, is the
real kqueue for a machine with no Mac. `scripts/README.md` has the
commands.

## How work is done here

1. **One verified unit per commit.** A unit is a thing that is true on
   its own. Batch related corrections before running their focused
   tests; do not rerun the full matrix after each small edit. Run the
   complete verification once the unit is ready. Format, then stage it (formatting after staging verifies
   the unformatted copy), then `verify.cmake -DSOURCE=index -DTIER=1`,
   and commit only on "all green". Never decide from `grep` on the output;
   the exit code is the answer (Conventions.md says why).
2. **Code and documents change together.** A behaviour change updates
   the header comment (then `cmake -P scripts/format.cmake`, which
   writes `docs/API.md` after the layout that moves its line links, or
   `gate.apiref` fails; a new or removed `CF_API` function also goes in
   `cmake/configforge.symbols`, or one declared under `CF_INTERNAL_API` in
   `cmake/configforge.internal.symbols`, or `gate.abi` fails), the relevant
   `docs/` page, `CHANGELOG.md` and,
   where it is a decision, `docs/Decisions.md` - in the same commit.
   Where a claim can be checked, add a gate rather than a sentence.
3. **Prove a test can fail.** Disable the behaviour by returning early
   (not by deleting a call, which breaks the build and leaves a stale
   binary passing), confirm the test fails, restore.
4. **Commit messages are prose.** The title says what is now true; the
   body says why, what was rejected, and what was found on the way.
   Read `git log` for the register.
5. **Branches for risky work**, merged back to `main` when verified.
6. **A release** is `cmake -DTO=x.y.z -P scripts/release/version.cmake` (the
   version is written once, in `cf_version.h`), the CHANGELOG heading
   dated, and the tag `vX.Y.Z` pushed; the release workflow does the
   rest and refuses a tag that disagrees. The next version is opened
   once per milestone, by the first card that needs a CHANGELOG entry,
   not after each release (`docs/Maintaining.md`, "Versions").

## The test policy

Every change that adds or changes behaviour adds or changes an automated
test in the same commit, and that test runs in `ctest`, which CI runs on
every pull request on Linux, macOS and Windows.

* **New functionality** (a function, an option, a format, a tool's
  command) comes with tests of what it does and of what it refuses:
  each refusal's message and reason, and its place where it has one.
* **A bug fix** comes with a test that fails on the code before the fix
  and passes after it.
* **The test is seen to fail** before the change is called done, as step
  3 above says. A test that cannot fail is not counted.
* **A reader of untrusted bytes** is also fuzzed: its seed goes into
  `tests/fuzz` and `test_fuzz.c`, and a libFuzzer target into
  `tests/fuzz/libfuzzer.c`.
* **The pull request says what was tested and how**, and what was not
  run, with the reason (a platform or a tool that was not at hand).

A pull request without its tests is not merged; one whose tests fail in
CI is fixed before it is reviewed.

## Things that have bitten, so they need not again

* **MSVC has no C89 mode.** The GCC-style gates (headers, amalgamation,
  install, interface) are not registered under MSVC; the library and
  tests are built at `/W4 /WX` there instead.
* **On Windows `cf_app` and `cf_cli_args` read the process's real
  command line** (for UTF-8), not the argv you pass. A test that invents
  an argv must build with `cf_builder_cli`.
* **MSVC's Release build sees what Debug does not.** It folds a
  constant `0.0` and refuses the division by it (C4723); a test that
  wants infinity divides by a `volatile` zero. The Windows verify is
  Debug, so the release build (`scripts/release/release_local.ps1`) is where this shows:
  run it before pushing a tag.
* **Multi-config generators** (Visual Studio) need `-C Debug` for ctest
  and `--config Debug` for builds; the presets name their configuration.
* **`cmake -P` scripts start with every policy unset.** Begin each with
  `cmake_minimum_required(VERSION 3.10)`, or `IN_LIST` and friends work
  on CMake 4 and fail on 3.28.
* **clang-format 18 (CI) and newer versions disagree** on a few layouts.
  Write code that neither touches: a typedef for a pointer to an array,
  a function for a two-line shift-and-or, `clang-format off` around a
  brace initialiser in a macro.
* **C90 caps string literals at 509 characters.** Split long usage text
  across several `fputs` calls.
* **`-Wconversion` and the ternary:** `'_'` is an `int` in C, so cast
  the whole `?:`, not one arm.
* **The stack budget is 2048 bytes per function** in the library
  (`-Wstack-usage`); buffers over a kilobyte in tests are `static`.
  Inlining adds frames up: a function called once is inlined whole, and
  a dozen of them called in a row from one place can exceed the budget
  at `-O3` on one compiler and not another. Call such a list through a
  table (Doctor's rules are the example).
* **A test that watches files runs in its own `WORKING_DIRECTORY`**:
  every other test writes into the shared one, which is exactly what a
  watcher sees.
* **libkqueue is not a real kqueue.** It does not report a directory
  created inside a watched one, and its descriptor cannot be polled.
  `scripts/buildenv/freebsd.sh` is the check on FreeBSD's real one, and
  the macOS CI job on Darwin's.
* **gcc `-fanalyzer`, cppcheck and clang-tidy each find different
  things**, and each found a real one here. Fix the code, not the tool;
  suppress only with a comment saying why the finding is wrong.
* **A round trip is the test that finds ordering bugs.** The TOML
  round trip found the emitter writing arrays after tables; the INI one
  had found root keys landing in the last section. A new writer gets a
  round trip that prints both sides when they differ.
* **Code-page tests need characters the machine's code page lacks.** A
  Windows machine on code page 1254 spells Turkish letters, so a test
  using only those passes against code-page functions too.
* **`__GNUC__` does not mean GCC.** pcc defines it as 4 and has none of
  GCC's builtins. Test `CF_GNUC` (`cf_port.h`), which is 0 there.
* **pcc's lexer reads `"\\u"` as a universal character name**; split
  such a literal after the backslash (`"\\" "u..."`). It does so in a
  comment too, and refuses one that is not a valid character - `\uXXXX`
  in prose, a short `\u12`, a surrogate half - so describe the escape
  in words there. tcc puts `const`
  data in `.data`. `EXTRA=compilers` is the check for all of this.
* **A `static` name is unique across the whole library**, not just its
  file: the amalgamation puts every `.c` in one translation unit, so two
  files each with a `static source_name` compile everywhere except
  there. Prefix a file's statics with its own name (`diff_`, `schema_`).
* **For anyone editing through a script or a shell:** a heredoc or a quoted
  string can lose backslashes on the way, which turns `'\0'` into a NUL
  byte and `\n` into a line break in C source. Write the new text to a
  file and patch from the file, then check the result byte for byte;
  `gate.text` refuses a NUL byte or a carriage return in any tracked
  text file, so the worst of it cannot be committed.
* **MSVC checks no stack budget, and Debug inlines nothing.** A frame
  that breaks the budget can pass Windows and Debug and fail an
  optimised GCC build; the `portable` (`-O2`) and `minimal` (`-Os`)
  presets are the check. Verify on Linux before merging anything that
  adds a buffer.
* **Under WSL, verify off `/mnt/c`**: `-DWORK=$HOME/cfv`. That
  filesystem has no inotify and no Unix permissions, so `test_watch`
  and Doctor's permission rule fail there for reasons not in the code.
* **32 bits is a different machine.** A count from a file times a
  record size wraps a 32-bit `size_t` (an image read past its end on
  i386, armv7 and wasm32, never on 64-bit), and a 64-bit literal is a
  `long long` where `long` is 32 bits, which C89 has not. Check a count
  against the limit before multiplying, and write 64-bit constants as
  two 32-bit halves. `verify -DEXTRA=wasm` is the 32-bit target.
* **A lock made of one counter livelocks.** Increment, and give the
  step back unless you got 1: under contention every thread can do that
  forever. Build locks as tickets (`cf_live`'s). And a compiler with no
  atomics (tcc, pcc) builds only `CF_SINGLE_THREADED`; `cf_port.h`
  refuses it otherwise.
* **A single-threaded build compiles the atomics out.** The `portable`
  preset is `CF_SINGLE_THREADED`, so a test that starts threads must
  skip there (`!defined(CF_SINGLE_THREADED)`); `test_live`'s spun
  forever on a lock that was no longer atomic.
* **`git mv` stages.** Moving a file in the middle of a unit puts the
  move in the index; `verify -DSOURCE=index` then verifies half of the
  next unit. Move with the unit that owns it.
* **The C++ header is checked under every standard** (`gate.headers`,
  98 to 23). It once compiled only as C++98: on LP64, C++11 makes
  `cf_i64` `long`, and two explicit specializations became one.
* **Every `wsl` call writes WSLg traces to C:** (`%TEMP%\DiagOutputDir`),
  gigabytes a day under load. Batch a unit's checks into one script.
* **Watch the disk on a long day of builds.** Each preset is a full build;
  `verify.cmake` removes its staged copy on success, and `build-*`
  directories are disposable and in `.gitignore`.

## Reporting a bug

An issue with the smallest configuration that shows it and
the output of `explain()` for the key is the most useful thing you can
send.
Security reports go privately, as [`SECURITY.md`](SECURITY.md) describes.
A question, or an idea not yet a request, goes to
[Discussions](https://github.com/develooper1994/configforge/discussions)
(Q&A, Ideas); each release is announced there, under Announcements.

## Extending it

The recipes in `docs/Architecture.md` cover formats, sources, definition
attributes, Doctor rules and platform capabilities. Two more, from work
done since:

* **A Doctor adapter** (`tools/doctor/git.c` is the model): read an
  ecosystem's own origin data, build a `cf_keyspace` and a source list,
  and write the report with `cf_report_write` - never by hand, so it
  cannot drift from the schema. Do not reimplement anybody's precedence
  rules (Doctor.md, section 12).
* **A codec in the program, not the library**: `lib/config/tests/test_codec.c`
  is the model - a `cf_codec` whose `decode` drives `cf_doc_sink`,
  handed to `cf_builder_file_codec`.
* **An optional part** (D-38): a name in `CF_FEATURES`
  (`cmake/ConfigForgeOptions.cmake`), a default in both copies of
  `cf_build_options.h`, the work under `#if CF_WITH_X` with a stub that
  fails by name, a string in `cf_has_feature`'s list, and both
  directions in `lib/config/tests/test_features.c`.
* **A gate**: a `cmake -P` script in `cmake/gates/`, registered in
  `cmake/ConfigForgeGates.cmake`, that fails with `VIOLATION:` lines
  naming what is wrong. Prove it by breaking the thing it guards.

## Safety

Nothing that builds, tests or verifies uses the network: `verify`,
`format`, the gates and the build download nothing. The exceptions are
named and only run when asked for: the scripts in `scripts/buildenv`
that make an environment, `scripts/release/release_local.sh` (the alpine image
and musl's licence, as the release workflow takes them), which download from the
projects that publish the thing and check what they download against
its published checksum or signature, and CI's actions and package
installs. All are
listed in `docs/Dependencies.md`.

Python source-package builds are explicit packaging operations, not
part of the normal CMake build: pip/build may fetch their declared
build tools from PyPI. Install those tools first and use
`python -m build --no-isolation` for an offline package check.
The Rust crate builds with cargo alone (D-70); its one build
dependency, `cc`, comes from crates.io pinned with its checksum in
`Cargo.lock`, so cargo runs with `--locked`, and `--offline` once it is
in cargo's cache.
The optional documentation environment installs its declared tools from
PyPI too; `mkdocs build` itself works offline.

## Licence

Contributions are accepted under the project's licence, zlib (see
[`LICENSE`](LICENSE) and D-36 in `docs/Decisions.md`).
