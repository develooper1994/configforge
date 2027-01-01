# Y - what the maintainer asked for

Cards from the maintainer's ideas. The finished ones are in [Done.md](Done.md),
their decisions in [Decisions](../Decisions.md), and the research behind them in
`docs/research/`.

<a id="y-85"></a>
## Y-85 - An option for every source, and `CF_SOURCES`

* **id**: Y-85
* **goal**: a build leaves out any source that its program does not read, each by its own `CF_WITH_` option, and `-DCF_SOURCES=file,env` says the whole choice in one list, as `CF_FORMATS` does (D-342).
* **why**: the maintainer, 2027-01-01: "every source should be one that can be turned off and on when compiling". A small device saves the code, and a program that never reads the environment cannot be changed through it.
* **needs**: nothing
* **size**: large
* **version**: 2.18.0
* **status**: open
* **decided**:
  * New options, all ON: `CF_WITH_ENV` (`sources/env.c`), `CF_WITH_CLI` (`sources/cli.c`; `core/command.c` stays, its commands are the contract's), `CF_WITH_SECRETS` (`bridge/secrets.c`), `CF_WITH_REGISTRY` (`bridge/registry.c`), `CF_WITH_SEARCH` (`sources/appfiles.c`, `sources/search.c`). `DIR`, `DOTENV`, `SQLITE`, `PREFERENCES` and `IMAGE` have theirs. Memory and the defaults are always there: a configuration is made of them.
  * Off is as everywhere else: the functions stay, so a program links, and each fails with the name of its option.
  * `CF_SOURCES` follows D-342 in every rule: a list of names, `all` and `none`, what is not named is off, and an unknown name or a contradiction is a configure error.
  * `bridge/file.c`, the largest, is looked at last: what else stands on it is measured before it gets an option, and it stays as it is if `DIR`, include and live cannot do without it.
* **files**: `cmake/ConfigForgeOptions.cmake`, `cmake/ConfigForgeProfile.cmake`, `cmake/profiles/*.cmake`, `lib/config/CMakeLists.txt` and the sources above, `tests/matrix/`, the tools and the bindings that call them.
* **steps**:
  1. A matrix test, `matrix.without_<source>`, that turns one off alone, builds, runs a program against the installed library and sees the refusal name its option. See it fail.
  2. One option at a time, smallest first: `ENV`, `REGISTRY`, `SECRETS`, `SEARCH`, `CLI`; a commit each.
  3. `CF_SOURCES`, by the table and the code of `CF_FORMATS`.
  4. `file.c`: measure, decide, write the decision.
  5. The profiles, the sizes tables, `docs/Build.md`, `docs/Guide.md`, the decision D-343.
* **accept**: `matrix.without_*` and `matrix.families` pass; the default build's symbols and size are as before; `embedded-*` are smaller.
* **stop if**: an option needs a second copy of code to stay off.
* **docs**: `CHANGELOG.md`, `docs/Build.md`, `docs/Guide.md`, `docs/Decisions.md`.
* **notes**: objects of a MinSizeRel build on x86-64: command line and commands 7.1 KB, search 5.6, secrets 2.4, registry 2.1, environment 1.1; `file.c` 16.2.

<a id="y-86"></a>
## Y-86 - The programs are users of the SDK

* **id**: Y-86
* **goal**: every program of `tools/` is built from the public headers and an installed library alone, as a program of anybody else is.
* **why**: the maintainer, 2027-01-01: "The SDK and the applications should be separate. An application is a user of the SDK, and the SDK is the most capable of them." Today each of the six is compiled with `CF_INTERNAL_API`, so a program can do what a user of the SDK cannot.
* **needs**: nothing
* **size**: large
* **version**: 2.18.0
* **status**: open
* **decided**:
  * What a program needs and only the internal tier has is decided function by function: another public function does it, or it becomes public with its documentation, its test and its place in the bindings, or the program writes it itself. The default is the first.
  * A rule that is useful to others moves from a program into the library, not the other way round.
  * `tools/` configures by itself too: `cmake -S tools -DCMAKE_PREFIX_PATH=<install>` finds the library with `find_package(ConfigForge)`. Inside the repository it goes on as now.
  * The programs stay in this repository, with `CF_TOOLS` (D-344).
* **files**: `tools/CMakeLists.txt`, `tools/*/CMakeLists.txt`, the sources that fail to compile without the internal tier, `lib/*/include/`.
* **steps**:
  1. Compile each program without `CF_INTERNAL_API` and write the list of what is missing into the notes. That is the test that fails first.
  2. One program at a time, the one with the shortest list first; a commit each.
  3. A test, `tools.apart`: install the library, then configure and build `tools/` against the installation.
  4. A gate that refuses `CF_INTERNAL_API` and a private header under `tools/`.
* **accept**: `tools.apart` and the gate pass; the programs answer as before, by their own tests.
* **stop if**: a function would have to be public that exposes a structure of the library: report it.
* **docs**: `CHANGELOG.md`, `docs/Tools.md`, `docs/Design.md`, `docs/Decisions.md`.
* **notes**: empty.

<a id="y-87"></a>
## Y-87 - Configuring and compiling take less time

* **id**: Y-87
* **goal**: a first configure, a full build and a build after one edited file are each measured, and the largest parts of each are made smaller.
* **why**: the maintainer, 2027-01-01: "work on CMake and on the compile time".
* **needs**: nothing
* **size**: medium
* **version**: 2.18.0
* **status**: open
* **decided**:
  * Measured before anything is changed: `cmake --profiling-output`, `ninja -d stats` with the build log, and `-ftime-report` of the slowest files; the numbers go into the notes.
  * Nothing that a build checks is taken out to make it faster. A check that only the tests need runs when `CF_BUILD_TESTING` is on.
  * `libconfigforge` compiles again every source that `configforge_serialize` compiles (D-90). Whether one compile can serve both is looked at first, since it may be the largest part.
* **files**: `CMakeLists.txt`, `cmake/*.cmake`, `lib/CMakeLists.txt`.
* **steps**:
  1. Measure, and write the table into the notes.
  2. Take the largest item that is not needed; measure again; a commit each.
  3. `docs/Build.md` says which options make a build quick.
* **accept**: the three times are lower and in the notes, before and after; the library has the same symbols and size.
* **stop if**: a gain needs a compiler or a generator that the project does not ask for now.
* **docs**: `CHANGELOG.md`, `docs/Build.md`.
* **notes**: empty.

<a id="y-88"></a>
## Y-88 - Rounds of shared code and speed

* **id**: Y-88
* **goal**: at least three rounds, each of which finds code that several formats have a copy of, makes it one, and closes one gap to a rival.
* **why**: the maintainer, 2027-01-01: "look for shared code and for optimizations, several times over; learn from the rivals while optimizing". One loop that serves many formats is made fast once.
* **needs**: Y-85, Y-86
* **size**: large
* **version**: 2.18.0
* **status**: open
* **decided**:
  * A round is: list the copies, by reading the readers and the writers side by side and by the profile; make one of them; measure every format it touches, in time and in instructions, with GCC and Clang; keep it only if no document gets slower beyond the noise.
  * The gap is the largest in the comparison (`scripts/bench/compare.py`), and the first step is to read how the rival does it, with its licence respected.
  * Readers come before writers.
* **files**: `lib/serialize/src/`, `lib/text/src/`, `lib/numeric/src/`.
* **steps**:
  1. Round 1, round 2, round 3: each with its table in the notes and its own commit.
  2. Old and new are held against each other on random and broken documents after each round.
* **accept**: the notes have three tables; no cell of the comparison is slower than in 2.17.0.
* **stop if**: a change makes a reader accept or refuse something else than before.
* **docs**: `CHANGELOG.md`, `docs/Performance.md`.
* **notes**: empty.

<a id="y-50-m"></a>
## Y-50-m - OpenZL as an optional backend, `CF_WITH_OPENZL` (parked)

* **id**: Y-50-m
* **goal**: with `-DCF_WITH_OPENZL=ON` a program can pack and unpack a large binary payload that has a layout (a TLV file, an image of numbers) with OpenZL through the same `cf_packer` and `cf_unpacker` interfaces as gzip and zstd.
* **why**: `docs/research/compression.md` section 8.1 and section 8.5 item 7: format-aware compression for large binary payloads, behind an OFF option, "revisit when it tags a 1.0 or states a format guarantee, and when a user has such data. No card now".
* **needs**: Y-15a
* **size**: medium
* **version**: 2.4.0
* **status**: parked: when asked
* **decided**:
  * Not before a user has such data and OpenZL has a stable release or a written format guarantee (the research's condition). Never the format of a file the library promises to keep readable. OFF by default and in every profile.
  * Shape, when the card opens: a backend in `lib/compress/src/` wired as Y-16 wires `CF_WITH_ZLIB` and Y-17 `CF_WITH_ZSTD`, with a fuzz target and a floor on the library's version.
  * **TO DECIDE (maintainer)**: when to open it; whether OpenZL is told the layout from a `cf_tlv_layout` or reads a payload it is given trained.
* **files**: none now; known so far: `lib/compress/src/` (a new file), `lib/compress/CMakeLists.txt`, `cmake/ConfigForgeOptions.cmake`, `docs/Dependencies.md`.
* **steps**: written when the card opens.
* **accept**: written when the card opens.
* **stop if**: OpenZL has no release a distribution carries and no format guarantee (leave it parked).
* **docs**: `CHANGELOG.md`, `docs/Dependencies.md`, `docs/Decisions.md`.
* **notes**: empty.

---
