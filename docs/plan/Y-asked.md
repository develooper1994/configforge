# Y - what the maintainer asked for

Cards from the maintainer's ideas. The finished ones are in [Done.md](Done.md),
their decisions in [Decisions](../Decisions.md), and the research behind them in
`docs/research/`.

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

<a id="y-67"></a>
## Y-67 - `$ref`, `uniqueItems` and `multipleOf` in a contract

* **id**: Y-67
* **goal**: a schema that names a part of itself is read, and a list without a value twice and a number in steps can be asked for.
* **why**: Schemas written by hand and by pydantic or schemars put every nested struct under `$defs`, and are refused today by the first `$ref`.
* **needs**: nothing
* **size**: medium
* **version**: 2.8.0
* **status**: done (59dfa4ea)
* **decided**:
  * D-289. `$ref` takes `#/$defs/<name>`, `#/definitions/<name>` and any JSON Pointer in the same document; another document is refused by name, since a contract opens no other file. The words beside it apply too, as in 2020-12, and one that says another thing than the part it names is refused.
  * What is read is the part in the place of the reference. A reference to itself, by any way, is refused with its path: a contract of a tree has no end. 4 MiB brought by references from one document at most, so that references of references cannot make more.
  * `uniqueItems: true` is a flag of a list, `CF_UNIQUE`; the second of the two equal ones is named. `multipleOf` is `step` of an int, 1 and more; one of a real is refused, since 0.1 has no exact value.
  * Written by `cf_schema_write` as they are read; references are not written, for the definitions do not hold where they came from.
* **files**: `lib/config/src/bridge/schema.c`, `lib/config/include/configforge/cf_define.h`, `lib/config/src/core/validate.c`, `lib/cxx/`, `tests/unit/`; last the pages.
* **steps**:
  1. Tests that fail: a part used twice, in a list, a chain, a cycle, a pointer to nothing, one with escapes, another document, a billion laughs; schemas that pydantic and schemars wrote.
  2. The reader; the two words, there and back.
  3. A fuzz run of the schema reader. The pages.
* **accept**: `unit.test_schema`, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a schema without a reference takes longer to read.
* **docs**: `docs/decisions/D-289.md` and its row; `CHANGELOG.md` "### Added"; `docs/Guide.md`; `docs/Roadmap.md`.

<a id="y-68"></a>
## Y-68 - A contract for tables whose names the user picks

* **id**: Y-68
* **goal**: `server.<name>.host` defines a member of every table under `server`, and `labels.<name>` every value under `labels`.
* **why**: D-270 has it for the tables of a list. A file as often names them: `[server.alpha]`, `[server.beta]`. Such a prefix must be left open today, where no name, type or default is looked at. Viper, figment, Spring and pydantic fill a map of structs.
* **needs**: nothing
* **size**: large
* **version**: 2.8.0
* **status**: done (b91b82c3)
* **decided**:
  * D-290. A segment of a definition's key in angle brackets stands for one name: `<name>`, `<host>`, any word of `[a-z0-9_]`, which the usage and the manual page then show. All definitions under one map write the same word.
  * It is found by the key: `cf_defset_find` of `server.alpha.port` is the definition of `server.<name>.port`, and every rule and message is the one that any key has, with the key as given.
  * What there is decides: a default is given to each table that some source has a member of, and a required member is asked for in each. A map that nobody gives has nothing to ask.
  * Tables of two sources with one name are one table, member by member, as any keys are: a name says which is which, where an index does not. So there is no length and no owner, which is the difference from D-270.
  * A name is one segment. A definition beside the names (`server.default.port`) is refused, as beside a list's tables. A map in a list's table and a list in a map's table are allowed.
  * `labels.<name>`, at the end of a key, is a value of each name; it has no default and is not required, for no name is known that lacks it.
  * Found in the work: a value that a policy refuses, or one of a list that is replaced, makes no name.
  * In a schema it is `additionalProperties` with a schema in it, read and written; `x-name` keeps the word.
  * The generators show one table, commented out, as for a list's. A program's struct for it is Y-69.
  * In a build without `CF_WITH_MEMBERS` it is refused as `*` is.
* **files**: `lib/config/src/core/members.c`, `lib/config/src/core/define.c`, `lib/config/src/bridge/schema.c`, `lib/config/src/diag/`, `tools/gen/`, `tests/unit/`; last the pages.
* **steps**:
  1. Tests that fail: two tables in two sources, a default, a required member, a mistyped member, a secret, a policy, a map in a list and the other way, a digit as a name, `labels`, the environment and the command line, a refused neighbour, the schema there and back.
  2. Finding, defining, applying; the schema; the usage and the generators.
  3. Instructions of a load with neither, and of one with 10,000 tables. The pages.
* **accept**: `unit.test_members`, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a contract with neither a list's tables nor a map takes more instructions than before.
* **docs**: `docs/decisions/D-290.md` and its row; `CHANGELOG.md` "### Added"; `docs/Guide.md`; `docs/Roadmap.md`.
