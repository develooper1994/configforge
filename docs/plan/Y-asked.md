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

<a id="y-69"></a>
## Y-69 - A map of structs in a program's own struct, C and C++

* **id**: Y-69
* **goal**: `[server.alpha]` and `[server.beta]` fill an array of structs in C, each with its name, and a `std::map` in C++.
* **why**: D-290 holds such tables to a contract, but a program still walks them key by key. pydantic, serde, glaze and Viper fill a map of structs.
* **needs**: Y-68
* **size**: medium
* **version**: 2.9.0
* **status**: done (b99edd8d)
* **decided**:
  * D-291. In C the entry is the list's, with a key that ends in `<name>`; a `CF_FIELD_NAME` in its table takes the name. A field of the key `""` is the value of `labels.<name>`.
  * More names than the array holds, and a name longer than its member, are refused with their place.
  * In C++ a map from `std::string`, of a struct or of values, known by its member types.
  * Go, Python, Rust, .NET and what `gen` writes are Y-70.
* **files**: `lib/config/include/configforge/cf_fields.h`, `lib/config/src/core/fields.c`, `lib/cxx/include/configforge/configforge.hpp`, `lib/config/tests/test_fields.c`, `lib/cxx/tests/test_wrapper_load.cpp`; last the pages.
* **steps**:
  1. Tests: two names, a default, a list in one, none, a missing member, an unknown one, too many, a name too long, each contradiction in a table.
  2. The reading, in both languages. The pages.
* **accept**: `unit.test_fields`, `unit.test_wrapper_load_cxx11`, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a struct without a map takes more instructions than before.
* **docs**: `docs/decisions/D-291.md` and its row; `CHANGELOG.md` "### Added"; `docs/Guide.md`; `docs/Roadmap.md`.

<a id="y-70"></a>
## Y-70 - Maps of structs in the other languages, and in what `gen` writes

* **id**: Y-70
* **goal**: `map[string]Server`, `dict[str, Server]`, `BTreeMap<String, Server>`, `Dictionary<string, Server>`, and `gen` writes such a member where it writes a comment today.
* **why**: D-290's names are defined by every binding and read by key only; the lists have it since D-270 and D-278.
* **needs**: Y-69
* **size**: large
* **version**: 2.9.0
* **status**: done (1e70ae92)
* **decided**:
  * The language's own map, whose values are a struct or a value. Empty when no source has a name, without being told so.
  * Refused as a list's struct is: a default that is not empty, a struct inside itself.
* **files**: `bindings/go/`, `bindings/python/`, `bindings/rust/`, `bindings/dotnet/`, `tools/gen/contract.c`, `tools/gen/cgen.c`; last the pages.
* **steps**:
  1. Each binding, with its tests, one after the other.
  2. `gen` for C++, Rust and Python, then for C's built-in values. The pages.
* **accept**: the bindings' tests, `gen.contract`, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a binding would have to parse keys by itself; the library gives it the names.
* **docs**: `docs/decisions/D-291.md`; `CHANGELOG.md` "### Added"; `docs/Guide.md`; `docs/Roadmap.md`.

<a id="y-71"></a>
## Y-71 - A program's struct under a key

* **id**: Y-71
* **goal**: one table of fields, or one struct, is defined and read for `cache.a` and for `cache.b`.
* **why**: C writes the keys of a table whole, so two structs of one type need two tables; a library cannot put its struct under the program's key. Viper and koanf have it.
* **needs**: nothing
* **size**: small
* **version**: 2.9.0
* **status**: done (9b551791)
* **decided**:
  * D-292: the key is an argument of the call that defines and of the one that reads, in every language. What a field names whole stays so.
* **files**: `lib/config/include/configforge/cf_fields.h`, `lib/config/src/core/fields.c`, `lib/cxx/include/configforge/configforge.hpp`, `bindings/`; last the pages.
* **steps**:
  1. The two functions in C, with a test: two keys, none, a key too long, a refusal's key. Then each language.
* **accept**: `unit.test_fields`, `unit.test_wrapper_load_cxx11`, the bindings' tests, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: `cf_load` takes more than 1% more instructions.
* **docs**: `docs/decisions/D-292.md` and its row; `CHANGELOG.md` "### Added"; `docs/Guide.md`; `docs/Roadmap.md`.

<a id="y-72"></a>
## Y-72 - One table of a file as a source, and a file under a key

* **id**: Y-72
* **goal**: `[tool.myapp]` of a file that programs share is a source, and a file's keys are put under one of the program's.
* **why**: such a file is refused at the first foreign name that is no key, and a component's file has to repeat the program's key. pydantic-settings and cosmiconfig read a part.
* **needs**: nothing
* **size**: medium
* **version**: 2.9.0
* **status**: done (390ac3cc)
* **decided**:
  * D-293: two members of `cf_file_source_options`. The part is found by its names in every format; a file without it has no keys.
* **files**: `lib/config/src/bridge/part.c`, `lib/config/src/bridge/flatten.c`, `lib/config/src/bridge/file.c`, `lib/config/src/core/config.c`, `lib/config/include/configforge/configforge.h`, `bindings/`; last the pages.
* **steps**:
  1. Tests: the part in every format and in dotted names, as a stream, with an include, folded, absent, a value, an array, too deep; a key too long.
  2. The sink between the reader and the flattener. Then each language.
* **accept**: `unit.test_part`, `unit.test_wrapper_include`, the bindings' tests, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a file read whole takes more instructions than before.
* **docs**: `docs/decisions/D-293.md` and its row; `CHANGELOG.md` "### Added"; `docs/Guide.md`; `docs/Roadmap.md`.

<a id="y-73"></a>
## Y-73 - A path relative to the file that gives it

* **id**: Y-73
* **goal**: `data = "db"` in `/etc/myapp/app.toml` is read as `/etc/myapp/db`, where the definition says so.
* **why**: a program has the text and not the file that gave it, so each one builds the path itself, and wrongly where another file wins. figment's `RelativePathBuf` does it.
* **needs**: nothing
* **size**: small
* **version**: 2.9.0
* **status**: done (e07df984)
* **decided**:
  * D-294: a flag of the definition. The value itself is the resolved path, in every language.
* **files**: `lib/config/include/configforge/cf_define.h`, `lib/config/src/core/config.c`, `lib/config/src/bridge/schema.c`, `lib/config/src/diag/report.c`, `bindings/`; last the pages.
* **steps**:
  1. Tests: a file, a drop-in, an included file, a list of two files, a reference, a derived configuration, a long name; the environment, a document, a default.
  2. The pass over the candidates. Then the schema and each language.
* **accept**: `unit.test_file_relative`, `unit.test_wrapper_include`, the bindings' tests, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a load without the flag takes more than 1% more instructions.
* **docs**: `docs/decisions/D-294.md` and its row; `CHANGELOG.md` "### Added"; `docs/Guide.md`; `docs/Roadmap.md`.

<a id="y-74"></a>
## Y-74 - Arguments, counted options and letters in one word

* **id**: Y-74
* **goal**: `tool -vvx -p8080 in.txt out.txt` fills the program's keys, and the contract says which.
* **why**: a program that takes a file name reads `argv` a second time by its own rules, and has to know which words the library took as values. clap and argparse have it in one place.
* **needs**: nothing
* **size**: medium
* **version**: 2.9.0
* **status**: done (f976068d)
* **decided**:
  * D-295: an argument is a call after the definition, as its order matters and definitions have none. `cf_lex_cli` is as it was.
* **files**: `lib/config/src/sources/entry.c`, `lib/config/src/sources/cli.c`, `lib/config/src/core/define.c`, `lib/config/src/core/fields.c`, `lib/config/src/bridge/schema.c`, `lib/config/src/diag/`, `tools/gen/`, `bindings/`; last the pages.
* **steps**:
  1. Tests: letters in one word, a value behind them, counts, `--no-`, what follows `--`, one too many, a list, a derived configuration, a schema and back.
  2. The lexer with the arguments, the count in the source. Then the struct's entries, the usage, the man page, the schema and each language.
* **accept**: `unit.test_command`, `unit.test_lex`, `unit.test_wrapper_load_cxx17`, the bindings' tests, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a program that names no argument and no counted key reads its command line otherwise than before, except for letters in one word.
* **docs**: `docs/decisions/D-295.md` and its row; `CHANGELOG.md`; `docs/Guide.md`; `docs/Features.md`; `docs/Roadmap.md`.

<a id="y-75"></a>
## Y-75 - Commands, each with its keys

* **id**: Y-75
* **goal**: `tool serve --port 80` and `tool build --release` in one contract, where each command has its options, arguments and required keys.
* **why**: a program with commands takes `argv[1]` off by hand and builds one configuration for each, so its file, usage and completions know nothing of the others. clap and pydantic-settings have it.
* **needs**: Y-74
* **size**: medium
* **version**: 2.9.0
* **status**: done (f55345f2)
* **decided**:
  * D-296: the command is a key with allowed values, and the table of each name has its keys.
* **files**: `lib/config/src/core/command.c`, `lib/config/src/sources/cli.c`, `lib/config/src/core/define.c`, `lib/config/src/core/validate.c`, `lib/config/src/core/relation.c`, `lib/config/src/diag/usage.c`, `tools/gen/`, `bindings/`; last the pages.
* **steps**:
  1. Tests: a short and a whole name, one letter in two commands, required keys, rules, a file, a command of a command, what a definition may not be, a schema and back.
  2. The scope in one file; the lexer, the checks and the usage ask it. Then the completions, the man page and each language.
* **accept**: `unit.test_subcommand`, `unit.test_command`, `gen.shells`, the bindings' tests, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a load without commands takes more than 1% more instructions.
* **docs**: `docs/decisions/D-296.md` and its row; `CHANGELOG.md`; `docs/Guide.md`; `docs/Features.md`; `docs/Roadmap.md`.

<a id="y-76"></a>
## Y-76 - A program's struct written back

* **id**: Y-76
* **goal**: `s.port = 9090; cf_fields_edit(e, ..., &s, &err)` writes one key, in C, C++, Go, .NET, Python and Rust.
* **why**: a program with a settings window reads a struct and then sets each key by hand to save it. glaze and koanf write the struct, all of it.
* **needs**: Y-75
* **size**: medium
* **version**: 2.9.0
* **status**: done (2db746f5)
* **decided**:
  * D-297: every field goes into an edit, and the library takes out what did not change.
* **files**: `lib/config/src/core/fields.c`, `lib/config/src/core/edit.c`, `lib/config/src/bridge/file.c`, `lib/cxx/include/configforge/configforge.hpp`, `bindings/`; last the pages.
* **steps**:
  1. Tests: a struct with every kind of field through JSON, TOML and INI and back, a list made shorter, a name taken away, what is refused.
  2. The comparison in the edit; then the struct, then each language.
* **accept**: `unit.test_fields_edit`, the bindings' tests, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a program that writes nothing pays for it.
* **docs**: `docs/decisions/D-297.md` and its row; `CHANGELOG.md`; `docs/Guide.md`; `docs/Features.md`; `docs/Roadmap.md`.

<a id="y-77"></a>
## Y-77 - A search up to the project's root

* **id**: Y-77
* **goal**: `cf_builder_search_up(b, "project", CF_RANK_USER_FILE, NULL, files, NULL, CF_OPTIONAL)` finds the project's file from any directory in it, in every language.
* **why**: a tool is started somewhere in a project. cosmiconfig finds the file; here a program had to walk the directories itself.
* **needs**: Y-76
* **size**: small
* **version**: 2.9.0
* **status**: done (1eb27b63)
* **decided**:
  * D-298: up to a marker of a project, `.git` by default, and without one no further than the directory itself.
* **files**: `lib/config/src/sources/search.c`, `lib/config/src/core/config.c`, `lib/platform/src/`, `lib/cxx/include/configforge/configforge.hpp`, `bindings/`; last the pages.
* **steps**:
  1. Tests: the nearest directory, the order of the names, a root that is a file, no root, a file others may write, the paths of each platform.
  2. The search; then each language.
* **accept**: `unit.test_search_up`, the bindings' tests, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a program that does not search pays for it.
* **docs**: `docs/decisions/D-298.md` and its row; `CHANGELOG.md`; `docs/Guide.md`; `docs/Features.md`; `docs/Roadmap.md`.

<a id="y-78"></a>
## Y-78 - A text for an absent key in a reference

* **id**: Y-78
* **goal**: `url = "http://${server.host:-localhost}/"` is `http://localhost/` where nobody set `server.host`.
* **why**: a reference to a key without a value is refused, and the author of a file cannot define a default. The shell, Compose, SmallRye and Spring have a way to say it.
* **needs**: Y-77
* **size**: small
* **version**: 2.9.0
* **status**: done (351cc93f)
* **decided**:
  * D-299: the shell's `:-`, with its meaning; what is not needed is not asked for.
* **files**: `lib/config/src/core/validate.c`; last the pages.
* **steps**:
  1. Tests: an absent key, an empty one, a text with references and expressions in it, no end, a cycle, a sensitive key passed by and not; random pieces, none of which shows a secret.
  2. The three loops that read a reference, in one way.
* **accept**: `unit.test_interpolate`, `unit.test_expr`, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a value without a reference pays for it.
* **docs**: `docs/decisions/D-299.md` and its row; `CHANGELOG.md`; `docs/Guide.md`; `docs/Features.md`; `docs/Roadmap.md`.

<a id="y-79"></a>
## Y-79 - One text in a value, decoded by the program

* **id**: Y-79
* **goal**: `password = ${vault::9f86d081...}` is what the program's function called `vault` makes of the text.
* **why**: a file in a repository is readable but for one value. SmallRye Config has handlers for it; the other fourteen libraries compared leave it to the reader of each key.
* **needs**: Y-78
* **size**: medium
* **version**: 2.9.0
* **status**: done (c3a0f89e)
* **decided**:
  * D-300: `${name::text}`, a secret unless the program says otherwise, decoded only when it is used.
* **files**: `lib/config/src/core/validate.c`, `lib/config/src/core/config.c`, `lib/config/include/configforge/cf_define.h`, `lib/cxx/include/configforge/configforge.hpp`, `bindings/`; last the pages.
* **steps**:
  1. Tests: values, a text with no end, no such decoder, a refusal, more room asked for once and twice, bytes that are not UTF-8, a plain key, a derived configuration, and that nothing shown has the text.
  2. The function, its registration, the resolver.
  3. C++, Python, .NET, Go, Rust: a callable; an exception or a panic stays inside.
* **accept**: `unit.test_decoder`, `unit.test_oom_paths`, `unit.test_wrapper_load_cxx11`, `python.binding`, the Go, .NET and Rust suites, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a value without a reference pays for it.
* **docs**: `docs/decisions/D-300.md` and its row; `CHANGELOG.md`; `docs/Guide.md`; `docs/Features.md`; `docs/Roadmap.md`.

<a id="y-80"></a>
## Y-80 - A profile's settings in the file itself

* **id**: Y-80
* **goal**: `[profile.production]` in a file is over the keys beside it when that is the profile.
* **why**: a profile that changes three keys needs a second file today. Spring Boot and SmallRye Config keep them in one.
* **needs**: Y-72
* **size**: medium
* **version**: 2.9.0
* **status**: done (da0751ab)
* **decided**:
  * D-301: a table of tables, asked for by the program, read once and decoded twice.
* **files**: `lib/config/src/bridge/part.c`, `lib/config/src/bridge/file.c`, `lib/config/src/bridge/dir.c`, `lib/config/src/core/config.c`, `lib/cxx/include/configforge/configforge.hpp`, `bindings/`; last the pages.
* **steps**:
  1. Tests: the four formats, the profile before and after what it is over, another profile's keys, lists, a part of a file, an include in it, a directory, and what is no table.
  2. The filter passes over the table; the document is decoded again for the active one.
  3. The name, from the program, the command line or the environment.
  4. C++, Python, .NET, Go, Rust.
* **accept**: `unit.test_profiles`, `unit.test_dirlimits`, `unit.test_oom_paths`, `unit.test_wrapper_load_cxx11`, `python.binding`, the Go, .NET and Rust suites, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a program without profiles pays for it.
* **docs**: `docs/decisions/D-301.md` and its row; `CHANGELOG.md`; `docs/Guide.md`; `docs/Features.md`; `docs/Roadmap.md`.

<a id="y-81"></a>
## Y-81 - A file that the value of a key chooses

* **id**: Y-81
* **goal**: with `db = mysql` from any source, `conf/db-mysql.toml` is read too.
* **why**: a program with one of several back ends loads twice today, or asks for the path. Hydra calls it a config group.
* **needs**: Y-72
* **size**: medium
* **version**: 2.9.0
* **status**: done (552dd32d)
* **decided**:
  * D-302: a source whose path has a place for the value, read after the others.
* **files**: `lib/config/src/core/config.c`, `lib/config/src/core/keyspace.c`, `lib/config/src/bridge/file.c`, `lib/cxx/include/configforge/configforge.hpp`, `bindings/`; last the pages.
* **steps**:
  1. Tests: the value from the default, a file and the command line, one choice after another, an old name of the key, what is no name, a file that changes its own key, a derived configuration.
  2. The leading candidate before the resolution, the path, the second pass over the sources.
  3. C++, Python, .NET, Go, Rust.
* **accept**: `unit.test_file_by`, `unit.test_oom_paths`, `unit.test_wrapper_load_cxx11`, `python.binding`, the Go, .NET and Rust suites, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a program without such a file pays for it.
* **docs**: `docs/decisions/D-302.md` and its row; `CHANGELOG.md`; `docs/Guide.md`; `docs/Features.md`; `docs/Roadmap.md`.

<a id="y-82"></a>
## Y-82 - Headings in the usage, texts for commands, hidden keys

* **id**: Y-82
* **goal**: the usage has the keys of a table under a line that says what it is for, each command with what it does, and no key that is hidden.
* **why**: a list of thirty options in the order of their names is hard to read, and clap and pydantic-settings have all three.
* **needs**: Y-75
* **size**: medium
* **version**: 2.9.0
* **status**: done (c7665bf2)
* **decided**:
  * D-303: one text for a table, and `CF_HIDDEN`.
* **files**: `lib/config/src/core/command.c`, `lib/config/src/diag/usage.c`, `lib/config/src/diag/report.c`, `lib/config/src/bridge/schema.c`, `tools/gen/helpfiles.c`, `tools/gen/shells.c`, `lib/cxx/include/configforge/configforge.hpp`, `bindings/`; last the pages.
* **steps**:
  1. Tests: sections, a list's and a map's tables, commands of commands, a schema and back, a derived configuration, what is refused.
  2. The texts beside the definitions, the usage, the schema's writer and reader.
  3. The man page, the samples and the completions.
  4. C++, Python, .NET, Go, Rust, with the usage itself.
* **accept**: `unit.test_describe`, `unit.test_help`, `gen.shells`, `gen.helpfiles`, `unit.test_wrapper_load_cxx11`, `python.binding`, the Go, .NET and Rust suites, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: the usage of a program without texts changes.
* **docs**: `docs/decisions/D-303.md` and its row; `CHANGELOG.md`; `docs/Guide.md`; `docs/Features.md`; `docs/Roadmap.md`.

<a id="y-83"></a>
## Y-83 - A null as absence

* **id**: Y-83
* **goal**: a document in which a key is `null` is read when the contract allows it, and says nothing about the key.
* **why**: pydantic and serde write such documents, and a YAML file has `server:` with nothing under it.
* **needs**: Y-67
* **size**: medium
* **version**: 2.9.0
* **status**: done (2fbd4274)
* **decided**:
  * D-304: a null says nothing; `CF_NULLABLE`, and no flag for a table.
* **files**: `lib/config/src/core/validate.c`, `lib/config/src/core/members.c`, `lib/config/src/bridge/schema.c`, `lib/config/src/diag/report.c`, `lib/cxx/include/configforge/configforge.hpp`, `bindings/`, `tools/gen/contract.c`; last the pages.
* **steps**:
  1. Tests: over a value and over nothing, a required key, a list, a list of tables, a member, a table, what is refused, a schema and back.
  2. The outcome, the flag, the schema's reader and writer.
  3. The optional types of C++, Python, .NET, Go and Rust.
* **accept**: `unit.test_nullable`, `unit.test_wrapper_load_cxx11`, `python.binding`, the Go, .NET and Rust suites, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a load of a document without a null executes more than 1% more instructions.
* **docs**: `docs/decisions/D-304.md` and its row; `CHANGELOG.md`; `docs/Guide.md`; `docs/Features.md`; `docs/Roadmap.md`.

<a id="y-84"></a>
## Y-84 - Relations within each table of a list or a map

* **id**: Y-84
* **goal**: a relation of `peers.*.key` and `peers.*.cert` is held to in every peer, and a schema whose list's tables have a table that may be null is read.
* **why**: pydantic writes the schema for `tls: Tls | None`, and "a key needs its certificate" is as true in a list as at the root.
* **needs**: Y-83
* **size**: medium
* **version**: 2.9.0
* **status**: done (c9a92e1b)
* **decided**:
  * D-305: within one table; keys of two tables are refused.
* **files**: `lib/config/src/core/relation.c`, `lib/config/src/core/members.c`, `lib/config/src/bridge/schema.c`, `lib/config/src/diag/report.c`; last the pages.
* **steps**:
  1. Tests: every kind, a table without a member, a map, a list in a map, a derived configuration, a schema and back, what is refused.
  2. The relation's table, the check of each element.
  3. The schema's reader and writer.
* **accept**: `unit.test_relation_within`, `unit.test_relation`, `unit.test_members`, `unit.test_schema_ref`, `gate.trace`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: a load without such a relation executes more than 1% more instructions.
* **docs**: `docs/decisions/D-305.md` and its row; `CHANGELOG.md`; `docs/Guide.md`; `docs/Features.md`; `docs/Roadmap.md`.
