# Features

What ConfigForge does for a program and for the people who run it, one line a
feature. The number in brackets is the version that brought it, where the
[CHANGELOG](../CHANGELOG.md) says so. Many features are build options, and some are off by
default: the [Guide](Guide.md#12-small-targets) and [Leaving parts
out](Build.md#leaving-parts-out) say which.

## Sources and precedence

- Command line, environment, files, `.env`, drop-in directories and defaults, merged by rank ([Guide](Guide.md#4-sources-and-precedence), 0.2)
- A directory of secrets, one file a key, as containers mount them ([Guide](Guide.md#9-secrets), 0.4)
- The Windows Registry, a SQLite store and Java `.properties` files ([Guide](Guide.md#4-sources-and-precedence), 0.4)
- systemd's credentials ([Guide](Guide.md#systemds-credentials), 1.5) and macOS's user defaults ([Guide](Guide.md#macoss-user-defaults), 1.6)
- A document the program holds in memory ([Guide](Guide.md#4-sources-and-precedence), 1.4), or a whole document in one environment variable
- A source or a codec that the program writes itself ([Guide](Guide.md#a-format-of-your-own))
- A program's files where the platform keeps them, and profiles ([Guide](Guide.md#a-programs-files-where-the-platform-keeps-them), 2.1)
- A variable of a chosen name, such as `PORT`, beside the name made from the key ([Guide](Guide.md#4-sources-and-precedence), 2.8)
- One value made from others, `${key}` ([Guide](Guide.md#one-value-made-from-others), 0.4)
- One table of a shared file, `[tool.myapp]`, and a file under a key (2.9) ([Guide](Guide.md#a-table-of-a-shared-file))
- A file that the value of a key chooses, `conf/db-mysql.toml` for `db = mysql` (2.9) ([Guide](Guide.md#a-file-that-a-value-chooses))
- Headings in the usage, a text for each command, and hidden keys (2.9) ([Guide](Guide.md#headings-in-the-usage-and-hidden-keys))
- A `null` in a document as absence, where the contract allows it (2.9) ([Guide](Guide.md#a-null-in-a-document))
- Rules between the keys of each table of a list or a map (2.9) ([Guide](Guide.md#rules-between-keys))
- `[profile.production]`, a profile's settings in the file itself (2.9) ([Guide](Guide.md#a-profile-in-the-file-itself))
- `-vvv`, `-xvf`, `-p80` and arguments without a dash, `copy <from> [<to>]`, each a key like any other (2.9) ([Guide](Guide.md#letters-counts-and-arguments))
- Commands, `tool serve --port 80`, each with its keys, its usage and its completions (2.9) ([Guide](Guide.md#commands))
- A path relative to the file that gives it, whichever file wins (2.9) ([Guide](Guide.md#a-path-relative-to-its-file))
- `${server.host:-localhost}`, a text for a key that has no value (2.9) ([Guide](Guide.md#one-value-made-from-others))
- `${vault::9f86...}`, one encrypted value in a readable file, decoded by the program's function (2.9) ([Guide](Guide.md#one-encrypted-value))
- The project's file, found from any directory of the project (2.9) ([Guide](Guide.md#the-projects-file-from-anywhere-in-it))
- Files that include files (2.1); a file that may be absent, or each file that fits a pattern (2.8) ([Guide](Guide.md#files-that-include-files))
- Simple expressions, `${= 8000 + 80}`, off by default ([Guide](Guide.md#simple-expressions), 2.1)

## Formats

The whole table, with what each one refuses, is in [Formats](Formats.md).

- JSON, INI and TOML; YAML by a parser of the library's own ([Formats](Formats.md), YAML since 0.2)
- JSON5 and JSONC ([Formats](Formats.md), 1.3.1)
- XML, read and written with no other library (2.10), and `.env` ([Formats](Formats.md), XML since 0.4)
- CSV and TSV, a list of tables, read and written ([Formats](Formats.md), 2.11)
- JSON Lines, a list of tables, read and written ([Formats](Formats.md), 2.13)
- The settings inside an HTML page, read ([Formats](Formats.md), 2.11)
- CBOR and TLV by a layout the program gives, BER-TLV among them ([Guide](Guide.md#a-tlv-layout), 1.5)
- MessagePack ([Formats](Formats.md))
- BSON, UBJSON, Smile, Ion, Bencode, Avro, property lists, HCL, HOCON and KDL ([Formats](Formats.md), 2.5)
- Protocol Buffers by a descriptor set ([Guide](Guide.md#a-protocol-buffers-message), 2.5); extensions (2.8)
- Thrift, FlatBuffers and Cap'n Proto by a compiled schema ([Guide](Guide.md#a-thrift-struct), 2.6)
- The format is chosen from the name, then from the content ([Formats](Formats.md#how-the-format-is-chosen-d-73), 1.4)
- A codec built from another one, with a repair or a filter of the program's ([Guide](Guide.md#reading-what-is-almost-a-format), 1.8)
- Files in another encoding, read when the source names it ([Guide](Guide.md#files-in-another-encoding), 1.8)
- Compressed input: gzip, zstd, xz and lz4, under a bound against bombs ([Guide](Guide.md#compressed-input), 2.3)
- Large documents read as a stream, or a few values of them lazily ([Guide](Guide.md#reading-a-large-file), 2.4)
- A document as a tree ([Guide](Guide.md#a-document-as-a-tree))

## Contract

- A definition a key: type, range, allowed values, required, default ([Guide](Guide.md#3-a-contract))
- Unknown keys refused, with "did you mean", and open prefixes for plugins ([Guide](Guide.md#3-a-contract))
- The contract read from a JSON Schema and written as one ([Guide](Guide.md#3-a-contract), 1.2)
- A schema of parts that it names with `$ref`, as pydantic writes it (2.8) ([Guide](Guide.md#3-a-contract))
- A whole number in steps, and a list with no value twice (2.8) ([Guide](Guide.md#steps-and-lists-without-a-value-twice))
- A schema's `pattern`: a text must match a regular expression, in bounded time ([Guide](Guide.md#3-a-contract), 2.3)
- A text has a format: address, host name, URI, UUID or date (2.8) ([Guide](Guide.md#a-text-of-a-format))
- Rules between keys ([Guide](Guide.md#rules-between-keys), 2.2); at most one of several keys (2.8)
- Durations and sizes, `"1h30m"` and `"512MiB"` ([Guide](Guide.md#durations-and-sizes), 2.1)
- A renamed key keeps working ([Guide](Guide.md#3-a-contract), 0.4); its value can be converted, or split over new keys (2.1)
- A check of the program's own on a value ([Guide](Guide.md#3-a-contract), 2.6)
- A contract for the tables of a list, `upstream.*.host` ([Guide](Guide.md#a-list-of-tables), 2.6)
- A contract for tables whose names the user picks, `server.<name>.host` (2.8) ([Guide](Guide.md#tables-whose-names-the-user-picks))
- Names that are no keys, made into keys when a source asks for it ([Guide](Guide.md#a-file-with-names-that-are-no-keys), 2.6)
- Numbers with more digits than a `double`, kept as text on request ([Guide](Guide.md#numbers-beyond-double), 2.1)

## Reading values

- Typed reads with a fallback, lists, and iteration by prefix ([Guide](Guide.md#6-reading-values), 0.2)
- Keys checked at compile time in C11, C++ and Rust ([Guide](Guide.md#in-c11-and-later), 1.4 to 1.5)
- The program's own struct filled in one call, in C, C++, Python, Rust, Go and .NET ([Guide](Guide.md#2-the-first-program), 2.5)
- In that struct, lists, lists of structs and a check of its own, in C (2.8)
- In that struct, tables whose names the user picks, in all of these languages (2.9) ([Guide](Guide.md#tables-whose-names-the-user-picks))
- One struct under several keys, `cache.a` and `cache.b` (2.9) ([Guide](Guide.md#2-the-first-program))
- Which keys the program reads ([Guide](Guide.md#which-keys-the-program-reads), 1.1); reads the contract does not have (2.1)
- Where a value was set, for a program's own refusal of it (`cf_where`, 2.5)
- `--help` written from the contract (`cf_usage`, 1.8)

## Asking why, and errors

- `explain()` shows every candidate for a key, with file, line and column ([Guide](Guide.md#5-asking-why))
- The same as JSON, for an administration endpoint ([Guide](Guide.md#5-asking-why), 0.4)
- A provenance report of every key, and a replay of it elsewhere ([Guide](Guide.md#11-the-editor-the-report-and-doctor), 0.2)
- One error type with code, key, place and reason ([Guide](Guide.md#7-errors), 1.8)
- Every error of a build, not only the first ([Guide](Guide.md#every-error-not-the-first), 2.2)
- A log of what is not an error, to a function of the program's ([Guide](Guide.md#what-is-worth-a-log-line), 0.4)
- What changed between two configurations, as text or JSON ([Guide](Guide.md#10-changing-saving-reloading), 0.2; JSON 1.3.1)

## Changing, saving, reloading

- A change makes a new snapshot; readers keep the old one ([Guide](Guide.md#10-changing-saving-reloading), 0.2)
- A change written back to a store or an overrides file ([Guide](Guide.md#create-update-delete-one-edit), 0.4)
- A file is replaced whole or not at all ([Guide](Guide.md#10-changing-saving-reloading), 2.1)
- A file locked while it is written, on request ([Guide](Guide.md#at-the-same-time), 2.3)
- Live reload: manual, on approval or automatic ([Guide](Guide.md#reloading-in-the-mode-the-operators-chose), 0.4)
- A reload on probation that goes back if it fails ([Guide](Guide.md#on-probation-and-back), 1.1)
- A reload waits for a change to settle ([Guide](Guide.md#letting-a-change-settle), 1.3.1)
- A fingerprint says which configuration a process runs ([Guide](Guide.md#which-configuration-was-it), 1.1)

## Editing files

- A program's struct written back, only what changed, in C and every binding (2.9) ([Guide](Guide.md#a-struct-written-back))
- One value of a user's file set or removed, comments and layout kept ([Guide](Guide.md#editing-a-users-file), 2.4)
- From the command line: `configforge codec get`, `set`, `unset` and `uncomment` ([Tools](Tools.md#editing-a-document), 2.4)
- A list of changes applied all or none, `configforge patch` ([Tools](Tools.md#a-list-of-changes), 2.5)
- Documents combined and split, `configforge combine` and `split` ([Tools](Tools.md#combining-and-splitting-documents), 2.4)
- Only some values, or a copy with values masked, `select` and `redact` ([Tools](Tools.md#only-some-values-and-a-copy-to-give-away), 2.6)
- A document held in a text, opened and written back ([Tools](Tools.md#a-document-in-a-text), 2.6)

## Tools

- One front door, `configforge <command>` (1.7), with names of your own for commands (2.5) ([Tools](Tools.md#the-front-door))
- Format detection, check, dump and conversion, `configforge codec` ([Tools](Tools.md#configforge-codec), 1.7)
- The codec tool reads by a schema (2.8) ([Tools](Tools.md#by-a-schema))
- Two files compared by value, or many at once, `configforge diff` ([Tools](Tools.md#configforge-diff), 1.8)
- Git shows configuration changes by value ([Tools](Tools.md#git-textconv-for-configuration), 1.9)
- A contract checked against files, `configforge gen check` ([Tools](Tools.md#configforge-gen), 1.3.1 as `doctor check`)
- Code from a contract for C, C++, Rust and Python, or a generator of your own ([Tools](Tools.md#configforge-gen), 1.3.1 to 1.8)
- A draft schema from a sample file, `gen schema --from` (1.7); completions, a man page and samples (2.1) ([Tools](Tools.md#configforge-gen))
- Files resolved at build time into an image, a file or C code, `gen build` ([Tools](Tools.md#configforge-gen), 2.2)
- Read-only SQL over documents, SQLite and PostgreSQL, `configforge query` ([Tools](Tools.md#configforge-query), 2.2; PostgreSQL 2.3)
- A document as a script of SQL, and a database or a script as a document again, for SQLite and PostgreSQL ([Tools](Tools.md#to-a-script-of-sql), 2.11)
- Doctor: rules over reports, for one, two or many processes ([Doctor](Doctor.md), 0.2)
- Doctor as a GitHub Action, with SARIF output ([Doctor](Doctor.md#11-ci-integration), 0.2)
- Doctor holds a report to a contract (2.8) ([Doctor](Doctor.md#8-rule-catalogue))
- A report asked of a running program, `doctor pull` ([Guide](Guide.md#11-the-editor-the-report-and-doctor), 2.1)
- Schema hover text that says where a value came from ([Guide](Guide.md#11-the-editor-the-report-and-doctor), 2.1)

## Bindings

- C++: one header for every standard from C++98 ([Guide](Guide.md#13-c), 0.4)
- Rust ([Guide](Guide.md#rust), 0.4) and Python ([Guide](Guide.md#python), 0.4)
- Go ([Guide](Guide.md#go)) and .NET ([Guide](Guide.md#net), with an `IConfiguration` provider since 2.5)
- A start page for each language: [C](start/c.md), [C++](start/cpp.md), [Rust](start/rust.md), [Python](start/python.md), [Go](start/go.md), [.NET](start/dotnet.md)

## Embedded and platforms

- C89, needing only the C library ([Guide](Guide.md#1-getting-it-into-a-build))
- A fixed buffer instead of a heap ([Guide](Guide.md#12-small-targets), 0.2)
- A binary snapshot image, read in place without parsing ([Guide](Guide.md#12-small-targets), 0.2)
- A configuration baked into the program as C ([Guide](Guide.md#a-configuration-baked-into-the-program), 2.2)
- Parts left out at build time (0.2), and build profiles by name (1.8)
- One file to compile, the amalgamation ([Guide](Guide.md#1-getting-it-into-a-build), 0.2)
- WebAssembly ([Playground](playground.md), 0.4)
- CMake, pkg-config, Conan and vcpkg, and recipes for other build systems ([Guide](Guide.md#1-getting-it-into-a-build))

## Secrets and safety

- A secret's value is never printed, explained or reported ([Guide](Guide.md#9-secrets))
- A per-key policy of which sources may set it ([Guide](Guide.md#9-secrets), 0.2)
- A keyed digest for secrets in reports ([Guide](Guide.md#9-secrets), 1.6)
- A secrets directory that others can write to is refused ([Guide](Guide.md#9-secrets), 1.6)
- What a document may make is bounded for every reader ([Limits](Limits.md), 1.5)
- Snapshots read from any thread without a lock ([Guide](Guide.md#14-threads), 0.2)
- What is proved, tested and not claimed ([Safety](Safety.md), [Guarantees](Guarantees.md), [Limits](Limits.md))

## Status

From 1.0 the C interface follows semantic versioning: within one major
version, a program built against an earlier release links and runs with
a later one. What counts as breaking, and the `abidiff` check that holds
it before every release, are D-56.

| Component | State |
| --------- | ----- |
| built and tested with GCC, Clang and MSVC; against glibc and musl; with tcc and pcc | done |
| portability layer, numeric conversion with exact shortest round-trip | done |
| value model, flat key space, provenance chain, resolver | done |
| definitions, validation, `cf_config` facade | done |
| `explain()` and `inspect()` | done |
| serialization layer: blob, sink, codecs, document events | done |
| INI and JSON codecs; file, `.env` and drop-in directory sources | done |
| command line: `--key=value`, `--key value`, `--no-key`, aliases, `@file` (opt-in) | done |
| environment with both spellings; UTF-8 arguments on Windows | done |
| provenance report, schema v1, and Report Replay | done |
| binary snapshot image, optionally carrying provenance | done |
| prefix iteration, children, array helpers | done |
| C++ wrapper, one header from C++98 to C++23 (D-47); amalgamation; ConfigForge Doctor | done |
| a value read without repeating its default: `cf::Key`, `cfg["a"]["b"]`, a bound struct (D-46) | done |
| reloading in a mode the program chooses, keys that wait for a restart (`cf_live`, D-48) | done |
| Rust binding (`bindings/rust`), no dependencies: typed keys, `settings!`, `Live` | done |
| Python binding (`bindings/python`), ctypes, standard library only (D-49); Doctor from Python | done |
| per-parameter policy (D-33) | done |
| writing an overrides file (`cf_emit`) | done |
| threading contract (D-14), reference-counted snapshots | done |
| `cf_derive`: changing a value without mutating a snapshot | done |
| change notification (`cf_changed`) | done |
| a handle an event loop can wait on (`cf_watcher`): inotify, kqueue, Windows | done |
| Doctor: SARIF, `--fail-on`, per-project and per-profile severity | done |
| TOML, as the D-23 subset: tables, arrays of tables, inline tables, every scalar but dates | done |
| a codec defined in the program, not the library (`cf_builder_file_codec`), or registered on the builder so its extension, its name and `cf_emit` know it (D-68) | done |
| what a reload changed, and where each new value came from (`cf_diff`) | done |
| the definitions as a JSON Schema for editors (`cf_schema`) | done |
| limits and the stack budget as build options, measured per feature (D-37) | done |
| parts a program can leave out, each refusing by name (D-38) | done |
| secrets kept out of diagnostics and out of freed memory | done |
| YAML 1.2 through a parser of the library's own, on by default, all of yaml-test-suite (D-69); libfyaml or libyaml by `CF_YAML_BACKEND`; typed by the contract (D-39) | done |
| XML, read and written, behind `CF_WITH_XML` (D-23, D-308) | done |
| a SQLite store - typed, written in one transaction, each value with its writer's note - behind `CF_WITH_SQLITE` | done |
| a directory of secrets, one file a key, as containers and systemd hand them over | done |
| The settings inside an HTML page, its JSON scripts and `meta` values, behind `CF_WITH_HTML` | done |
| CSV and TSV, read and written as a table of records, behind `CF_WITH_CSV` | done |
| JSON Lines, read and written as a list of tables, behind `CF_WITH_JSONL` | done |
| Java `.properties`, read as java.util.Properties reads it, behind `CF_WITH_PROPERTIES` | done |
| CBOR (RFC 8949), read with each value placed by its byte, written, and chosen from content, behind `CF_WITH_CBOR` (D-91) | done |
| TLV by a layout the program gives - fixed widths or BER-TLV, nests, lists - each value placed by its tag's byte, behind `CF_WITH_TLV` (D-93) | done |
| JSON5 and JSONC (`tsconfig.json`'s dialect), a mode of the JSON reader, held to json5-tests (D-66) | done |
| the Windows Registry as a source, a subkey a section (D-30) | done |
| references between values, `${key}`, after precedence and explained (D-10) | done |
| keeping a change: `cf_write`, asking capability, permission and the contract (D-42) | done |
| a renamed key whose old spelling still configures it (D-43) | done |
| Doctor as a library (`cf_doctor.h`), and adapters for git, Spring Boot, .NET and systemd | done |
| `explain()` as JSON for one key; the report names the build that wrote it | done |
| the public interface as a symbol list, held to the headers and the library (`gate.abi`) | done |
| gsettings, macOS defaults | deferred, see D-30 |

Every line marked done is covered by the suite and by [the gates](Build.md#gates);
`cmake -P scripts/verify.cmake` is what says so.
