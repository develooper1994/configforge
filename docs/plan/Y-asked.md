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
  * New options, all ON: `CF_WITH_ENV` (`sources/env.c`), `CF_WITH_CLI` (`sources/cli.c`, `core/command.c`), `CF_WITH_SECRETS` (`bridge/secrets.c`), `CF_WITH_REGISTRY` (`bridge/registry.c`), `CF_WITH_SEARCH` (`sources/appfiles.c`, `sources/search.c`). `DIR`, `DOTENV`, `SQLITE`, `PREFERENCES` and `IMAGE` have theirs. Memory and the defaults are always there: a configuration is made of them.
  * Off is as everywhere else: the functions stay, so a program links, and each fails with the name of its option.
  * `CF_SOURCES` follows D-342 in every rule: a list of names, `all` and `none`, what is not named is off, and an unknown name or a contradiction is a configure error.
  * `bridge/file.c`, the largest, is looked at last: what else stands on it is measured before it gets an option, and it stays as it is if `DIR`, include and live cannot do without it.
* **files**: `cmake/ConfigForgeOptions.cmake`, `cmake/ConfigForgeProfile.cmake`, `cmake/profiles/*.cmake`, `lib/config/CMakeLists.txt` and the sources above, `tests/matrix/`, the tools and the bindings that call them.
* **steps**:
  1. A matrix test, `matrix.sources`, that turns each one off alone, builds, runs the unit tests and sees the refusal name its option. See it fail.
  2. One option at a time, smallest first: `ENV`, `REGISTRY`, `SECRETS`, `SEARCH`, `CLI`; a commit each.
  3. `CF_SOURCES`, by the table and the code of `CF_FORMATS`.
  4. `file.c`: measure, decide, write the decision.
  5. The profiles, the sizes tables, `docs/Build.md`, `docs/Guide.md`, the decision D-343.
* **accept**: `matrix.sources` and `matrix.families` pass; the default build's symbols and size are as before; `embedded-*` are smaller.
* **stop if**: an option needs a second copy of code to stay off.
* **docs**: `CHANGELOG.md`, `docs/Build.md`, `docs/Guide.md`, `docs/Decisions.md`.
* **notes**: objects of a MinSizeRel build on x86-64: command line and commands 7.1 KB, search 5.6, secrets 2.4, registry 2.1, environment 1.1; `file.c` 16.2.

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
