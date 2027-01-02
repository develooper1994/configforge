# Changelog

Versions follow semantic versioning from 1.0. Before that, `0.x` promises
nothing: the C interface is not frozen, and a minor bump may change it.

## 2.19.0 — unreleased

## 2.18.0 — 2027-01-02

### Added

- `CF_FORMATS` chooses the formats of a build in one list of names and families: `-DCF_FORMATS=text,cbor`. What it does not name is off, an unknown name or a contradiction is a configure error, and the formats that are in are printed (D-342)
- `CF_WITH_ENV=OFF` leaves the environment out of a build: `cf_app_builder` begins without it, and `cf_builder_env` is refused by the option's name (D-343)
- `CF_WITH_SECRETS=OFF` and `CF_WITH_REGISTRY=OFF` leave out the secrets directory with systemd's credentials, and the Windows Registry (D-343)
- `CF_WITH_SEARCH=OFF` leaves out `cf_builder_app_files` and `cf_builder_search_up`: a program names its files itself (D-343)
- `CF_WITH_CLI=OFF` leaves out the command line and response files: `cf_app_builder` begins without them (D-343)
- `CF_SOURCES` chooses the sources of a build in one list: `-DCF_SOURCES=env,cli`, `all` or `none`. Files and documents are in every build (D-343)
- `CF_TOOLS` chooses the command-line programs of a build: `-DCF_TOOLS=codec,query`, `all` or `none`. The library needs none of them (D-344)
- `cf_contract.h`: a contract with no configuration loaded, for an editor, a linter or a comparison. `cf_contract_schema_file` reads a JSON Schema, `cf_contract_find` gives a key's definition, and `cf_def_refusal` says whether the definition permits a value (D-345)
- `cf_text_to_u64` is public: the digits at the start of a text as a number up to 2^64 - 1, for an index, a count or a size (D-345)
- For a program that drives an encoder itself: `cf_encoder_room` and `cf_encoder_deepen` give it more levels than the build's, and `CF_ENCODE_BARE_TEXT` has JSON5, TOML and YAML write a text without quotes. `cf_dom_textual` says whether a document had one so, and `cf_encoding_mark` reads a byte-order mark. `cf_text_hash` with `cf_text_seed` hashes names that a document's author chose, and `CF_TEXTUAL_NUMBER` marks a number kept as its text (D-345)
- `cf_file_replace_if` replaces a file only if it still holds what the program read from it, so a change that another program made in between is not lost (D-345)
- `cf_platform_fopen`, `cf_platform_dir_list` and `cf_platform_now_ms` are public: a file opened by a UTF-8 path on every system, the files of a directory, and a clock that never goes back (D-345)
- JSON and TOML: lists of whole numbers are read 1.2 to 1.6 times as fast, by one loop for both (Y-88)
- YAML: small documents are read 1.7 to 1.9 times as fast, and quoted values 1.3 to 1.4 times (Y-88)
- Every reader: a little less work and a smaller stack frame on the way in, which a small document notices (Y-88)
- Small JSON and INI documents are read up to 1.1 times as fast in a GCC build: a reader sets what it needs and clears no more (Y-89)
- JSON: whole numbers past the largest `int64`, as unsigned ones may be, are read 2.2 to 2.7 times as fast (Y-89)
- JSON: objects inside objects are read without a call a level: a document 31 levels deep 1.17 to 1.26 times as fast (Y-89)
- C++: a program that uses `cf::load` has 15 to 27 % less code for its structs and compiles faster (D-346)
- The library builds in about two thirds of the time and configures in half: what both libraries have is compiled once, and the warning flags are asked about together (D-346)
- The programs build by themselves over an installed library: `cmake -S tools -DCMAKE_PREFIX_PATH=<install>`. In a build with a compression `configforge codec` links the configuration library, whose compression it uses, and no longer compiles its own copy (D-345)
- `cf_key_info_at` says of each key its value, the source and the place it is from and whether it is a secret; `cf_is_array_length` which keys are an array's; `cf_builder_predict` makes a configuration to be looked at before the program runs; `cf_sha256` is public. What `cf_defs` gives is a `cf_contract`, which every `cf_contract_*` reads (D-345)
- `cf_contract_define`, `cf_contract_describe` and `cf_contract_write` make a contract in a program and write it as a JSON Schema, with Markdown for the editors that show it (D-345)
- `cf_contract_next` and its companions say what a contract holds besides its definitions: the variables, arguments, commands, tables and relations, so that a program can write its own help, completion or code from a schema as `configforge gen` does. `cf_def_range_text` and `cf_text_format_name` are public (D-345)
- `cf_doctor_report_open` reads a provenance report for a program: its keys, who gave each a value and where, and why one was refused; a secret's value is never among them. `cf_doctor_place`, `cf_doctor_level_rank`, `cf_doctor_drift_min_reports`, `cf_doctor_note` and `cf_doctor_predicted_rule` are the rest of what `configforge doctor` used and others could not (D-345)
- `CF_BUILD_DOCTOR` (AUTO, ON, OFF) builds the library of Doctor's rules by itself, without a program. Its sources are in `doctor/` (D-345)
- `cf_provenance.h`: the provenance report of a configuration that something else resolved. An adapter records the sources, their values and where each stands, and Doctor reads the result as any other report. `cf_platform_fd_read`, `cf_platform_fd_write` and `cf_platform_fd_nonblock` are public too (D-345)

### Changed

- A project that takes ConfigForge in with `add_subdirectory` or `FetchContent` gets the library alone: the command-line programs, the tests and the examples are off there unless it asks for them, as with `-DCF_TOOLS=all` (D-344)

### Fixed

- `add_subdirectory` and `FetchContent` of the whole repository configure again. They stopped with missing files, since the build looked for its own under the other project (D-344)
- XML: an encoding name with a zero byte in it is refused; what came after the zero was not looked at

## 2.17.0 — 2027-01-01

### Added

- Protocol Buffers messages are written by their schema, to the bytes that Google's protobuf writes: `configforge codec convert app.yaml --to protobuf --schema settings.pb --message acme.Settings`, and `cf_dom_write`. What the schema does not have is refused with its path (W-6, D-339)
- Thrift structs are written by their schema in both protocols: `convert --to thrift-compact`, `--to thrift-binary`, and `cf_dom_write` (W-7)
- FlatBuffers buffers are written by their binary schema: `convert --to flatbuffers`, and `cf_dom_write` (W-9)
- Cap'n Proto messages are written by their compiled schema, plain and packed: `convert --to capnp`, `--to capnp-packed`, and `cf_dom_write` (W-9)
- Avro is written: `convert app.yaml --to avro`, and `cf_dom_write`. The file's schema is made of the document, and a schema may have 1,024 types, four times as many as before (W-8, D-340)
- MessagePack, BSON, UBJSON, Bencode, JSON Lines, CSV and TSV are told by their content, in `codec detect` and wherever a file's name gives no format. What was told before is told the same (D-341)
- `cf_codec.encode_tree`: a codec that writes a whole document, for a format whose lengths stand before what they measure (D-339)

### Changed

- FlatBuffers records are read 8 to 19% faster and Cap'n Proto texts up to 23%: a length and an offset are one load (P-20)
- Thrift's binary records are read 11 to 19% faster (P-20)
- Protocol Buffers' packed lists of numbers are written about three to four times as fast, its records and texts 1.5 times (P-20)
- A document tree takes 72 bytes a value instead of 104, and one of many keys or numbers is read up to 25 % faster in every format (P-20)
- MessagePack, CBOR, UBJSON and Ion write a real with a third fewer instructions: whether a single holds it is told by its bits (P-20)
- CBOR writes integers in 20 to 25 % less time, and small values of CBOR and MessagePack take about a tenth less (P-20)

### Fixed

- A Cap'n Proto message whose last level has a group that says nothing is read: the group was counted as one level more, and the message was refused at the limit (D-266)
- A FlatBuffers list of unions that has no list of its types is refused when it is empty too, as FlatBuffers' own verifier does: it was read, and could not be written again (D-339)
- A build with `CF_FIXED_LIMITS` and XML compiles again with the warnings as errors

## 2.16.0 — 2027-01-01

### Added

- `configforge codec repair` mends a broken JSON or YAML document where the fault has one meaning, says each change with its place, and refuses the rest (D-333)
- `configforge codec format --keep-comments` tidies the white space of JSON, JSON5, TOML and YAML and leaves every other byte, comments among them; `--write` does it in place (D-335)
- `configforge query --emit-c <name>` writes a statement as a C function over the library's readers, for a program with no SQLite and no SQL in it (D-334)
- `cf_lazy_pick` reads the values at a few paths of a JSON document in one pass and stops at the last, with no index: for three keys once it is 4.6 times as fast as `cf_lazy_open` on a mixed document of 1 MB, 1.4 to 28 times on others (D-337)
- Property lists are written, XML and binary: `convert --to plist`, `--to bplist`, `cf_emit` and `cf_dom_write` (W-4)
- Ion and Bencode are written: `convert --to ion`, `--to bencode`, `cf_emit` and `cf_dom_write` (W-5)
- `CF_SINK_NO_PLACES`: a sink that reads no place says so, and a binary reader then leaves out the text that says where each value is: a Protocol Buffers list of doubles is read about twice as fast, MessagePack and CBOR numbers and records 6 to 38% faster (D-338)
- HCL and HOCON are written: `convert --to hcl`, `--to hocon`, `cf_emit` and `cf_dom_write` (W-3)
- KDL is written: `convert --to kdl`, `cf_emit` and `cf_dom_write` (W-2)
- `.properties` is written: `convert --to properties`, `cf_emit` and `cf_dom_write` (W-1). Its reader takes a value of any length; one longer than two paths was refused

### Changed

- `configforge codec check --jobs 0` reads many small files by 32 threads, for a file that is not in memory is a wait and not work: 5000 files from the disk take 48 ms in place of 104 on 4 cores; and each thread has a table of open files of its own on Linux (D-323)
- XML with many small nested elements is read 10 to 22% faster: the look ahead for lists steps over an end tag without a search (P-20)
- Long runs of spaces, tabs and line feeds are passed 64 bytes at a time where the processor has AVX2: documents that are mostly white space are read 20 to 50% faster, in JSON, YAML, TOML, INI and XML alike (P-20)
- Very small JSON documents are read 7 to 12% faster (P-20)
- Lists of numbers in Thrift, FlatBuffers and Cap'n Proto are read 1.5 to 4.4 times as fast, and packed Cap'n Proto messages are unpacked faster
- JSON without blanks: a list of integers is written with half the work, and reals with 14 to 19% less
- docs/Formats.md and `codec formats --format markdown` say reading and writing in columns of their own
- CBOR numbers are read 2.2 to 2.5 times as fast, a list of small ones 1.4 times, records 1.2 to 1.4 times; MessagePack records 1.2 to 1.6 times, its numbers up to 1.25 times (P-20)
- Protocol Buffers messages: packed numbers are read twice as fast, records 1.4 times; the shared number paths serve BSON (a mixed document 1.2 times), UBJSON, Smile, Avro and Thrift too (P-20)
- `configforge codec check --jobs` shares one JSON Lines file of 4 MiB or more out among its threads (D-336)

### Fixed

- `configforge query` prints a real with the digits that make it: it printed 15, so 9007199254740992.0 came out as 9007199254740990.0
- `configforge jq` says so and exits 2 when a filter nests a value too deeply for libjq, which crashed it

## 2.15.0 — 2026-12-31

### Added

- `configforge query` works on texts: `upper`, `lower`, `trim`, `replace`, `substr`, `length` and `||`, in what is selected, in conditions and in sort keys (D-327)
- A text named like a secret (`password`, `token`, `api_key`) is shown by no diagnostic, marked `CF_SENSITIVE` or not; `CF_NOT_SECRET` says that a name misleads (D-329)
- `cf_explain_revealed`, and its like in every binding: `cf_explain` with the secrets in it, for a program that means to show them (D-329)
- A document's depth is limited while the program runs by every reader: `cf_doc_sink.max_depth`, `cf_dom_read_within`, `codec ... --max-depth <n>`, and `cf_builder_document_limits` from C++, Python, Rust, Go and .NET (D-330)
- Writing has a depth of its own, by default the readers': `cf_builder_document_write_depth`, `cf_dom_write_within`, `codec convert --max-write-depth <n>` (D-330)
- That depth can be raised past `CF_MAX_DEPTH` while the program runs, up to `CF_DEPTH_CEILING` (1024): the sink's `max_depth`, the builder's two limits and `--max-depth`; most readers and writers take the room from an allocator (D-331)
- `UPDATE` sets a column to a text made of the row's own values, in a document and in a table: `SET name = replace(name, '-prod', '')` (D-328)
- `cf_builder_missing` says how loud it is that an optional source or a key is not there: silent, a line in the program's log, or an error (D-332)
- `cf_builder_ask`: the program answers for a required key that no source gives, with a prompt for one (D-332)
- `codec check` and `combine` take `--missing error|warn|ignore` (D-332)
- `configforge jq`: a jq program over a document of any format, with no JSON between; a build on Linux with `-DCF_WITH_JQ=ON` and libjq 1.7, and in no release archive yet
- The release archives carry `configforge query`; it had to be built from the source (D-246)

### Changed

- `--help` and `-h` of `doctor`, `gen`, `codec` and `query` print on standard output and exit 0; it was standard error and 2
- `cf_explain` of a key that nothing gives says that, and names the nearest one; the text was empty (D-332)
- A hidden value is `<sensitive>`; its length is no longer said (D-329)
- `cf_emit` and a save refuse a document deeper than `cf_builder_document_limits` lets the same program read; they wrote it before (D-330)
- The fingerprint of a configuration with a text named like a secret changes once (D-329)

## 2.14.0 — 2026-12-27

### Added

- `configforge query "UPDATE ..."` changes a table of SQLite or PostgreSQL too, all of it or nothing; a PostgreSQL profile has to say `write = true` (D-325)
- One reader of dates and times for every format and platform: `cf_datetime_parse`, `cf_datetime_format`, `cf_datetime_to_unix` and `cf_datetime_from_unix` (D-326)
- BSON's datetime, the timestamps of MessagePack and Ion and a property list's date are read, as RFC 3339 text; a file with one was refused before (D-326)
- Python: a field of a dataclass may be a `datetime.datetime`, a `date` or a `time`, read by `fromisoformat` (D-326)

## 2.13.0 — 2026-12-27

Not published by itself: it is a part of 2.14.0.

### Added

- `configforge query "UPDATE ..."` changes the values of a document and keeps its comments; without `--write` it shows what would change (D-320)
- `configforge query --source "t=hosts/*.yaml#services"` is every file that matches as one table, with a column `file` (D-321)
- JSON Lines (`.jsonl`, `.ndjson`) is read, as a stream too, and written, as the list `rows` that CSV is; behind `CF_WITH_JSONL` (D-322)
- `configforge codec check --jobs <n>` reads its files on several threads, 0 for every processor; 3.8 times as fast on 4 cores, with the same output (D-323)
- `configforge convert --to sql --dialect duckdb` writes a script that DuckDB runs, in both shapes (D-324)

## 2.12.0 — 2026-12-27

### Changed

- The writers of every text format copy runs of bytes, not a byte at a time, and find what they escape with the readers' scans; the bytes written are the same. Against 2.11.0, 1 MiB, by time, GCC and Clang (P-20, D-319):
  - long texts: JSON 12 to 17 times as fast, YAML about 60 (14 where they are not ASCII), TOML 38 to 79, XML 5 to 32
  - records: JSON 3.6 and 3.9 times, YAML 10.8 and 10.4, TOML 7.6 and 11
  - tables of many names: 1.5 to 3.8 times
  - whole numbers 1.4 to 2 times; reals of a few digits 1.1 to 1.5, of 17 digits 1.4 to 1.9; one that is a power of two is turned to text about 30 times as fast
  - texts of many escapes: JSON 1.6 and 1.7 times, YAML 1.2, TOML 1.1 and 1.2; XML 0.9 to 1.2, by which bytes they are
- The binary formats are read faster. Against 2.11.0, 1 MiB, by time, GCC and Clang alike (P-20, D-319):
  - MessagePack: 1.6 to 2.4 times where values are small, 1.1 for long texts
  - CBOR: 1.4 to 2.0 times where values are small
  - BSON: 1.2 to 1.6 times; deep nesting and long texts about as before
  - UBJSON, Smile, Ion, Avro and bencode: 6 to 23%
- The binary formats are written faster. Against 2.11.0, 1 MiB, by time, GCC and Clang (P-20):
  - records of short texts: CBOR 3.2 and 3.1 times
  - values of many kinds: CBOR 1.5 and 1.7 times, MessagePack 1.5 and 1.8
  - lists of small numbers: 1.04 to 1.6 times, Smile the least
- Very small documents of every text format and of CBOR are read faster, 3 to 22% by time: a short UTF-8 text is checked without a loop, and JSON asks less before its first value (P-20)
- Strings of many escapes are read faster: JSON by 13% with GCC and 6% with Clang, TOML by 5% and 3% (P-20)
- `cf_sink_write` takes bytes that lie in the sink's own buffer: they are read before they are written
- The README is a page to begin with; building, profiles and targets are in `docs/Build.md`

### Added

- `llms.txt` and `docs/AI.md`, for a program that writes code with the library: what to call for what, and recipes that the tests build and run

### Fixed

- `configforge query --document --nest`: a cell that names a row, and is the key that other rows name, is kept as it is; with a collation those rows were refused
- `configforge codec get`, `set` and `unset` take a path as `query` prints it (`services[1].port`); `set` made a key called `services[1]`
- `configforge query` lost rows of a table that TOML or INI opens in several places (`[s.a]`, `[t]`, `[s.b]`); they are one table's now

## 2.11.0 — 2026-12-27

### Added

- The settings inside an HTML page are read: `<script type="application/json">` under its `id`, and named `meta` values under `meta`; `.html` and `.htm`, behind `CF_WITH_HTML` (D-313)
- `configforge convert --to sql --dialect postgres --copy` writes the rows as `COPY ... FROM stdin`, for `psql` (D-318)
- `configforge query --document` writes a whole SQLite database, a PostgreSQL schema or a script of SQL as one document in any format that holds it; what `convert --to sql` made comes back as the document it was made of, and `--nest` puts the rows of a table in the rows they name (D-317)
- `configforge convert --to sql` writes a document's lists of tables as related tables of SQL, with `--key` for a record's own key and `--ref` for a foreign key; what the tables could not give back is refused by its path (D-316)
- `configforge convert --to sql --shape nodes` writes any document as a script of SQL that makes a table of its nodes, for SQLite or PostgreSQL, with nothing lost (D-315)
- `configforge query --format <name>` writes its rows in every format that is written and has a list of tables, under `--name <key>` where the format needs one (D-314)
- CSV and TSV are read and written: a list of tables under `rows`, its first record the names; `configforge convert --rows <key>` names the list on the other side (D-312)

### Fixed

- A value of a `cf_dom` read from a binary document has its own byte as its place; it had the first value's
- `configforge query --format` refuses text and column names that are not UTF-8; they were written as they were
- `configforge query --format` ends with exit 2 where a long result cannot be written, as on a full disk; it could end with 0. `configforge diff` asks the same of its output
- The YAML writer gives an empty list at the top as `[]`; it wrote nothing, which reads as an empty table
- The one-file `configforge.c`, and sources compiled without CMake, have XML and the editing of documents by default, as a CMake build does; each was left out without a word

## 2.10.0 — 2026-12-26

### Added

- XML in UTF-16 without a mark, in windows-1252, windows-1254 and ISO-8859-9, and with every name that XML 1.0's fifth edition allows (D-306)
- XML is written as well as read: `cf_emit`, the converter and an overrides file take it, and `#text` is the text of an element with attributes (D-308)
- XML names with a prefix are read as written (`xsi:schemaLocation`); a prefix that no open element declares is refused (D-308)
- An XML DOCTYPE without an internal subset is passed over, and nothing is opened or fetched (D-308)
- XML text beside attributes, in an element with no child, is read as the key `#text` (D-308)
- A key may have a `:` inside a name and a `#` at the start of one, in every format, so an XML file with `p:port` or `#text` loads as a configuration; `CF_FOLD_NAMES` makes the keys it made (D-310)
- XML is written with the prefixes that the document declares: `xmlns` and `xmlns:p` are attributes of their element, and a name whose prefix none declares is refused (D-311)

### Changed

- XML is read by the library itself, 1.2 to 4 times as fast as expat; `CF_WITH_XML` is on by default and needs no other library (D-306)
- XML is read faster: long runs of blanks five times or more, references about twice, an element of many names and deep nesting by a quarter or more (D-306)
- A sink without `reserve_work` gets no XML document whose open elements have more than 32 names (D-306)
- JSON is read faster: numbers, escapes, white space, short names and strings, and text past ASCII (D-307)
- Text is scanned sixteen bytes at a time on x86-64 (SSE2), AArch64 (NEON) and WebAssembly (simd128, on in the toolchain file, `CF_WASM_SIMD=OFF` for a runtime without it), by every reader: long strings and text past ASCII two to four times as fast in JSON and XML, white space in JSON 1.8 times; `CF_NO_SIMD` leaves it out (D-309)
- TOML is read faster: whole numbers, arrays and deep `[headers]` about twice as fast, and a table of many keys by a further three quarters (D-307)
- A real of 16 or 17 digits is written ten times as fast with GCC and seven with Clang, with the same text; JSON full of such numbers four times (D-25, D-307)
- Reals are read faster, with one reader of digits for JSON and TOML: twice as fast in TOML, a quarter faster in JSON (D-307)
- Strings with escapes are read faster: four times or more in TOML, twice in YAML, and by two fifths in JSON (D-307)
- YAML is read faster: lists of short values three to four times, mappings of short entries about twice (D-307)
- INI is read a quarter to four times faster, `.properties` a third to nine times (D-309)
- A small document starts sooner, in every format: its codec is found by name without a call (D-307)
- A list of records with a contract loads in about half the time and with two fifths less memory (D-307)

### Fixed

- TOML: a dotted key may add to a table that a header only passed through, `[a.b.c]` and then `b.d = 1` under `[a]`; it was refused
- YAML read from a stream: a quoted value or a block scalar with one very long line took time by the square of its length
- `configforge query`: a node path whose index is past 64 bits is refused; it wrapped round, and named another element

## 2.9.0 — 2026-12-26

### Added

- A map of structs in a program's own struct: `CF_FIELD_TABLES` with the key `server.<name>` and a `CF_FIELD_NAME` in C, and a `std::map` or `std::unordered_map` from `std::string` in C++, of a struct or of values (D-291)
- The same in the other languages: `map[string]T` in Go, `dict[str, T]` in Python, `BTreeMap<String, T>` or `HashMap` in Rust, `Dictionary<string, T>` and its interfaces in .NET (D-291)
- `configforge gen --lang cpp`, `rust` and `python`: names that the user picks are a map, of values or of a struct; they were a comment (D-291)
- `Config.Children` in the .NET binding: the names right under a key
- `cf_fields_define_under` and `cf_fields_read_under`: a program's struct under a key, `cache.a` and `cache.b` from one table; the same in C++, Python, Go, Rust and .NET (D-292)
- `part` and `under` of `cf_file_source_options`: the one table of a shared file that is read, `[tool.myapp]`, and the key that a file is under; `filePart`, `FilePart` and `file_part` in C++, Go, .NET and Rust, two arguments of `file` in Python (D-293)
- `CF_FILE_RELATIVE`: a relative path that a file gives is relative to that file, an included one's to the included file; `x-file-relative` in a schema, `FileRelative` in Python and .NET, `file-relative` in Go (D-294)
- `cf_builder_argument`: the next argument without a dash gives a key, and a list takes all that are left; `CF_FIELD_ARGUMENT` in a struct, `x-argument` in a schema, and the same in every language (D-295)
- `cf_builder_alias`: one more option for a key that a shorthand, a struct or a schema defines; `CF_FIELD_ALIAS`, `x-alias` (D-295)
- `CF_COUNTED`: each time an int's option stands on the command line adds one, `-vvv`; `x-counted` in a schema (D-295)
- Flags of one letter in one word, `-xvf`, the last of which may take a value, `-xp80` (D-295)
- `CF_COMMAND`: the commands of a program, `tool serve --port 80`, each a table of keys with its own options, arguments, required keys and usage; `x-command` in a schema, and the same in every language (D-296)
- `configforge gen`: the completions for Bash, Zsh and Fish offer what the command before the cursor has, and the man page has a line for each (D-296)
- `cf_fields_edit`: a program's struct written back as an edit, only what changed; `Contract::edit` in C++, `SetStruct` in Go, `put` in Python and Rust, `Put` in .NET (D-297)
- `cf_edit_changes`: what the configuration already says goes out of an edit again (D-297)
- `Edit` in the Go and the .NET binding, and `overrides` of a builder in C++ and every binding: a file that the program writes (D-297)
- `--no-tls` works for an alias too (D-295)
- `cf_builder_search_up`: a file looked for from the current directory up to the project's root, which has a `.git` or a marker of the program's own; `CF_TRUSTED_DIR` refuses one that others could have put there; the same in every language (D-298)
- `app_files` in C++, Python and Rust, `AppFiles` in Go and .NET: `cf_builder_app_files`, which they did not have
- `${key:-text}`: the text where the key has no value or an empty one; it may refer in its turn, `${a:-${b:-c}}` (D-299)
- `cf_builder_decoder`: `${name::text}` in a value is what a function of the program's makes of the text, an encrypted password in a readable file for one; C++, Python, .NET, Go and Rust take a callable (D-300)
- `cf_builder_profiles`: `[profile.production]` in a file is over the keys beside it when that is the profile, in every format; in C++, Python, .NET, Go and Rust too (D-301)
- `cf_builder_file_by`: a file that the value of a key chooses, `conf/db-*.toml` for `db = mysql`, whichever source has the value; in C++, Python, .NET, Go and Rust too (D-302)
- `cf_builder_describe`: what a table or a command is for, as a heading in the usage and in man pages, samples, completions and schemas; `CF_HIDDEN` for a key that none of them offers (D-303)
- the usage in C++, Python, .NET, Go and Rust: `usage`
- `CF_NULLABLE`: a null in a document says nothing about the key, and the sources below and the default count; the optional types of every language have it (D-304)
- relations of the keys within each table of a list or a map, `peers.*.key` requires `peers.*.cert`, in `cf_builder_relation` and in a schema's `items` and `additionalProperties`, `pattern` included (D-305)

### Changed

- A command line that is refused says which argument and why, `argv[2]: '-x' is an option, and the letter behind it is none`; it was "source 'cli' could not be read" (D-295)
- An overrides file has a list that is written with its length as an array, `[1, 2]`, where its format has one; it was a table of `0`, `1` and `count`, and a list could not become shorter (D-297)
- An `Edit` in Rust and Python keeps what its configuration was built from, and may outlive it
- a schema's `description` of a table is read, and stands in the usage and the samples (D-303)
- `server: null`, or `server:` with nothing under it, is an empty table and no unknown key (D-304)
- a table that a schema requires and lets be null asks for its keys once one of them is there (D-304)
- a file is read through one descriptor, with a `fstat` before and after the read: 5 system calls for a load, which were 12
- a program's struct is defined with the room for all of its keys at once, and each key of it is looked up once for the check and the writing
- what an exported file holds in the clear is said in the Guide; a new file with the value of a sensitive key has mode 0600
- a text whose definition has a length or a pattern is refused with a NUL in it, and so is an argument of a response file
- each include counts 128 bytes against the budget of the document that has it
- a control character of a file is shown as `\n` or `\x1b` in `explain`, a difference and a message
- a refusal at the place of a value says where it is and no longer what is there, in YAML, HCL, KDL, property lists, INI, `.properties` and `.env`
- one load takes 14 µs where it took 23 (24 settings, a TOML file, the environment and the command line), less than libconfig, libConfuse and libucl take in the same comparison (docs/Performance.md)

### Fixed

- Python: a settings class loads under Python 3.15, whose `dataclass()` no longer leaves a text in `__doc__`
- a named pipe as a configuration file: one that was made more than a second before its writer wrote was read a second time, and the program waited for a writer that did not come
- `configforge gen`: a description whose lines end with CR, NEL, LS or PS is comments only in a sample
- a difference treats a key as sensitive when either side's contract does
- a document with many unknown keys beside many sensitive ones is read in a time that has a bound
- `Edit::set` in C++ refuses a `std::string` with a NUL in it; it wrote the part before it
- `configforge.hpp`: a `std::vector<std::string>` with the default `cf::own` compiles where `-Wrange-loop-construct` is an error
- a key written into an overrides file that has a null where the key's table or list is to be: the write was refused, and the null gives way now

## 2.8.0 — 2026-12-25

### Added

- `configforge codec` reads Protocol Buffers, Thrift, FlatBuffers and Cap'n Proto documents by a compiled schema: `--schema`, `--message`, `--as` and `--unknown`, in every command that only reads (D-275)
- `CF_FIELD_LIST` and `CF_FIELD_RULE`: a field of a program's own struct is an array with its count, or has a function that takes or refuses its value (D-276)
- `CF_FIELD_TABLES`: an array of structs in a program's own struct, each filled from a table of its own (D-277)
- `configforge gen --lang cpp`: a list is a `std::vector`, of its values or of a struct for each table, and `read` fills all of `Settings` in one call (D-278)
- `configforge gen --lang rust` and `--lang python`: a list is a `Vec` or a `List`, of its values or of a struct for each table (D-278)
- `configforge gen build --target c` writes an array of tables as an array of structs with its count (D-279)
- `configforge gen schema --from` drafts an array of tables by the members of all of them; it was left out (D-280)
- The weekly benchmark compares whole configuration libraries: one program with a file, the environment and the command line, written with ConfigForge, libconfig, libConfuse and libucl (D-281)
- Protocol Buffers extensions: `cf_codec_schema.extend` and `configforge codec --extensions` read those that the descriptor set declares, each as `[package.name]` (D-282)
- `configforge doctor lint` and `doctor diff --schema`: CFD012 also names the keys that a contract and a report do not share; `cf_doctor_contract_file` in the library, `schema` in the Python module, `contract` in the action (D-284)
- `cf_def.format`: a text is an IPv4 or IPv6 address, a host name, a URI, a UUID, a date or a date-time, or refused; in every binding, and `format` of a schema (D-288)
- `"$include" = "local.toml?"` reads a file that may be absent, `"$include" = "conf.d/*.toml"` each file that fits, in the order of their names; `$import` takes the `?` (D-287)
- `cf_builder_env_name`: an environment variable of a chosen name, `PORT` or `DATABASE_URL`, gives a key beside the name made from the key; `x-env` in a schema, `CF_FIELD_ENV` in a table of fields, and a call in every binding (D-285)
- A contract's JSON Schema names parts of itself with `$ref`, and `anyOf` of something and `null` is optional, so that the schemas pydantic and schemars write are read (D-289)
- `cf_def.step` and `CF_UNIQUE`: a whole number is a multiple of another, and a list has no value twice; in every binding, and `multipleOf` and `uniqueItems` of a schema (D-289)
- A definition of `server.<name>.host` holds under every name that a user gives, `[server.alpha]` and `[server.beta]`, with its type, default and whether it is required; `additionalProperties` with a schema says the same (D-290)
- `CF_REL_AT_MOST_ONE`: of several keys one is given or none; in a JSON Schema a `not` of two keys (D-286)

### Changed

- A schema's `format` that is `ipv4`, `ipv6`, `hostname`, `uri`, `uuid`, `date` or `date-time` is held to, where it was read past (D-288)
- TOML: a number has any number of digits; one of 40 characters and more was refused with "too many digits", also where its value fits (D-274)
- Reading the environment passes over a variable without the program's prefix at its first byte; a whole `cf_load` in an environment of 200 variables takes half the instructions of 2.7.0
- The eight functions that were experimental in 2.7 are promised as they are: the live reader's five, `cf_file_replace_deferred`, `cf_file_sync_directory` and `cf_schema_codec_sized` (D-283)

### Fixed

- `configforge gen --lang rust`: a real is a field of the struct, where it was a comment, and a key `_` no longer makes a module that does not compile
- A schema with `required` and no `properties` is refused, as a name in `required` beside other properties is; it was read past
- An array with an empty table in it, `[{"a": 1}, {}]`, is written as that array; `cf_emit`, `cf_doc_emit` and `gen build` wrote a table with `count` and the indexes that had a key. INI, which holds arrays of values only, refuses it as any array of tables
- `CF_PROFILE=misra` builds with optimization: its stack budget of 1,024 bytes was less than what the Protocol Buffers and Thrift readers take

## 2.7.0 — 2026-12-25

### Added

- `CF_WITH_MEMBERS=OFF` leaves out the contract for the tables of a list, 8 KB of `minimal`; a definition with a `*` is then refused by name (D-273)

### Changed

- The mutation run of a large pull request ends with the score of what it reached and names the tests it did not, where it was cut off without a result
- The library's sources: 858 MISRA reports are undecided where 2.6.0 had 6,009, by parentheses, unsigned constants, conditions that are comparisons and one declaration a line, which leave the compiled code as it was, and by reasons written for the rest

### Fixed

- YAML: a line indented by more than 2,147,483,645 columns is refused with "the indentation is too long"; the column went round, and keys below another were read as keys of the top
- `configforge-gen build --target c` refuses an empty list of tables, as it does a full one, where it crashed
- What `configforge gen` writes in C and C++ for a schema with a list of tables compiles as C++11 and later; its check of the keys refused their `*`

## 2.6.0 — 2026-12-25

### Added

- Thrift: `CF_WITH_THRIFT`, a reader of a message in the binary or the compact protocol, by the JSON that Thrift's compiler writes of its description (D-264)
- FlatBuffers: `CF_WITH_FLATBUFFERS`, a reader of a buffer by its compiler's binary schema, every offset checked (D-265)
- Cap'n Proto: `CF_WITH_CAPNP`, a reader of a message, plain or packed, by its compiled schema (D-266)
- `configforge select`: the values at the paths that are named and no other; and `configforge redact`: a copy with the named values masked or taken out, never over the document itself (D-267)
- `--decode /path=format` in `combine`, `split`, `patch`, `select`, `redact` and `convert`: a text that is itself a document, as in a Kubernetes ConfigMap, opened, changed and written back as a text, or with `--promote` left a table; `--embedded-depth` for a document in one of those (D-268)
- TLV layouts: `kind = CF_TLV_KLV` reads KLV (SMPTE ST 336), the metadata of MXF files and of video: 16-byte keys, universal and local sets (D-147)
- A program's own check in the contract: `cf_def.check`, asked of each value where its range is, whose refusal has the key and the place; `Check` in Python and `Def::check` in Rust (D-269)
- A contract for the tables of a list: a definition of `upstream.*.host` holds in each, with its type, range, default and whether it is required, read from a schema and written to one; a `std::vector`, `list`, `Vec`, slice or `List` of a struct in the one-call `load` of C++, Python, Rust, Go and .NET (D-270)
- `CF_FOLD_NAMES`, a flag of a file, a document or a drop-in directory: names that are no keys are made into keys by one rule, `Label` into `label` and `creation date` into `creation_date`; two that are one key are refused with the place of each (D-271)
- Go and .NET: `Builder.App(name)`, compression by name and the stream flag of a file, an example each and a start page, tested on three systems (M-2, M-4)
- The registries: a wheel for each platform, trusted publishing for Python, Rust, .NET and Go, a Homebrew formula, and an install on a clean machine in CI (M-22, M-24, M-26)
- Recipes for Meson, Bazel, conda-forge, ESP-IDF, PlatformIO and Zephyr, written by one script and built by CI (M-27, M-28)
- Recipes for a reload's events as OpenTelemetry log records and for a report judged by OPA and by CUE (G-7)
- A playground in the documentation: the library as WebAssembly, in the reader's own browser, which sends the text nowhere (G-8, D-162)

### Changed

- `cf_load`, `cf_fields_define`, `cf_fields_read` and `cf_where`, experimental in 2.5, are promised; the first three take the size of an entry after the table's length, which `CF_FIELDS_OF` gives (D-272)
- The library is larger: `default` by 62 KB (three readers are 41 of them), `minimal` by 19 KB and `embedded-json` by 17 KB, for the contract of a list's tables, checks and folded names
- A contract without a list is not asked about lists, so a large document of a program that defines none is loaded in less time
- .NET: `[Secret]`, `[Restart]` or `[Range]` on a section is refused by name, where it was not looked at; the mark is its properties'

### Fixed

- Python, Rust, Go, .NET and C++: a list of structs that is marked as a secret is refused by name, where the mark was not looked at; the mark is its members'
- Python: a check or a log function that is left by an interrupt or `SystemExit` raises it where the library was called
- .NET: a `decimal` keeps the document's digits, where it was read through a `double`; a record struct's parameters have their defaults
- `configforge codec convert`: a number of more than 17 digits keeps them from one text format to another, and one that a format rounds is reported
- `configforge codec combine`, `split` and `convert`: a table that a change leaves empty is reported and left out where the format has none
- No room for the length of an array is an error of memory, where it was one of the key

### Security

- `Get` of Go and .NET says of a secret that is not of the type asked no more than `Load` does
- The time `configforge codec` takes for a large table no longer depends on its names

## 2.5.0 — 2026-12-24

### Added

- BSON: `CF_WITH_BSON`, read whole or as a stream, written and edited, held to the MongoDB bson-corpus (D-142)
- UBJSON: `CF_WITH_UBJSON`, read whole or as a stream, written and edited (D-142)
- Smile: `CF_WITH_SMILE`, with shared names and texts read, whole or as a stream, written, edited and detected (D-142)
- Amazon Ion: `CF_WITH_ION`, a reader of the binary form with its symbol tables, whole or as a stream, detected (D-142)
- Bencode: `CF_WITH_BENCODE`, a reader, whole or as a stream (D-142)
- Property lists, Apple's: `CF_WITH_PLIST`, a reader of the binary form and of the XML form, the latter without an XML library; a `.plist` file may be either (D-143)
- HCL: `CF_WITH_HCL`, a reader of `.hcl` and `.tfvars` files as far as they are values (D-144)
- HOCON: `CF_WITH_HOCON`, a reader of one document (D-145)
- KDL: `CF_WITH_KDL`, a reader of version 2 (D-146)
- Avro: `CF_WITH_AVRO`, a reader of the object container file, whole or as a stream, detected (D-148)
- Protocol Buffers: `CF_WITH_PROTOBUF`, a reader of a message by the program's descriptor set, through `cf_schema_codec` (experimental, D-262)
- TLV layouts: the order of the three fields, widths of 1 to 4 bytes, an implied length and a packed head (D-147)
- Python: `cf.load(Settings, app="myapp")` fills a plain dataclass in one call. A field's name is its key and its default the default; `Annotated[int, cf.Range(1, 65535)]`, `cf.Secret` and `cf.Doc`, `Literal`, `Enum`, `Optional`, `list`, `pathlib.Path` and `timedelta` are read; a `Config` is a context manager (Y-51, D-256)
- Rust: `configforge::load::<Settings>("myapp")` fills the program's own struct in one call. `settings!` takes nested structs, enumerations, `Option`, `Vec`, `f64`, `Duration`, `PathBuf`, `Secret` and `Text<T>` for any `FromStr`; a field without a key has its name as its key, one without a default is required, and its documentation is the key's description (Y-52, D-256)
- Rust: the feature `serde`, off by default: `cfg.deserialize::<T>()` fills any `Deserialize` type and names the key and place of a value the type does not take (Y-52)
- Rust: `Def::real`, `Def::duration` and `Def::description`, `Config::place` and `Config::description`, `Error::exit` (Y-52)
- C++: `cf::load<Settings>("myapp", argc, argv)` fills the program's own struct, whose `CF_FIELDS` names each member once: sections, enumerations (`CF_ENUM`), `std::optional`, `std::vector`, `std::chrono` durations, paths and types made from a text; `cf::try_load` where nothing is thrown, `cf::Contract<S>` for a program that keeps its `Config`; no macro with C++26's reflection (Y-53, D-256)
- Go: `configforge.Load(&s, "myapp")` fills a struct whose tags are its contract (`cf:",min=1,secret"`, `default:`, `doc:`): sections, pointers, slices, `time.Duration` and any `UnmarshalText`; `Get[T]`, `GetOr[T]`, `ErrMissing` and `Config.Where` (Y-54, D-256)
- .NET: `Config.Load<T>("myapp", args)` fills a class or a record, with .NET's own attributes (`[Range]`, `[Required]`, `[AllowedValues]`) and `[Secret]`, `[Restart]`, `[ConfigKey]`; `Get<T>`, `TryGet<T>`, an indexer, `Values` and `Where`; and `ConfigForge.Extensions.Configuration`, a provider for `IConfiguration` and `IOptions<T>` with a timed reload (Y-55, D-256)
- C: `cf_load("myapp", argc, argv, CF_FIELDS_OF(fields), &s, &err)` fills the program's own struct from a table with one line a member (`CF_FIELD_UINT(settings, port, "server.port", 8080, 1, 65535)`); `cf_fields_define` and `cf_fields_read` do the same around any builder. A text is copied into its array, never cut, and a member of the wrong type does not compile with GCC and Clang (Y-56, D-256)
- `cf_where`: where the value of a key was set, for a program's own refusal of it (experimental, Y-52)
- `configforge patch`: values of a document set, removed and moved by a list of operations, all of them in order or none, in any format that is written (D-260)
- `configforge alias set`, `list` and `remove`: a name of the user's for a command of ConfigForge and its first arguments, from the user's own configuration directory only and never through a shell (D-261)
- The benchmark measures every format: MessagePack, BSON, UBJSON, Smile, Bencode, Ion, Avro, HCL, HOCON, KDL and both property lists, and CI counts their instructions (D-149)

### Changed

- `cf_feed_mem`, `cf_feed_file`, `cf_codec_decode_stream` and `cf_format_reads`, experimental in 2.4, are promised unchanged (D-259)
- Python: a dataclass field without `setting()` takes its name as its key, where `define` and `read` refused it (Y-51)
- Rust: a `Key` or a `settings!` field of an integer type narrower than 64 bits has the type's own range when it is given none, so a value it cannot hold is refused with its place, where it was read as the default; a range on a `bool` or a text field no longer compiles, where it was ignored (Y-52)
- JSON, JSON5 and TOML hand a string without an escape over where it lies in the document to a sink that sets `CF_SINK_TEXT_LENT`, as the key space and the document tree do: 10% fewer instructions for a mixed JSON document, 7% for TOML, 41% for its plain strings (D-149)
- TOML's strings past ASCII are checked a run at a time, 68% fewer instructions (D-149)
- Strings of KDL, HOCON, HCL and XML property lists are looked through a run at a time: 50, 31, 35 and 19% fewer instructions (D-149)

### Fixed

- The library compiles for WebAssembly (wasm32-wasi) again, and the toolchain file gives a program 1 MiB of stack
- C++: the header compiles without exceptions (`-fno-exceptions`); `cf::Live`'s callbacks made it refuse from C++11 on
- Python: `setting(..., range=(5, 5))` permits 5 alone; a range whose ends are equal was taken for none

### Security

- `configforge codec get` compares a key with the whole of a name, one with a NUL in it too, and gives the later of two members of one name, which is the one a configuration has
- `configforge codec`, `doctor` and `diff` show a control character in a name of a document, U+0080 to U+009F too, as `\x1b` or `\xc2\x80` in the paths of a dump and in every message: a terminal may obey one, and a line's end began a line of its own
- Names that differ only where the hash of the readers' tables did not reach no longer share a bucket: a document made of them was read in time that grew with their square

## 2.4.1 — 2026-12-24

### Fixed

- `configforge combine --on-conflict last` gives each name its last value from three or more documents too: in 2.4.0 a member replaced by a later document could come back once the table of members grew, so a value of an earlier document was written, or a name twice

## 2.4.0 — 2026-12-24

### Added

- An internal engine that changes a document in its own bytes: a value set, added or removed is spliced in, and the result is returned only when it reads back as the document with that change and no other. CBOR and MessagePack are written again and checked the same way (wave 6; F-3a, D-129, D-130)
- JSON, JSON5 and JSONC have their editor: comments, indentation, line endings, single quotes and trailing commas stay (F-3b)
- INI and `.properties` have theirs: an added key goes to the end of its section, with the blanks its neighbours have; a changed or removed `.properties` value takes its continuation lines with it. It is the first time the library writes `.properties` (F-3c)
- TOML has its editor: a value changed or removed in a table, a dotted key, an inline table or an array, and a key added after its table's last one, dotted where the table is written dotted, or under a new header (F-3d, F-3e)
- YAML has its editor, with the built-in parser: a value changed, a member removed or added, in block and flow collections, with anchors, comments, tags that still fit and every other line kept. A value read through an alias is refused by name (F-3f, F-3g)
- TLV documents are edited by their bytes through their layout: the lengths of the nests around a changed entry are written again, and what the layout skips stays as it was (F-3h, D-131)
- `configforge codec get`, `set` and `unset`: one value of a document read, changed or removed from the command line, with every comment and byte around it kept (F-3i)
- `cf_docedit.h`: a program changes a document in its own bytes, `cf_docedit_bytes` in memory and `cf_docedit_open` ... `cf_docedit_commit` a file, with every comment and line around the change kept, or the comments cut on request (F-3j, D-226)
- `CF_WITH_DOCEDIT` (on; off where `CF_WITH_EMIT` or `CF_WITH_DOM` is): the editing of documents left out of the build (L-34)
- `CF_WITH_SCHEMA`, `CF_WITH_INCLUDE` and `CF_WITH_LIVE` (all on): the schema reader, the include and expression layer and the reloading left out of the build; a call into one that is out fails by the option's name (L-34)
- CBOR, MessagePack and TLV read as a stream (`cf_codec_decode_stream`): what is held is the window and the longest value, however long the document (M-6, D-173)
- JSON, JSON5 and `.properties` read as a stream; a string, a number or a line longer than the window is gathered, and a refusal names the place the whole read names (M-7, D-173)
- INI and TOML read as a stream; an array of tables reopened after another table is refused there, as a stream is read once (M-8, D-173)
- YAML read as a stream; `CF_STREAM` for a file source: the file is read a window at a time, and whole where its format has no stream (M-9, D-174)
- `CF_WITH_STREAM` (on; off in `minimal`, `embedded-json` and `embedded-cbor`, whose program is 7 KB smaller for it): the window readers left out of the build, and a stream read whole (L-34)
- `configforge codec train`: a zstd dictionary from files of one kind, and what it is worth on them (Y-49)
- `configforge combine` and `configforge split`: documents of any formats merged into one by their typed values, and one taken apart into files by path, with conflicts named by path and place, `--dry-run`, and nothing written before all of it can be (C-40, C-41, C-42, D-257); `configforge convert` without `codec`
- `configforge codec uncomment`: a document without its comments and otherwise byte for byte (F-3j)
- `cf_lazy.h`: a few values of a large JSON, JSON5 or CBOR document, read when they are asked for and the rest stepped over (`CF_WITH_LAZY`, off in `minimal`; M-15, D-180)
- `cf_format_reads`: the ways a format is read, as events, a tree, a stream, lazily or in situ; `configforge codec formats` and `docs/Formats.md` list them (K-7b, M-17)
- `cf_bench ways`: what each way of reading costs, on JSON and CBOR (M-17)
- `cf_bench lanes-simd`: SSE2 and NEON forms of lanes' operations measured against its word backend; no backend comes of it (P-13, D-169)

- `examples/c/directives.c` and "A format of your own" in the Guide: a daemon's `Directive arguments` file through a codec the program supplies (G-9)

### Changed

- `cf_explain` of a list's or a table's name explains each key it holds; it printed nothing (G-9)
- `cf_file_source_options_init_sized`, `cf_builder_overrides` and `cf_builder_pattern_budget`, experimental in 2.3, are promised unchanged (D-255)
- Fewer instructions than 2.2.0 at 5,000 keys: building from definitions -35%, `cf_emit` -37%, the report -27%, reading JSON, INI, TOML, YAML and XML -3 to -6%, and a small program of the embedded profiles is 4% smaller (L-33)
- lanes, the vector library, is no longer compiled into ConfigForge's libraries, its single file or its Rust crate: nothing called it any more (D-258)
- Reading takes fewer instructions: INI's mixed document -21%, one of records -50% and JSON's -24%, TOML's comments and blank space -68%, JSON's -40%, strings with escapes -16 to -23%, and no document more (P-3, D-258)

### Fixed

- Rust: a `Live` read a change at once, some polls later or never, by what was on the stack: the options were handed over without the member `settle`, which the library then read out of the padding at their end. `Options::settle` sets it, and the library takes it from no struct that ends before it (since 1.3)
- `configforge codec format`, and a conversion into the format read, write what stood without quotes so: YAML's `true` and `80` and TOML's dates came out as texts in quotes, which is another type to other readers (D-257)
- The place of a YAML value whose tag or anchor stands on an earlier line is the value's own, not the end of it (built-in parser)
- A YAML block scalar made of blank lines alone, with a line after it that is not indented more than its key, is read by the built-in parser; it was refused ("an empty line before the content is indented more than the content")
- TOML read by a program's own sink that lends no workspace (`cf_doc_sink.reserve_work`): a table or an array added to an array of tables that is already closed is refused, whatever came between. It was noticed only for the array closed last; otherwise the sink was told of a second array or table of the same name. Two arrays whose last names are the same (`[[a]]`, `[[x.a]]`) are no longer taken for one. More closed arrays than the reader can remember without workspace are refused. A configuration always lends workspace and was not affected.
- `cf_error_set` and the other calls that take `cf_fmt`'s format read `%ld`, `%li` and `%lu`; one was written out and the next argument taken for another, which crashed at a `%s`. After a conversion it does not have, `cf_fmt` reads no more arguments (G-9)
- A program's own codec that gives a line and no file, or no column, has its values placed at `file:line`; the place was dropped, or its column was 0 (G-9)
- A key with two neighbouring letters swapped is one slip for "did you mean", so a short one has its suggestion: `prot`, `port` (G-9)

## 2.3.0 — 2026-12-24

### Added

- `CF_WITH_ZLIB`: gzip through zlib 1.2.13 or later, `cf_gzip_unpacker()` for `cf_unpack`: the framing read by the library, each member's CRC-32 and length checked, under the bound against a bomb (Y-16, D-198). On in the `full` and `server` profiles, which now need zlib
- `CF_WITH_ZSTD`: zstd through libzstd 1.5.0 or later, `cf_zstd_unpacker()`: frames in a loop, decoded into one buffer, a window over 8 MiB refused unless asked for (Y-17, D-199). On in the same two profiles
- With `CF_WITH_COMPRESS`, files, documents, drop-in directories, included files and image files are read compressed, found by a source flag (`CF_COMPRESSED_*`), the last extension or the first bytes; places read `app.toml.gz (gzip):3:5`. `cf_builder_unpacker` takes a method of the program's own (Y-18, D-200)
- `configforge codec detect`, `check` and `dump` read compressed files, `--no-unpack` refusing them; a corpus of decompression bombs and damaged files, `tests/conformance/bombs` (Y-19).
- `lib/compress` streams: `cf_unpack_open` and `cf_pack_open`, the bound checked as bytes flow, and `cf_unpack_chain` that makes one method of several (Y-15b, D-196, D-197).
- `cf_gzip_packer()` and `cf_zstd_packer()` for `cf_pack`: gzip and zstd written the same on every run, with no name and no time. `cf_emit_file`, `cf_write_file` and `cf_write_new_file` pack a path that ends in `.gz` or `.zst`, and `configforge codec convert` and `format` read compressed files and write them with `--compress gzip|zstd` or by the extension of `--out` (Y-20, D-201).
- `lock`, `wait_ms`, `write_attempts` and `read_attempts` of `cf_file_source_options`, and `cf_builder_write_wait`: a write of an overrides file takes the locker the program chose, waits as long as the program says, and is then refused as busy (`CF_E_BUSY`); a store waits the same time for another writer (Y-4, D-188).
- `CF_WITH_INFLATE`: gzip read with no dependency, OFF by default (Y-21-m, D-202)
- `CF_WITH_LZMA` and `CF_WITH_LZ4`: xz and lz4 frames read, each OFF by default; liblzma 5.6.0 and 5.6.1 are refused (Y-22-m, D-203)
- zstd dictionaries, through the descriptor's `data`: `cf_zstd_dictionary` (Y-23-m, D-204).
- `docs/Guide.md` "Small files": when to compress a small file, and what the CBOR writer promises, held by `codec.convert` (G-11).
- `configforge query --stats` and a measured comparison with a staged import, `docs/research/query-cost.md` (Y-46, D-246).
- `configforge query` reads PostgreSQL through a connection profile, built with `CF_WITH_PQ`: read-only, the password only in the environment, and a condition sent to the server only where it is judged there as here; `--pushdown on|off`, `--explain` (Y-45, D-246).
- The schema's `pattern`, and `CF_REL_MATCHES` for `cf_builder_relation`: a key's text matches a regular expression, checked by an engine of the library's own whose time is bounded, with `cf_builder_pattern_budget` for the bound. `CF_WITH_PATTERN`, off by default, on in the `full` and `server` profiles (Y-39-m, D-218).

### Changed

- A build without `CF_WITH_COMPRESS` refuses a `cf_write_file`, `cf_write_new_file` or `cf_emit_file` whose path ends in `.gz`, `.zst`, `.zstd`, `.xz` or `.lz4` (`CF_E_CAPABILITY`); it wrote a plain document under that name.
- The sixteen functions that were experimental in 2.2 are promised for the rest of 2.x, unchanged: `cf_baked_*`, `cf_builder_relation`, `cf_builder_errors` and `cf_error_options_init`, `cf_image_write_with`, `cf_image_verify` and `cf_image_manifest`, `cf_write_new_file`, `cf_codec_check`, `cf_inspect_file` and `cf_check_file` (D-254)
- A program linked with `--gc-sections` no longer carries the check of relations, SHA-256 or the build's events unless it asks for them: 8.9 KB less in an `embedded-json` program (L-33)
- An overrides file that `cf_write` makes to hold a sensitive key is made with mode 0600 (POSIX), whatever the umask; a file that is there keeps its mode (F-9)
- `configforge query` puts a source's rows in the coordinator in one transaction: a third of the time it took for 66,000 rows, and a third off the whole run.
- An overrides file that changed under every attempt of a write, and a store another writer holds, are refused with `CF_E_BUSY`, not `CF_E_SOURCE` (Y-4)

### Fixed

- `CF_OPTIONAL` excuses a source that is not there, as documented, and no longer one that is there and cannot be read: a file without permission, a directory in a file's place, a store that does not open (files, `.env`, drop-in and secrets directories, stores, replayed reports)

## 2.2.0 — 2026-12-23

### Added

- `gen build --target c`: a configuration as plain typed C89, with no library to link; `--target c-baked`: as constant tables with their origins, read by `cf_baked.h` (experimental) from `configforge_baked`, a library of its own with no parser (Y-27, D-208)
- `cf_builder_errors` (experimental): every error of a build with its place, as `cf_error`; `gen build --json` and `gen check --all` print them (Y-28, D-209)
- `cf_builder_relation` and the schema's `dependentRequired`, `if`/`then`, `oneOf` of `required` and `x-configforge-atleast`: relations between keys (Y-30-m, D-211)
- A Guide section and `examples/frontends/` on putting CUE, Pkl, Jsonnet, Dhall, Nickel or KCL in front of `gen build` (Y-31)
- `configforge gen build`: files of any format made one configuration by rank under a contract, and written as an image, a report or a file, the same bytes for the same inputs (Y-24, D-205)
- `gen build --runtime`: a required key that no file gives and no source of the program's run may set is refused, a `${...}` that needs the run is refused, and the keys the run cannot change are listed (Y-25, D-206)
- `gen build --manifest`: the inputs and the contract with their SHA-256, the open and the sealed keys and the output's digest, as JSON (Y-29, D-210); `--manifest-in-image` keeps it in the image, `cf_image_write_with` and `cf_image_manifest` are the calls (Y-33, D-213)
- `gen build --file <build file>`: the sources, the ranks and any number of targets described in a file, in any format the library reads (Y-32-m, D-212)
- `cf_image_verify`: an image read in place is held to the digest it was written with (#338)
- `"x-sources"` in a JSON Schema: which sources may set a key, read as the definition's policy and written by `cf_schema` (Y-25, D-206)
- `CF_IMAGE_CONFIGURED`: an image of only what a source set; `gen build` leaves defaults out and refuses a secret unless `--include defaults` or `--include secrets` asks (Y-26, D-207)
- The blob's file reader proved up to a bound: `tests/proofs/proof_blob_file.c`, a CBMC harness that `verify -DEXTRA=proofs` runs, shows that for every file of up to 8 bytes, whatever size from -1 to 24 bytes the system reports for it and however it is read in pieces, `cf_blob_file` reads and writes nothing outside its buffers and returns a blob whose `p[n]` is a NUL. The first buffer's size is `CF_BLOB_FIRST_CAP` (4096 by default), so the harness can set it small (K-3a; docs/Safety.md).
- The INI reader proved up to a bound: `tests/proofs/proof_ini.c` shows it for every document of up to 6 bytes and a sink that may refuse any call (K-3b, D-136; docs/Safety.md)
- 81 known weaknesses of 18 other parsers, each a test here: `docs/compliance/known-weaknesses.md` names the CVEs and issues, and `gate.weaknesses` fails a row whose test is missing or not run (K-2, D-135)
- `configforge diff --all --schema`: a drift line says which files hold a value the contract refuses and whether the key is secret (C-12, D-247)
- SHA-256 as an option of the fingerprint: `cf_builder_fingerprint(b, CF_FP_SHA256)` makes `cf_fingerprint_text` and the report's `"fingerprint"` `sha256:` and 64 hex digits over the same entries as FNV-1a, with explicit field lengths; `cf_fingerprint` stays FNV-1a, and Doctor names two reports of different kinds with CFD020 (M-32, D-184)
- `fuzz_tomldiff` (an exploratory test target, run by hand and nightly in the `diffs` job, no change to a library): the same bytes to ConfigForge's TOML reader and to tomlc17, which aborts on a difference that `tests/fuzz/tomldiff.known` does not document (K-4b, D-137).
- `configforge query`: a read-only SQL query over documents and a SQLite table, built with `CF_WITH_SQLITE` (Y-43, D-246)
- `configforge query --emit-sql standard`, the binding manifest and `source()` (D-246). The statement is held to a documented subset of standard SQL, which the tool now parses itself: `coalesce`, `length`, `lower`, `upper`, `abs` and other constructs outside it are refused, and `LIKE` compares case. `--max-rows`, `--max-input-bytes` and `--timeout-ms` lower the limits (Y-44)
- A guide to the serialization SDK, linked from the README: what it needs, the formats to choose, a first program (`examples/serialize_sdk`), sizes and common errors. CI builds, moves and uses a JSON-only SDK, static and shared, and a static one with XML (#266)
- `docs/Tools.md`, "From C": the calls behind each command, and `examples/c/documents.c`, a program that does with them what `configforge codec` and `configforge diff` do, held to their output by a test (L-32)
- The CWE table (docs/compliance/Cwe.md): each weakness with what holds it, held by gate.cwe (D-253)

### Changed

- The writers of JSON, TOML, YAML, INI, CBOR and MessagePack are files of their own (`<format>_emit.c`), and a build without `CF_WITH_EMIT` links none of them (X-19, D-150)
- Helpers the readers wrote again are held once in `lib/text` and `lib/numeric` (X-20, D-150)
- Keys are compared many bytes at a time: a program of 100 to 1,000 keys is defined in about a quarter less time
- The TOML reader takes up to a third fewer instructions on a document of many keys: the names it has seen are hashed a word at a time
- The readers are faster: JSON of tables and short values at 295 MiB/s where it was 197, CBOR at 318 where it was 162, a document of long strings in a fifth of the instructions in JSON, YAML and TOML and a tenth in INI. Strings are taken eight bytes at a time, and integers are written two digits a division. A YAML document of aliases inside anchors takes 44% fewer instructions and does not copy a repeated text again. Loading a file into a configuration takes a tenth to a sixth fewer instructions for the places and the order of its keys. A document of nothing but escapes takes 1 to 3% more
- Reals are read and written with a fraction of the work, to the same digits: `3.25` in 8 ns where it took 28, a 17-digit real in 82 ns where it took 470, and the smallest and largest written in under 1 us where they took over 20
- `gen check` writes a refused value's file, line and column before the reason, as it does for a file it cannot read
- The TOML reader refuses a bare key with a byte past ASCII by saying so ("a bare key holds only ASCII letters, digits, '_' and '-'; quote it") rather than "expected a key", and a quoted key too long to hold as "the key is too long" rather than in the string scanner's words (K-4b)
- Seventeen of the eighteen functions that were experimental in 2.1 are promised (`CF_API`) under their names: `cf_builder_app_files`, `cf_profile`, `cf_builder_file_with`, `cf_file_source_options_init`, `cf_extensions_parse`, `cf_builder_track_misreads`, `cf_tracks_misreads`, `cf_misreads`, `cf_misread_at`, `cf_serve_report`, `cf_serve_options_init`, `cf_format_at`, `cf_unit_options_init`, `cf_unit_duration_get`, `cf_unit_size_get`, `cf_unit_parse` and `cf_unit_format` (D-252)
- The unit table reader is `cf_unit_table_read`, and `cf_unit_table` has `size` as its first member, set to `sizeof(cf_unit_table)`; a table whose `size` does not reach its last member is refused, so the table can grow in a later 2.x. 2.1's experimental `cf_unit_table_parse` is removed: a program built against 2.1 that calls it fails to load, rather than having its table read at the new offsets. Its source renames the call and sets `t.size = sizeof t;` (D-252)
- `cf_builder_app_files`, `cf_tracks_misreads`, `cf_misread_at` and `cf_serve_report` are `CF_NODISCARD`, as every promised function that answers `cf_bool` is (D-252)

### Fixed

- The release's static Linux archive takes musl's licence text from the repository, not from musl's server at build time
- An included path is held to its root when the root is above the working directory, too; under `CF_TRUSTED_DIR` an included file and the directories on the way to it are held to the rules of the drop-ins
- `${...}` of a key that is not defined and is named almost as a sensitive one is refused from a key that is not sensitive, as one of the sensitive key itself is
- A schema's `writeOnly` and `deprecated` that are not true or false are refused; `cf_schema` leaves out a relation that compares a sensitive key with a value, as it leaves out its default; a default outside its range is refused without the number when the key is sensitive
- `cf_image_verify` and a load refuse an image whose entries share their text or whose candidates go back, and every reader a string that does not end in its NUL (docs/ImageFormat.md)
- Replacing a file on POSIX keeps its owner and group where the program may give files away; where it may not, the group's permissions go when the group is another
- On Windows every program takes a path its code page cannot spell: `codec`, `diff`, `doctor`, `gen` and `query` take their arguments as the C runtime has them in UTF-16 and open the files they name by them, as the front door and the library do
- `configforge query`: a schema's and a table's name have no case, as in SQLite: `Cfg.x` and `cfg.y` are of one schema, and `MAIN.t` is `t`
- `cf_defs_apply` with no error to write to no longer reads one after a reference that names nothing
- A schema's `if` refuses a `const` or an `enum` value of another JSON type than the key's: `"1"` was taken for the integer 1
- `gen build --target c` tells a table with a `count` and index members from a list as every writer does, and refuses a list with a null, which it had shortened; its manifest names the header and the source, each with its own SHA-256; with `--json` the list has the reason a target could not be written
- `configforge query`: an aggregate only in `HAVING` or `ORDER BY`, without a `GROUP BY`, makes one group; a document's bytes and its reader's memory are given back once `source()` has its rows; two tables of one name in two schemas need no alias, and the export keeps them apart
- A range with one end shows that end alone, `..65535` or `3..`, in a refusal, the help, the man page and the hover text; the other was the smallest or largest number there is (#341)
- `cf_dom_write` to TOML writes the tables of one name as one wherever they are, and refuses a value whose name came before; it wrote both, which no TOML reader takes (#340)
- `cf_explain` and `cf_diff_text` show a text longer than a key may be whole; they showed it as `""`
- `expr`: a `${` in an expression that opens no reference is refused with its column, and what an expression makes on the way counts toward `CF_EXPAND_TOTAL_MAX`; each is evaluated once
- A value with a reference keeps what follows a NUL byte
- `cf_emit_file` wipes its copy of the document before releasing it
- `cf_image_load`, and a source made of an image, compare the image's digest as its format said they do: an image whose values changed after it was written is refused, where it was loaded. A key that only refused candidates had is loaded as no value, not as a null (#338)
- A number whose exponent has seven digits or more beside a run of zeros about as long is read right: the exponent was cut to six digits, so `0.` and 99,999 zeros and `1e1000000` was read as 1.0, and `0.` and a million zeros and `1e1000001`, which is 1, was refused. Text of more than 290 digits is read as the nearest double, also at a halfway point, where it could be one unit in the last place off; and a real is written in the shortest text that reads back in the few cases (one in some seven thousand) where it had a digit too many. A well-formed number past a real's range is refused with `CF_REASON_NUMBER_RANGE` in JSON and TOML, no longer as malformed (#323)
- The built-in YAML reader reads a double-quoted value whose `\L` or `\P` escapes make it longer than the document, which it refused: it now borrows up to about one and a half times the document as work room, so an arena sized for YAML at the document and one byte is too small (K-4b)
- The libyaml reader reads a document that starts with a byte order mark, which it refused; line 1's columns no longer count the mark (K-4b)
- On Windows `cf_cli_args` and `cf_app_builder` use the `argv` they are given when it is not the process's own, which they ignored: a binding's argument list is read, and a script's `explain` counts from the script (#319)
- The Python binding refuses a text or a key that holds a NUL character with a `ValueError`; it was cut there (#317)
- A value without a definition that is written `0.25`, `-0.5`, `0.0` or `0e1` is a real, as `1.25` is; it was read as text. `08`, `0755` and `00.5` stay text (D-24, #316)
- A key's policy, and the check of a write against it, name the source a value came from by its origin, not by the first source of its rank
- `explain`, the report, `cf_diff_text` and the reload events name each value's own source when sources share a rank, and a derived configuration keeps it for what it inherits (#332)
- A value refused for its `${` stays refused in a derived configuration and after a live reload that keeps a `CF_RESTART` key; it came back as selected (#329)
- `CF_LIST_APPEND` lists of two sources that share a rank are appended, in the order the sources were added; only one of them was kept, the rest dropped as truncated (#330)
- An environment variable whose name is 256 bytes or longer sets its key; it was skipped without a word, though the key itself was valid (#331)
- `cf_live_reload` and `cf_live_poll` compare the values themselves, where two configurations whose digest text ran together were reported unchanged; unknown keys are compared with the secret definitions only, not every definition; and a `cf_write` of thousands of deletes to an overrides file takes time in proportion to the batch, not to its square (#333)
- `--out` of `codec convert`, `format`, `recode`, `gen`, `gen schema` and `gen hover` replaces the file whole or not at all and removes nothing, so a failed run keeps the old file and `gen` may write over its schema; `recode` refuses its input by any name (#324).
- Every tool exits 2 when standard output did not take what it printed, and when standard input cannot be read, which was an empty input; `gen check` exits 2, not 1, for a file it cannot read and for a seventeenth file (#325).
- Python: `define` without `type=` takes the type from the default, so `"007"` stays a text; an integer too wide for C raises `OverflowError` instead of wrapping; a `gen --lang python` field for a `__name__` key is `k__name__` (#326).
- `diff`: a key written again replaces all that was under it, as `convert` reads it, so `{"a":{"x":1},"a":2}` holds no `a.x`; a document with many keys in a deep table is no longer refused for memory, and a refusal for memory says so (#327).
- `gen`: a C++ key or `--name` that is a macro or type of the includes, and a `--name` that is a keyword, no longer make a file that does not compile; an option given twice is refused; `gen schema --from` and `--lang cpp`/`rust` take time that grows with the number of keys, not its square (#328).
- `cf_dom_write` to TOML or INI writes a table's values before the tables whose headers would take them, and TOML gets the tables of one name at the top as one; the TOML and INI encoders refuse a value that comes after a header which would take it, where they wrote it into that table (#334)
- The YAML writer escapes U+2028 and U+2029 in names and values: written raw, a YAML 1.1 reader (libyaml, PyYAML) took them for line breaks, changing the value or refusing the document (#335)
- The TOML writer refuses a key whose path is longer than its reader takes, `CF_KEY_MAX - 2` bytes, where it wrote a document that did not read back; a configuration read with a raised key limit writes its long keys as before (#336)
- A negative zero is written `-0.0`; it was written `0.0`. Of two shortest texts as near to a real, the one ending in an even digit is written, as Python's `repr` does: 2 to the power -25 is `2.9802322387695312e-08`, not `...313e-08` (#337)
- The TOML and INI tree writers refuse a name they cannot spell; TOML writes a name that is not a bare key in quotes, and `configforge codec convert` and `cf_format_holds` know it

### Security

Six faults of 2.1.0, each fixed in 2.2.0 and each tried on both versions.
Moving to 2.2.0 is the fix; only the newest minor version receives them
(SECURITY.md).

- An included file could be outside the directory `root` names, when that
  root is above the working directory (`..`): the path was checked only
  against a root below it. A program that reads a document it does not trust
  with `CF_EXT_INCLUDE` or `CF_EXT_IMPORT` and such a root is affected
- Under `CF_TRUSTED_DIR` a file that a drop-in includes, and the directories
  on the way to it, were not held to the drop-ins' rules, so a file another
  user can write to could supply values
- `${...}` of a key whose name is one letter from a sensitive one was put
  into a key that is not sensitive, and `explain` and a report showed it
- A schema's `writeOnly` that is not true or false (`"true"`, `[true]`) was
  read as absent, so the key was not sensitive and its value was shown
- A key's `policy` was judged by the first source of a rank: with two sources
  of one rank, a source the policy does not name could set the key
- With `CF_EXT_EXPR`, off by default, an expression opened inside another
  (`${= ${=1} }`) in a document ended the program

## 2.1.0 — 2026-12-15

### Added

- `configforge gen hover --schema S --report r.json [--out S.hover.json]`: the contract's schema written again with each key's hover text holding its description, default, range or enum, sensitivity and, from the report, the source and place that set it and what it was set over, value-blind, for yaml-language-server (`markdownDescription`) and Taplo (`description`); no language server of ours (Y-40-m, D-219). The schema reader takes `markdownDescription` as an annotation, so the hover file is still the contract.
- Mutation testing with Mull 0.39.1 over the libraries' sources: `verify -DEXTRA=mutation` and the weekly `mutation` workflow (eight shards, not a required check) run every unit test against `cxx_default`'s mutants and fail when a component's share of killed mutants falls below its floor in `.mutation-floors.txt` (88.6% of 8,457 killed on CI on 2026-12-11, the run the floors come from; the seven unit tests too long for a shard are left to L-11b). `scripts/buildenv/setup.sh` installs Mull's two packages, each checked by SHA-256 (L-11; docs/Compliance.md).
- The seven unit tests the weekly mutation run leaves out run in the weekly `mutation-long` workflow: 56 pieces of one test and one component each (`scripts/check/mutation-long.txt`), reported and not held to a floor; a pull request that changes `lib/*/src` gets the score of the mutants on its changed lines from the `diff` job of `mutation` (L-11b; docs/Maintaining.md).
- The weekly `mutation` run gives each unit test 60 minutes under Mull: a test still running then is stopped with every mutant it started, left out of the score and named in the report, so that a new slow test no longer holds a shard for three hours (L-11b; docs/Maintaining.md).
- `fuzz_jsondiff`: ConfigForge's JSON reader against yyjson under libFuzzer, each difference covered by a rule with its reason in `tests/fuzz/jsondiff.known`; the rule file's reader is shared with `fuzz_yamldiff` (`tests/fuzz/diff_known.c`) (K-4a, D-137). The JSON reader now says "malformed number: out of range" for a number its types cannot hold, apart from the other malformed numbers.
- `fuzz_xmldiff`: ConfigForge's XML reader against libxml2's SAX2 parser under libFuzzer, well-formedness only (accept or refuse), each difference covered by a rule with its reason in `tests/fuzz/xmldiff.known`; libxml2 is optional, off by default, fetched at a pinned commit for the `diffs` job only and linked into that one target (K-4d, D-137).
- libconfig joins the library comparison, in the benchmark only (LGPL-2.1-or-later, never linked into anything shipped): it reads the `mixed` document converted to its own syntax by `scripts/bench/json_to_libconfig.py` (L-15b).
- Frama-C EVA covers the float readers of lib/numeric: `cf_text_to_f64` and the bit conversions, each accepted alarm with its reason (L-14a, D-154).
- Frama-C EVA covers the float printer of lib/numeric: `cf_f64_to_text` and `cf_gen_digits` for every finite double and every buffer capacity, each accepted alarm with its reason (L-14b, D-154).
- `swapped` in `cf_live_options`: a function called on the driving thread after every swap and rollback, for posting to a program's own workers (Y-12, D-194).
- A Guide section and `examples/c/inflate.c` on reading a gzip file through a composed codec with the program's own zlib (Y-14).
- The safety manual (docs/compliance/safety-manual.md), its citations held by gate.manual (D-235).
- `${= ...}` simple expressions in strings, off by default (Y-41-m, D-228).
- `cf_serve_report` and `configforge doctor pull unix:<path>` on Windows 10 and later, over an `AF_UNIX` socket (C-10c-m).
- The README's speed lines are written by `scripts/bench/lead.py` from the weekly benchmark's numbers, wins first and losses after (D-168, P-12).
- `docs/Performance.md` surveys what yyjson, simdjson and RapidJSON do, row by row, with the source and the numbers (D-166, P-10).
- The JSON encoder writes compact text on request (`CF_ENCODE_COMPACT`, D-242). The benchmark page compares JSON print speed for ConfigForge, yyjson, RapidJSON and cJSON using `cfb_compare --mode write` (D-167, P-11, P-11b).
- TOML, YAML, INI and JSON5 write compact text on request too (`CF_ENCODE_COMPACT`), and `configforge codec convert`/`format` take `--compact` (D-243, P-11c).
- Every decision is traced to its tests (L-26b).
- Each release carries its MISRA compliance report (`configforge-<version>-compliance.md`), made from the record and the matrix of the tagged commit (L-12c, D-153).
- The MISRA matrix (`docs/compliance/Matrix.md`): every rule and directive with its status, generated from the record and held by `gate.misramatrix` (L-12b, D-152).
- `gate.misra` refuses a `backlog` record in a public header; the 43 reports left there, each bound to the ABI or the C89 syntax a caller writes, are recorded deviations a user adopts (L-12a, D-151).
- Full comparisons can measure typed native lookup on a deterministic sample
  of mixed-document scalar paths (L-15a); quick comparison cells are unchanged.
- A scalar definition can convert one part of a deprecated setting with `migrate_from_key` and `migrate_from` (C-9-m).
- Doctor reports checked-file candidates for sensitive settings without disclosing their values (Y-37, D-216).
- Doctor names the rules disabled for predicted reports; SARIF includes available columns and stable partial fingerprints (Y-35, D-215).
- CI checks Cortex-M4 component sizes against a dedicated baseline; the README shows the per-part savings on Cortex-M4 and x86-64 (L-18b, D-157).
- The benchmark reports costs that grow with size or stand out among formats (P-6, D-165).
- The weekly benchmark keeps a callgrind profile for five formats (artifact `bench-profile`); `profdiff.py` shows what moved between two reports (P-5, D-164).
- The OpenSSF Scorecard review and its reporting tool show each published check; tagged releases also attest the checksum manifest (P-14, D-170).
- Tagged releases build and attach a checksummed evidence archive; their notes use its manifest to list what is present or absent (M-21).
- `scripts/release/evidence.py` assembles a deterministic evidence pack with a manifest that records missing and unverified inputs (M-20, D-182).
- The target matrix requires a CI job, date and commit for every QEMU test record (L-19b, D-158).
- `gate.trace` checks named decision tests and their generated trace table; missing mappings stay visible (L-26a, D-234).
- `configforge gen` writes a section 1 man page and TOML and YAML sample files from JSON Schema (C-6b, D-119).
- The Guide shows one snapshot per request, SIGHUP reload, a snapshot built before a single-threaded fork, and a private image handoff to an exec'd child, with C examples and a fork regression test (Y-7).
- `conformance.py` compares the `.properties` reader with Java's `Properties.load(Reader)` (`scripts/check/PropsDump.java`): 60 of 61 documents read the same, 3 more differ by design, kept by a floor (`properties-java`; K-1a, D-134).
- `cf_number_options`, `cf_builder_numbers` and `cf_get_number_text`: a number's literal kept on request, with `number_text` in the Python, Rust and C++ bindings (K-10a, D-241).
- `cf_number_options.underflow` and `nonfinite`: a real too small for a `double` refused, and TOML's and YAML's infinities and NaN read as reals and written back, both on request (K-10b, D-241).
- `cf_number_options.overflow` and `CF_OVERFLOW_TEXT`: a number past 64 bits or a `double` kept as its text and written back bare, on request (K-10c-m, D-241).
- `CF_WITH_TEXT_FORMATS` and `CF_WITH_BINARY_FORMATS`: the two families of formats a build can leave out with one option each (X-21, D-150).
- `cf_builder_digest_fn`: a digest function of the program's own for the fingerprint, an HMAC or a hash engine, named in the report (M-33, D-185).
- `examples/c/fingerprint_gate.c` and its Guide section: start only under a configuration approved by its SHA-256 fingerprint (M-34).
- `cf_format_at(i)` (experimental in 2.1): the formats of the table in order; `codec pairs` reads it and `test_detect` holds `detect.c`'s order tables to it (K-7a, D-139).
- `docs/Layout.md`: the helpers the readers write again, with `gate.helpers` (X-18, D-150).
- `gate.decisions`; the card brief and `gate.limits` find a decision in `docs/decisions/` (G-1a, D-159).
- Doctor's CFD023 (`info`): `configforge doctor drift` over 3 or more reports that tracked reads names a defined key that no report read; `--min-reports <n>` sets the floor (Y-38, D-217).
- The Doctor action's `schema:` input names a contract in the repository; the changed-keys comment says per file how many keys are out of range and how many touch a secret, with the flags beside each key (C-3b).
- `configforge diff --all FILE...` lists, for each key that 2 to 1024 configuration files do not all agree on, the groups of files that agree, by position and smallest first; no value is printed (C-4b, D-117).
- `configforge diff --schema S` ends a line with `out-of-range` when the new value is outside what the contract permits and `secret` when the key is sensitive; no value or bound is printed (C-3a, D-115).
- `configforge diff --schema S` compares a key whose definition has a unit by its value in the unit, so `30s` equals `30000ms` (C-1b, D-114).
- `configforge gen check --report`: a predicted, value-blind report from files and a contract, for `doctor lint` (Y-34, D-214). It needs `cf_builder_on_invalid`, a new call that makes a builder go on past a refused value, and `cf_report_info.predicted`, a new last member.
- `configforge_doctor.drift` runs `doctor drift` from Python and returns its findings, as `history` and `blame` do (C-4c).
- jq filters in `docs/Doctor.md` that draw a report's references, renames and sources as Graphviz DOT and as Mermaid, run on a fixture by `doctor.graph_jq` (F-4a).
- The benchmark times `cf_live_get` under threads, and the page shows readers under 1 to twice-the-cores threads (Y-10).
- Doctor's CFD021 (C-8b): a key a program read that its contract does not define, or read as another type, from a report that carries `misreads` (severity warning; `docs/Doctor.md`)
- `configforge doctor drift` can compare source kinds with `--by-source` and read report paths from a file or standard input with `--files-from` (C-4a, D-116).
- `configforge diff` compares arrays of arrays, with each inner array a value named by its index (C-1a).
- CI runs the suite and the sanitizer preset on Linux arm64 (L-19a)
- CI runs the suite for s390x (big endian), i386 and armv7 under qemu-user (L-17, D-156)
- `--profile NAME` or `NAME_PROFILE` (experimental in 2.1, C-7, D-120): `cf_builder_app_files` also reads `config.<profile>.<ext>` beside each base file, ranked just above it (the user's at 19, a system's at 29); `cf_profile` and the report's `profile` are the library's, a `cf_report_info.profile` of the caller's still wins; a name is 1 to 32 letters, digits, `_` and `-`
- `cf_builder_app_files(b, name, format)` (experimental in 2.1, C-11, D-124): a program's system file and `conf.d` and its user's file, read from where its platform keeps them (`$XDG_CONFIG_DIRS` or `/etc` and `$XDG_CONFIG_HOME` or `~/.config`; `%PROGRAMDATA%` and `%APPDATA%`; `/Library/Application Support` and `~/Library/Application Support`), a missing file no error and each path in the report; `cf_app` is unchanged; `examples/c/layers.c` uses it
- `cf_emit_file` writes a configuration to a file whole or not at all, on F-1a's `cf_file_replace`; `examples/c/settings.c` uses it (F-1b, D-224)
- `cf_builder_track_misreads`, `cf_misreads` and `cf_misread_at` (experimental in 2.1, C-8a, D-121): a typed read of a key the contract does not define, or of another type, is recorded without a lock, and the report lists it under `"misreads"`
- A deprecated key's definition can carry a migration (`cf_def.migrate`, C-9): a function run on each value written under the old name, whose result reaches the new key at the same rank, so `timeout_s = 30` becomes `timeout_ms` 30000; `explain()` says `(from timeout_s, converted)`; `examples/c/migration.c` shows it (D-122)
- `cf_serve_report` and `cf_serve_options_init` (experimental in 2.1, C-10a, D-123): one HTTP/1.0 `GET /report` answered on a socket the program's own loop accepted, with the value-blind report; no thread, no state, POSIX
- `configforge doctor pull unix:<path>` (C-10b) asks a running program for its value-blind report over a socket and writes it to standard output. `examples/c/serve.c` answers it from a `poll` loop with `cf_serve_report`.
- On POSIX and on Windows 10 and later, `configforge doctor pull` also accepts
  `http://` and `tcp:` targets on loopback or a private network, with `--timeout` and `--max-size` on all
  three target forms; Windows uses Winsock for the network targets (C-10d-m).
- The CERT C matrix (docs/compliance/Cert.md): every rule with how it is checked, held by gate.cert (D-236).
- The Guide's "At the same time": what is guarded for threads, for several programs and one file, and for a reader of a file being written (Y-1).
- MC/DC measured with GCC's condition coverage and held by a floor (EXTRA=mcdc, D-233)
- `"$include"` and `"$import"` in a file's own syntax, off by default (`cf_file_source_options.extensions`, or the double extension `app.cfx.toml`), under a root and a depth, with the loader a part that plugs in; `cf_builder_file_with`, `cf_extensions_parse` and `cf_file_source_options_init` (experimental in 2.1), `cf_source_vtable.extra_paths` (Y-42, D-228, D-240)
- A unit on an int definition, durations and sizes: `cf_def.unit` takes `cf_unit_duration_get()`, `cf_unit_size_get()` or a `cf_unit` of the program's own (a name, a parser, a formatter, options; `cf_unit_parse`, `cf_unit_format`, `cf_unit_table_parse`, `cf_unit_options_init`, experimental in 2.1), and a text such as `1h30m` or `512MiB` from any source is read as the int in the unit's base, with `explain()` showing it as written (C-2a, D-113, D-222)
- JSON Schema definitions can name `duration` or `size` with `x-unit`. The schema writer preserves the name, reports and generated contracts include it, and `cf_emit` writes the base-unit integer (C-2b).
- `configforge gen` writes Bash, Zsh, Fish and PowerShell completion scripts from JSON Schema (C-6a, D-118).
- The Guide and `examples/recipes/` demonstrate schema checks in the YAML language server and Taplo, plus a Conftest policy with source locations (Y-36).
- `docs/compliance/known-weaknesses.md`: the known weaknesses of eighteen other libraries (libyaml, PyYAML, SnakeYAML, yaml-cpp, rapidyaml, RapidJSON, cJSON, json-c, Jansson, yyjson, simdjson, expat, libxml2, tinyxml2, inih, toml++, tinycbor, libcbor), searched in the NVD and in their issue trackers on 2026-12-12 and counted: 241 CVEs and 1256 issues found, 84 rows, each with its rule R1 to R11 and its state `todo` (K-2a).

### Changed

- `docs/Market.md`: licence and activity of the tools read on their own pages, confdiff's and diffx's features read in their repositories, and the studies read where they could be (G-10).
- The built-in YAML parser's refusal of a block scalar's header at the column of the key above it (`motd:` and then `|` on the next line) says "a block scalar's header is not indented more than its key" where it said "expected a key and ':'" (YAML 1.2.2 8.2.3; K-8.2, D-140).
- Its refusal of a property glued to what follows it, such as an anchor followed by a flow indicator outside flow (`&a:]`), says "a property is not followed by white space"; the message read backwards before (YAML 1.2.2 6.9.2 and 6.9.3; K-8.3, D-140).
- `.properties` reads every one of the 60 compared documents as Java's `Properties.load(Reader)` does; the byte-order mark Java keeps in the first key is a difference by design (D-108), so the comparison's floor is 60/60 and a new difference fails it (K-1b).
- The CBOR reader builds each value's place without a formatted print: 42% fewer instructions on `cbor/mixed` with GCC, 40% with Clang (P-8).
- The Roadmap's finished items are on `docs/Done.md` (G-2).
- `docs/Decisions.md` is the index; each decision is `docs/decisions/D-<n>.md` (G-1b, D-159).
- INI refuses a section deeper than `CF_MAX_DEPTH - 1` tables (31 by default) with `CF_REASON_DEPTH`, matching `cf_format_limits("ini")` (K-5b, D-109)
- a TOML key line whose header path and dotted key together exceed `CF_KEY_MAX - 2` bytes is refused by name (`CF_REASON_TOO_LONG`, "the key is too long"); it was read before and refused later by the key space, and `cf_format_limits("toml")` is now exact (K-5a, D-109)
- `cf_live_generation` reads an atomic and takes no lock (Y-10, D-192)
- A second thread driving a `cf_live` at the same time is refused with `CF_LIVE_FAILED` and `CF_E_POLICY` instead of corrupting its pending state; one atomic increment per driving call (Y-9, D-191).

- `cf_error_place_at`, experimental in 2.0, is promoted to `CF_API` and listed in
  `cmake/configforge.symbols` (D-89).

### Fixed

- TOML binary, octal and hexadecimal integers no longer use the decimal digit buffer; values still must fit in signed 64 bits.

- The TOML reader reports its numeric text limit separately from missing fractional or exponent digits (#204).

- The built-in YAML reader names the cause when a tag's `%` is not followed by two hexadecimal digits at the tag's end (`!!x%4`, `!!x%=`; the bytes were kept as text and the tag refused as unknown) and when a tag's handle between two `!` holds other than letters, digits and `-` (`!%00aw!`; called an undeclared handle). Such documents were refused before and still are. Found by `fuzz_yamldiff`.
- A byte order mark in YAML, as YAML 1.2.2 reads it (D-248): the built-in reader keeps one inside a quoted scalar, refuses one in a plain or block scalar, a comment or an anchor's or alias's name (it was kept as content), reads one before a `---` as the start of the next document, and reads one followed only by blank or comment lines at the stream's end; the YAML writer writes U+FEFF as `\uFEFF`.
- The XML reader refuses an XML declaration whose version is not `1.` followed by digits (XML 1.0 section 2.8, #205). ConfigForge checks this when Expat does not already reject it. XML-enabled builds use Expat's new location API starting with Expat 2.9 without dropping support for older Expat versions.
- Wide floating-point builds use the exact decimal conversion path to avoid double rounding, including on x87 (K-12).
- Staged verification carries the base commit ID into its index archive and checks the reported version (L-13).
- The built-in YAML reader preserves an unterminated block scalar without appending a final line break.
  yaml-test-suite L24T/01 expects one there, so the conformance run lists it in `YAML_DESIGNED` with its reason (YAML 1.2.2 8.1.1.2) and the built-in parser's values floor is 109 of 109 (K-8.1 decided (A), 2026-11-27).
- a system error's text no longer comes from `strerror`, whose buffer threads may share (K-9k, D-239)
- the YAML reader reads a block scalar's header before looking for a second `: ` on the line, so `motd: |# a: b` is refused with the header's message (K-8b)
- the TOML reader reads an array of tables reopened after another table, as TOML 1.0 and 1.1 allow: `[[a]]` again after `[b]`, and `[a.s]` into `a`'s last element after one (which was read as a table `a.s` beside the array). With a sink that lends workspace, a document with `[[` is read twice, the second time in an order that keeps each array together; each value keeps its own line. A sink without workspace still refuses the reopened `[[a]]`. Found by `fuzz_tomldiff` (K-4b, K-4e)
- `configforge gen check --report` with several files names each candidate after its own file: every file used to share one rank, so the report named them all after the first (#241)
- two sources at one rank (two files a program adds at `CF_RANK_USER_FILE`) are named apart: `explain()` and the report named every candidate of a rank after the first source of that rank, so the later file's winning value carried the earlier file's name and a source that supplied nothing was hidden; a candidate now records the source that gave it (`cf_candidate.origin`, D-249)

## 2.0.0 — 2026-11-28

### Added

- `Thread:`, `Signal:` and `Alloc:` lines beside a function's guarantee, the weakest by default, checked by `gate.guarantees`: a word it does not know, and a `Signal: safe` or `Alloc: none` on a function whose call data reaches an allocator, a call through a pointer, stdio or a lock, are refused; `docs/Guarantees.md` lists the three columns, and the `cf_get_*` and `cf_try_*` readers and `cf_key_valid` are the first to carry them (K-9h, D-238).
- A table in docs/Guarantees.md of what holds across fork, callbacks, a crash and exec, each row with its test; `gate.guarantees` refuses a row naming a test that does not exist (K-9i).
- `cf_error_set_long`: as `cf_error_set`, with each of the three texts allowed a cap of bytes (0, none) and a text past the old arrays' size held in a block the error owns (M-11b, D-176).
- An allocator that refuses the nth allocation, swept over every load and write path (`tests/support/cf_oom.h`), and `gate.oom`, which refuses a public load or write function with no sweep case or excuse; `cf_file_options` gains `allocator` (K-9b, D-237).
- `cf_error.offset` and `cf_error_place_at` (experimental in 2.0): a refusal's byte offset,
  as a number, in the JSON, JSON5, TOML, YAML, INI, properties, XML, CBOR and TLV readers;
  `(size_t)-1` when a reader has none (K-6a, D-138).
- `docs/Guarantees.md` and `gate.guarantees`: every public function states one failure
  guarantee (nothrow, strong or basic) in its header comment, and no library source ends
  the program (K-9a, D-232).
- Failure guarantees written for the allocator, the error, the value, the file layer,
  the text helpers and the format readers (K-9d).
- Failure guarantees written for every call of `configforge.h` (K-9e).
- Failure guarantees written for the source and key-space calls (K-9f).
- Every public function states one failure guarantee; `gate.guarantees` refuses one that does not (K-9g). The to-do list `scripts/check/guarantees_todo.txt` is gone.
- `cf_builder_sizing` and `cf_sizing_options`: manual, semi- and full-dynamic sizing,
  recorded in the configuration and read back by `cf_config_sizing`; manual, today's
  limits, is the default and nothing changes with it. The new build option
  `CF_FIXED_LIMITS` (on in the `minimal` profile) refuses the other two with
  `CF_E_CAPABILITY` (M-10, D-175).
- Semi- and full-dynamic sizing in the readers and the key space: with
  `CF_SIZING_SEMI` or `CF_SIZING_DYNAMIC` the JSON, TOML, INI and YAML readers and the
  key space take keys and values longer than the build's limits, up to the cap under
  semi-dynamic sizing; manual sizing reads exactly as before. A reader run on a sink of
  its own takes the new `cf_doc_sink.key_limit` (0, the zeroed default, is the build's
  limit) (M-11a, D-176).

### Changed

- 2.0 breaks once, and `docs/Migrating-2.0.md` lists each break with what to write instead: owned error text and the 128-byte image header below, and the `CF_NODISCARD` results of 1.9.0 and the tools' `reason:` line (D-178, M-13).
- `cf_error`'s `key`, `source` and `message` are owned text, not arrays (D-176): they are `const char*`, "" when unset, held in an inline store the size of the old arrays and, when a text does not fit, in a block the error owns and `cf_error_clear` frees. `cf_error_set` cuts as it always did; the new `cf_error_set_long` keeps a text up to a cap. A `cf_error` is never copied by value (use `cf_error_copy`); the C++ `Error` copies and frees correctly, and the Rust and Python bindings read the pointers (M-11b).
- `cf_reason_severity` and `cf_reason_weakness`, experimental in 1.9, are promoted to
  `CF_API` and listed in `cmake/configforge.symbols` (D-89).
- `configforge codec check`, `dump` and `recode`, when they refuse a file, print
  a second line on standard error, `  reason: <name> (<severity>[, <CWE>])`, so a
  user filters by the reason and not by the words of a message (K-6b, D-223).
- The image header is 128 bytes and carries the limits and the build id;
  major 1 images still load (D-177). `cf_image_write` writes major 2, or
  major 1 with `CF_IMAGE_V1`; `cf_image` gains `key_max`, `source_max`,
  `message_max`, `max_depth` and `build_id`, and `reserved` shrinks to two.

### Fixed

- `cf_edit_begin` and `cf_file_writer_open` take the caller's allocator, not malloc's (K-9b).
- A source or a document that ran out of memory is reported as `CF_E_MEMORY`, not as `CF_E_SOURCE` ("could not be read", "key is not valid") (K-9b).
- `cf_policy_text` with a NULL buffer and an empty policy, and `cf_fingerprint_step` with a NULL type, no longer read or write through the NULL (K-9g).
- `cf_arena_alloc`, `cf_arena_calloc` and `cf_arena_dup` refuse a request too large to
  size (`SIZE_MAX` and just below) instead of serving a short block (K-9d).
- `cf_ks_add_candidate` adds the candidate with its `written` text or not at all, so a refusal leaves the key space as it was; its guarantee is now `strong` (K-9j).

## 1.9.0 — 2026-11-27

### Added

- OSS-Fuzz project files (`oss-fuzz/`), the harness build shared with
  ClusterFuzzLite (`scripts/fuzz/build_harnesses.sh`) and `gate.ossfuzz`
  (M-18).
- `cf_locker`, a lock that plugs in, with `cf_lock_none()` (the default) and
  `cf_lock_sidecar()`, a kernel lock on a kept sidecar file that waits up to a
  bound the program gives, and the new code `CF_E_BUSY` (Y-3, D-187).
- A table of each feature against each platform in `docs/Architecture.md`,
  generated from `docs/platforms.txt`, and `gate.platforms`, which refuses a
  platform function or query with no row or no definition on every platform
  (K-11c, D-220).
- `cf_platform_write_file_if` (internal): a replace that is refused when the file no
  longer holds the bytes that were read, checked after the temporary is complete
  and just before the rename, so that `overrides_write` can apply its change again
  to the new bytes, up to 3 times by default, then refuse: two programs that set
  different keys of one override file both keep their key (Y-2, D-186).
- `cf_platform_has_files`, the options `CF_NO_STDIO` and `CF_NO_STDLIB`, the
  presets `none` and `none-bare` and a CI job for them: the `none` platform is
  built and its suite run, with the host's C library and with none; `auto`
  chooses `none` for a `Generic` (bare-metal) CMake system (K-11b, D-231).
- A tag publishes the Rust crate to crates.io (L-24).
- A release's notes end with "How each archive was built": for each archive the
  compiler, the generator, the build type and every `CF_*` option with its
  value, read from the build's own cache (L-23).
- `cf_file_options`, `cf_file_writer` and `cf_file_replace`: a file layer with
  buffering as C's `setvbuf` and durability as the platform's sync, each an
  option with a default; `cf_file_replace` replaces a file by a temporary in
  its directory, synced once and renamed over it, on POSIX and Windows, the
  rename retried for `retry_ms` (2 s by default) on Windows while another
  handle holds the target; a failure at any step leaves the old file (F-1a,
  D-224, D-127).
- CI builds the minimal profile for a Cortex-M4 (soft float, library only) and
  holds its stack frames to the profile's budget (D-157). On a 32-bit `size_t`
  two comparisons against `CF_I64_MAX` no longer trip `-Wtype-limits`.
- Options with defaults are one convention (K-11a, D-230): `cf_live_options_init`
  (what `CF_LIVE_OPTIONS_INIT` sets, as a call a binding can make);
  `cf_limit_options` and `cf_builder_limits`, so that the most open prefixes a
  builder holds (`CF_MAX_OPEN_PREFIXES`, 8, still the default) is an option,
  0 meaning no limit; and `gate.options`, which refuses a public options struct
  without `size` first and an `_init` function, and a `CF_MAX_*` macro with no
  line in `scripts/check/options.txt`.
- Frama-C EVA over `lib/port`, the integer half of `lib/numeric` and
  `lib/base` (five harnesses in `tests/eva`; `verify -DEXTRA=eva`; the `eva`
  CI job, weekly and on pushes to what it covers, not a required check).
  `scripts/check/eva.cmake` runs every harness from scratch and fails on an
  alarm `.eva-accepted.txt` does not list with its reason (33 today).
  `scripts/buildenv/setup.sh` installs Frama-C 33.0 with `FRAMAC=1`, opam's
  release binary checked by SHA-256 and its repository pinned to one commit.
  `test_fixed_unaligned` runs the fixed arena at every misalignment (L-3b;
  docs/Safety.md).
- `gate.misra`: cppcheck's MISRA C:2012 addon over the library's sources in
  the `misra` profile (`ctest --preset misra -R gate.misra`, and the
  `profiles (misra)` job). Every report is recorded in
  `docs/compliance/deviations.txt`, one line a rule and file with its count, a
  kind (deviation, tool, backlog) and a reason; a report the record lacks, or a
  line that matches no report, fails, so a count only goes down. The addon
  must have run (a canary), the record names the cppcheck version, and a
  suppression comment fails the gate (N-19, D-112; docs/Compliance.md).
- `configforge doctor drift <report>...` (and `cf_doctor_drift_files`): with one
  report a host, each key the reports do not all agree on, grouped by value and
  by the hosts that hold it; a secret is shown as "value 1", "value 2", never
  its value. Exit 1 on a drift (the one command whose `--fail-on` defaults to
  `warning`), 2 on input it cannot use; two to 1024 reports; the rule is
  `DRIFT`, and a key that cannot be compared is CFD020.
- `configforge codec textconv <file>`, a Git `textconv` driver: `git diff`,
  `git log -p` and `git show` print JSON, YAML, TOML, INI, properties and
  CBOR files one line per key, so a reformat shows nothing and a changed
  value shows one line; a file the readers refuse is shown as it is
  (N-16; docs/Tools.md).
- `configforge diff` compares arrays whose elements are all tables: each
  member of each element is an entry named by its path with the element's
  index as a segment (`$["hosts"][1]["port"]`). One level; arrays of
  arrays, mixed arrays and an array of tables inside an element stay
  refused (N-14).
- The Doctor action takes `config:` (path patterns) and, on a pull request,
  keeps one comment, apart from Doctor's, that lists the keys each matching
  file changed between the base and the head (`actions/doctor/changes.sh`,
  `configforge diff`). Keys only: no value is shown. `report:` is optional
  when only `config:` is given; `comment.sh` takes `CF_MARKER`.
- `cf_reason_severity` and `cf_reason_weakness` (experimental in 1.9): for
  every refusal reason, `error`, `warning` or `none`, and the CWE id the
  refusal defends (`CWE-674` for depth, an empty string for most).
- The vector library has a word-at-a-time backend (`lanes_swar()`, C89,
  words read with `memcpy`), built with `CF_LANES_BACKENDS` `c89` or `all`;
  `scalar` builds the reference alone. `cf_bench lanes` measures each
  operation against the loop, and one that did not win keeps the loop
  (P-2): `find_byte`, `find_lt`, `ascii_run` and `count_byte` are a word at
  a time, `find_any` and `utf8_valid` stay the loop.
- `fuzz_yamldiff` (an exploratory test target, run by hand and nightly, no
  change to a library): the same bytes to the YAML codec read through the
  built-in parser and through libyaml, which aborts on a difference that
  `tests/fuzz/yamldiff.known` does not document.

### Changed

- the file source reads a file only when its stamp is the same after the read as before, and
  reads again when it moved, up to 3 reads by default (Y-5, D-189).
- Reading a file in a build without files fails with `CF_E_CAPABILITY`, not
  `CF_E_SOURCE` (a build that could not exist before).
- Every public function whose result reports a failure is `CF_NODISCARD`: under
  C23 and C++17 an ignored failure is a warning (K-9c, D-223). The builder's
  `cf_builder_*` calls are left out, as their first failure is deferred to
  `cf_builder_create`. `gate.nodiscard` refuses a new one that is not marked,
  and `consumer.nodiscard` proves that a C23 program that drops a result does
  not compile.
- The thirteen functions experimental in 1.8 (`cf_reason_name`,
  `cf_reason_description`, `cf_error_place`, `cf_source_file_encoding`,
  `cf_build_profile`, `cf_usage`, `cf_format_holds`, `cf_format_limits`,
  `cf_codec_compose_sized`, `cf_encoding_by_name`, `cf_encoding_name`,
  `cf_encoding_recode`, `cf_encoding_check`) are promised for the rest of
  1.x (D-89).

### Fixed

- Files and descriptors the library opens are close-on-exec (POSIX) and not
  inheritable (Windows), so a child started while one is open does not
  receive it; the test lists a child's descriptors (Y-8, D-190).
- `cf_explain`'s summary names every source, not the first 32 (K-11a): the
  notes "supplied nothing" and "won none" are made a window of sources at a
  time.
- The built-in YAML reader refuses a NUL or other control character inside a
  comment, as YAML 1.2 asks (`control-character`); found by `fuzz_yamldiff`.

## 1.8.0 — 2026-11-24

### Added

- A `cf_live` swap logs one `"key-changed"` event at debug level for each
  key it changed, naming the key and the source its new value comes from
  and never a value, before the swap's `"reload"` event.

- `configforge diff` compares two configuration files across readable
  formats, including nested tables and named arrays of scalars. It lists
  added, removed and changed keys by path, such as `$["db"]["port"]`,
  without printing values. Each array is compared in order and reported
  at its own path.
- `cf_usage` (experimental): the `--help` text written from a configuration's 
  definitions - flags, aliases, description, default, range, permitted 
  spellings, environment name, deprecation - so a program's help is the 
  contract's and cannot drift from it. `examples/c/tier1.c` prints it for 
  `--help`; `test_help` holds the text. Completions, a man page and a sample 
  file from the same definitions are not here yet.

- **`docs/Limits.md`**: the build limits, the fixed ones, the decode budget, the largest document of each format, the platforms and C versions, the threading rules, what is not proven and not claimed, and what is not offered, with the decision for each; its numbers are generated from the build options and the sources, and `gate.limits` and `test_limits` fail when it drifts.
- `cf_error` carries the place (`where`) and the reason (`reason`, from
  `cf_reason.def`) of a refusal, the same in every reader: invalid UTF-8,
  depth, a number out of range, a truncated input and the rest; `cf_reason_name`,
  `cf_reason_description` and `cf_error_place`. Every message is what it
  was (D-107).
- The README's feature tables come from the build declarations, the
  profiles, recorded sizes and the target evidence in `docs/targets.txt`.
  `gate.matrix` checks them against `scripts/generate/matrix.cmake`.
- Build profiles by name, `-DCF_PROFILE=<name>` (`full`, `default`,
  `minimal`, `misra`, `embedded-json`, `embedded-cbor`, `server`) or
  `-DCF_PROFILE_FILE=<file>`. Configure reports the selected profile
  and differing options. `cf_build_profile()` and the report's
  `library.build_profile` identify the build, and CI builds each profile
  (D-105).
- `cf_source_needs_c` and `gate.cversion` (D-106). Each file above C89
  is declared with its reason and reported at configure time. Profiles
  that allow only C89 refuse it.
- `cf_codec_compose`: a codec made from a base codec, a repair of the
  bytes and a filter of the events, for a document that is almost a format
  (`{{a:1}}`, `{a:{2}}`); it is chosen by its name only, and every value
  read through it is placed under that name in `explain()` (D-103). The
  build option `CF_WITH_COMPOSE`, on by default.
- `cf_key_valid` is in the serialization library too, where the TLV
  layouts' check used a copy of it (D-102).
- **`configforge codec recode`**: a file converted to UTF-8 once, its bytes
  recoded and nothing else changed, and `--check` to find the files that
  are not UTF-8 (D-108).
- **`configforge gen --lang <name>` runs `configforge-gen-<name>`**, found
  beside `configforge-gen` or on the PATH, with the contract as JSON on its
  standard input - a generator in any language, outside the project
  (D-110); `--lang contract-json` writes that JSON.
- **`cf_bench docs`**: the benchmark reads JSON, YAML, TOML, CBOR and INI
  documents of 1 and 16 MiB (256 MiB with `--large`) through the codec API
  and prints MiB/s per format and size. The documents are made by the
  benchmark, the same bytes every run. The first baseline is in
  `docs/Performance.md`.
- **The benchmark against other libraries** (`bench/compare/`): the same
  documents read through yyjson, simdjson, RapidJSON, cJSON, libyaml,
  rapidyaml, tomlc17, toml++, tinycbor, expat and inih, under one set of
  flags and the same work; CI counts instructions and fails a 4 MiB read
  that costs more than 10% over its baseline, keeps a history on the branch
  `bench-history`, and `docs/Performance.md` draws each format's line over
  time, losses first (D-111).
- **Four more gates**: `gate.shellcheck` (every tracked shell script),
  `gate.ruff` (the Python binding, the scripts, the examples and the
  tests), `gate.actionlint` (the workflows) and `gate.codespell` (the
  docs, the Markdown files and the sources). Each is skipped with a
  message where its tool is absent, as the format gates are; `setup.sh`
  and CI (job `lint`) install them at pinned versions, and `dev-setup`
  lists them. The first pass fixed what they found in the scripts and the
  Python, and `.shellcheckrc`, `.codespellrc`, `.github/actionlint.yaml`
  and `[tool.ruff]` in `pyproject.toml` record the few exceptions, each
  with its reason.
- **Run-time checks, a second fuzzer and the supply chain in CI**: the jobs
  `valgrind` (memcheck over every unit test), `msan`, `ubsan-strict`, `afl`
  (AFL++ on the libFuzzer harnesses, a minute a target), `secrets` (gitleaks
  over every commit) and `osv` (osv-scanner over the Rust binding,
  documentation and semgrep lockfiles); each of the first four is also a step of
  `verify` (`EXTRA=valgrind;msan;ubsan-strict;afl`). The preset `msan` builds
  with no optional library, since one not built with MemorySanitizer makes
  every value it returns read as uninitialised; the preset `ubsan-strict`
  adds clang's `integer`, `implicit-conversion`, `nullability` and
  `local-bounds` groups, and `.ubsan-ignorelist.txt` lists, by function and
  with its reason, each wrap and shift the code means (hashes, a reverse
  loop, sign extension, the tests' generators). The test presets make a
  sanitizer's finding fatal and ask AddressSanitizer for more (stack use
  after return, strict string checks, pointer-pair checks, initialisation
  order). `scorecard.yml` runs the OpenSSF Scorecard weekly; its badge in
  the README shows after the first run on `main`. The first passes fixed
  a struct's padding copied unwritten into the arena (MemorySanitizer) and
  made the live-reload thread test take smaller counts under Valgrind.
- **include-what-you-use and lychee**: CI's job `iwyu` builds the two
  libraries under include-what-you-use and fails on a finding, so each source
  under `lib/*/src` includes what it uses (`.iwyu.imp` holds the mapping);
  `gate.links` holds every link and anchor inside the repository's Markdown,
  and the `docs` workflow's weekly job `links` checks those to other sites
  (`.lychee.toml`). `setup.sh` installs both.
- **Infer and the project's semgrep rules**: `EXTRA=infer` and CI's job
  `infer` run Infer's Pulse, buffer-overrun and liveness checkers over the
  libraries (`scripts/check/infer.py` reads the report against
  `.infer-ignore.txt`, each entry with its reason); `gate.semgrep` holds
  the rules in `.semgrep/`, each with a fixture, over `lib`. `gate.detection`
  and the include check of `gate.interface` are semgrep rules now
  (`cf-detect-compiler`, `cf-detect-platform`, `cf-public-header-include`),
  beside new ones for a locale-sensitive call, an unbounded copy and a raw
  allocation outside `alloc.c`. `setup.sh` installs both tools.
- **`scripts/work/profile.py`**: one command for the profile of `cf_bench`: time (perf, Visual Studio's collector with xperf), instructions (callgrind), cache misses (cachegrind), peak memory and allocations (heaptrack or massif) and GCC's missed-vectorization notes, on this machine, in WSL and over ssh, each tool where it is present.
- **`lanes`**, a vector library of its own: span operations with a scalar
  reference and the processor's detection; ConfigForge does not use it yet
  (D-101).
- A file in another encoding is read when its source names it
  (`CF_ENCODING_*`, or the name in the tools and bindings), and a UTF-16
  file by its byte-order mark, recoded to UTF-8 as it is read (D-108).
- `cf_format_holds` and `cf_format_limits` (experimental): what each format
  that has a writer can hold, and how deep and how long a path its reader
  takes. `configforge codec pairs`: what each format holds and what each
  pair of formats loses, generated into docs/Formats.md. Every document of
  the conformance suites and the project's fixtures is tested through every
  ordered pair of the six writing formats, and a fuzz target takes a random
  document through a random chain (D-109).

### Changed

- Arena release wipes each used block region with an optimised `memset`
  through a volatile function pointer. A Linux JSON builder load used
  24.5% fewer instructions on a 1 MiB mixed document and 71.8% fewer
  across 1 MiB of tiny documents (P-4).
- The README's limits table no longer says `CF_MESSAGE_MAX` bounds a JSON or TOML string (it never did); `docs/Architecture.md` no longer says value interpolation and a second binary format are absent.
- The README lists a size saving for each measured part, including every
  codec. CI measures these with `scripts/check/sizes.cmake` and GNU
  `size` on the x86-64 MinSizeRel build. A dash marks an unavailable figure.

- The `minimal` preset selects the `minimal` profile and builds the same
  components.

- A format chosen by name that is `CF_CODEC_NAMED_ONLY` (a TLV layout's
  codec, a composed codec) no longer adds 'the content looks like ...'
  to its refusal.

- The readers share one count of lines and columns, one skip of blanks,
  comments and line breaks a syntax, one trim and one form of the failure
  message `file:line:col: message` (D-102). This preserves how readers
  interpret inputs and the exact bytes of their refusal messages.

- The readers share one escape decoder a family (JSON and JSON5, TOML,
  YAML, `.properties`), the writers one escaper, and the three `${` copies
  one definition (D-102).

- `configforge codec convert` names an empty table, a path too long for
  TOML and INI, a table nested deeper than the target's reader takes, and
  a name that is empty, where the target cannot hold them, from one table,
  and no longer counts a YAML null as written as text (D-109).

- Doctor no longer answers `check`, `gen` or `formats`, and the program
  `doctor` is gone: `configforge gen check`, `configforge gen`,
  `configforge codec formats` and `configforge-doctor` (D-99). The release
  archives carry `configforge-doctor` alone, and the Python module looks
  for no other name.
- The source tree: one directory per component under `lib/` (D-100); the
  installed headers and libraries are unchanged.
- Each component under `lib/` is a project of its own: its declaration,
  its tests and README, and a build of it alone that CI runs (D-100).
- The readers share one UTF-8 decoder and encoder, one hex-digit reader and
  one table hash (D-102); no input is read differently. `lanes` is compiled
  into both libraries under the prefix `cf_lanes_`.
- Bytes that are not UTF-8 are refused by every text reader, dotenv,
  response files, the environment, the arguments and the program's own
  values, with their place and, when they look like one, the encoding to
  name; XML still reads by its own declaration. Before, JSON, JSON5,
  YAML, INI, `.properties` and dotenv passed them on (D-108).

### Fixed

- The YAML codec delivers exactly one root table to a document sink: a
  mapping no longer says a second, empty root at the end of the stream, and
  an empty mapping, an empty file and a comment-only file each say one. A
  second YAML document is still refused. The converter and the pair tests
  no longer take a repeated root as the same table reopened.
- The built-in YAML reader refuses a tag escape unless both digits after
  `%` are hexadecimal. It previously accepted `@` and a backquote as
  the digit 9 (D-102).
- Decimals near `DBL_MIN` now round once at the destination precision.
  Double rounding could read a writer's decimal one subnormal unit off.
- JSON5 and TOML report a refused multi-line string at its opening quote.

## 1.7.0 — 2026-11-20

### Added

- **`configforge <command>`**: one front door for the tools, as git has
  it - `configforge doctor lint` runs `configforge-doctor` (D-99).
  `cmake --install` installs the tools.
- **`configforge gen`**: the contract's program - `configforge gen
  --schema` writes it as C, `configforge gen check` holds files to it.
- **`configforge codec`**: the serialization library's own program -
  `formats`, `detect` (a file's format and how it was told) and `check`
  (whether each file is well formed), linked to that library alone.
- **`configforge codec dump`**: every value of a document, with its type
  and its place - a line and column, or a byte offset for CBOR.
- **`configforge codec convert <file> --to <format>`**: a document in
  another format - INI, JSON, TOML, YAML, CBOR - and every value, array,
  name or type the target cannot hold named on stderr and left out;
  `--strict` fails rather than write a lossy file; `configforge codec
  format` rewrites a document in its own format (D-94).
- **`configforge gen schema --from <file>`**: a first JSON Schema
  contract drafted from a configuration file you already have - a key
  for every value, typed from it, every one optional, descriptions left
  to fill in (D-96).
- **`configforge gen --lang cpp`**: the contract as one C++ header - its
  definitions, a `cf::Key` for each key and a `Settings` struct read
  through `cf::Binding` (D-95).
- **`configforge gen --lang rust`**: the contract as a Rust module - the
  schema it is read from, a `Key` constant for each key and a `settings!`
  struct (D-95); and `Builder::schema` and `schema_file` in the Rust crate.
- **`configforge gen --lang python`**: the contract as a Python module - its
  schema and a dataclass of `cf.setting` fields (D-95); and `Builder.schema`
  and `schema_file` in the Python package.
- **The serialization library, `configforge_serialize`**: the readers
  and writers - JSON, JSON5, TOML, YAML, INI, `.properties`, XML, CBOR,
  TLV - as a library of their own, which a program that wants documents
  and not a configuration links alone; `libconfigforge` still carries all
  of it. `cf_serialize_version()` (D-90). Installed as the CMake
  component `serialize` and `configforge_serialize.pc`.
- An experimental tier, `CF_EXPERIMENTAL(major, minor)`: a function
  outside the 1.x promise for the minor release it comes in, promoted or
  removed by the next (D-89); `docs/API.md` begins with what 1.x
  promises.

### Changed

- Doctor's program is `configforge-doctor`; the name `doctor` still runs
  it in 1.7.x, says so on stderr, and goes in 1.8.0 (D-99).
- `doctor formats` is `configforge codec formats`; Doctor keeps it in
  1.7.x.
- `doctor check` and `doctor gen` are `configforge gen check` and
  `configforge gen`; Doctor still runs them in 1.7.x, says so on stderr,
  and drops them in 1.8.0.
- **The internal tier is fenced** (D-88): the functions D-51 left
  outside the 1.x promise - the key space's, the flattener's, the
  definition set's, numeric conversion, most of the platform layer - are
  declared only where `CF_INTERNAL_API` is 1, so a program that calls one
  no longer compiles; nothing exported changed. `cf_fmt`, `cf_vfmt`,
  `cf_fmt_append`, `cf_platform_name` and the `cf_platform_has_` queries
  are promised.
- `cf_platform_fopen` is declared in `cf_platform_file.h`, which
  `cf_platform.h` includes; the TLV codec is with the other readers in
  the serialization layer, which no longer reaches the platform layer or
  the log. Nothing a program sees changes.

## 1.6.0 — 2026-11-16

### Security

- **The Doctor action shows no value unless asked**: a full report's
  values no longer reach the log, the job summary or the pull-request
  comment; `show-values: true` restores them, and `doctor --redact-all`
  is the flag behind it (D-86). A secret's was never shown.

- **A secret's digest can be keyed**: `cf_builder_digest_key` makes every
  secret's digest in a report and in the fingerprint SipHash-2-4 under a
  16-byte key, which cannot be tested against guesses without it; without
  one, digests are FNV-1a as before (D-85). Doctor says when two
  reports' digests were made under different keys (CFD020) rather than
  that the secret changed.

- **A mistyped secret is kept as a secret**: a key nobody defined, a
  typo's distance from a key defined `CF_SENSITIVE` (`db.pasword` beside
  `db.password`), is shown, explained, diffed and fingerprinted as that
  secret is, and a report names the secret it looks like (D-84).

- **A secrets directory others can write to is refused** (D-83): a
  directory, or a file in it, that a user other than its owner and root
  can change is an error naming it; Kubernetes' and Docker's mounts and
  systemd's credentials read as before. `CF_ANY_WRITER` accepts one;
  `CF_TRUSTED_DIR` holds a drop-in directory to the same rule. Not
  checked on Windows.

### Added

- `CF_WITH_PREFERENCES` (off): the build option for macOS's user
  defaults, which W3-F2c reads. `cf_builder_preferences` reads a domain
  as a source, macOS only, with `CF_WITH_PREFERENCES`; elsewhere it fails
  by name (D-87). It is read on macOS through CoreFoundation and tested
  there in CI. The user defaults from C++, Rust and Python
  (`preferences`), and the Guide's subsection on reading a domain.

- systemd's credentials shown by an example the suite runs,
  `examples/c/credentials.c`; the Guide's table of sources lists
  `cf_builder_credentials`.

### Changed

- A secrets or credentials directory others can write to, or holding a
  file they can, is refused where it was read; `CF_ANY_WRITER` reads it
  as before. A drop-in directory is unchanged unless `CF_TRUSTED_DIR`
  (D-83). `cf_platform_has_trusted_dir` and
  `cf_platform_dir_list_trusted` are new.
- Versions from 1.6.0 are milestones, not a feature each: a minor
  version is released when every card of its milestone is done
  (`docs/Maintaining.md`, "Versions").

## 1.5.0 — 2026-11-13

### Security

- **What a document may make is bounded**, for every reader at once
  (D-82): at most 64 times its size and 1 MiB of keys and values, or it
  is refused by name. A YAML document's aliases were bounded; a JSON,
  TOML, INI, XML or `.properties` document, and a program's own codec,
  were not. The fuzzers fail any input that costs more than four times
  that.

- **A new SQLite store file is its owner's alone**: mode 0600 on POSIX
  whatever the umask, an access control list for its owner only on
  Windows, where it was created with the default permissions though it
  may hold sensitive values. An existing store keeps the mode it has.
  `cf_platform_create_private` is the capability, and
  `cf_platform_has_private_create` says whether a platform has it.
- **Doctor printed a sensitive key's value from a full report.** With
  full (not blind) reports, `doctor diff` wrote a sensitive key's two
  values in text, in SARIF and in the Markdown the GitHub Action posts
  as a pull-request comment; CFD017, CFD006, `dump` and `explain` did
  too, and a CFD006 refusal in the live-reload gate, which always lints
  a full report, put the value into the error `cf_live` logs. The
  documents promised digests only, and that held only for blind reports.
  Every finding and listing now goes by the key's sensitive flag.
  **Published versions up to 1.4.0 are affected**: a full report's diff
  posted to a pull request by one of them should be treated as having
  shown the secret.
- **A `CF_SENSITIVE` value is no longer quoted in a reason.** A value
  with a stray `${`, or one naming a key with no value, was refused with
  up to 40 bytes of it in the reason, which reached `cf_error`,
  `explain()` and a blind report's `reason`; the reason now quotes
  nothing. A sensitive list's length was printed in a shape error, and
  no longer is.
- **A deprecated name takes `CF_SENSITIVE` from the key that replaced
  it**, through chains of renames. Before, a secret written under the old
  name showed in clear in `explain()`, in a blind report and in a diff,
  and `${old.name}` from a plain key was accepted.
- **Doctor's text output escapes control characters**, so a value in a
  report cannot start a GitHub workflow command in the Actions log, and
  its Markdown no longer forms @mentions or links from values. `dump`
  and `explain` escape every field they print.
- **A secret's refusal says its kind, and nothing of the value**: wrong
  type, out of range, not one of the permitted values, too short, too
  long, a malformed reference, a reference to a key with no value - a
  fixed wording, without the value, its length or its bounds, in
  `cf_error`, `explain()`, the log, a report's `reason` and Doctor's
  output. A report names the kind as `reason_kind` (an added field);
  Doctor shows a secret's reason only where it is there, and "invalid"
  for a report from 1.4.0 or before, which can quote the value in it.
  `cf_refusal`, `cf_refusal_name` and `cf_refusal_text` are new.
- **The action takes for Doctor's only a comment written by its own
  account** (`github-actions[bot]`, or the new `comment-author` input).
  The marker alone let anyone's comment be taken for it, so Doctor's
  findings were never posted. The CI workflow's token is read-only,
  which closes the 20 CodeQL "missing workflow permissions" alerts, and
  the release workflow's build jobs no longer hold `contents: write`.
  Every action the workflows use is pinned to a commit, with its tag in
  a comment for Dependabot to move: a tag can be pointed elsewhere, and
  two of them run with a token that writes.
- A `${}` expansion is bounded by `CF_EXPAND_MAX` (1 MiB, `cf_define.h`,
  D-77): two dozen doubling lines could make gigabytes, and on a 32-bit
  `size_t` the measured size could wrap and the copy overrun the heap.
  All the expansions of one configuration together are bounded by
  `CF_EXPAND_TOTAL_MAX`, 16 MiB: one value just under the per-key limit,
  named by ten thousand short lines, made gigabytes with no key over it.
- A YAML alias is bounded in bytes as well as events, 64 times the
  document plus 1 MiB (D-63): one large scalar aliased thousands of
  times made a megabyte of input copy gigabytes.
- A drop-in or secrets directory no longer loses files without a word
  (D-78), below.
- A SENSITIVE `setting()` in the Python binding is left out of its
  dataclass's `repr`.
- **A reader's name tables are seeded a decode** (D-81). The TOML, YAML,
  INI and XML readers hashed names from a fixed start, so a document
  could choose names that all land in one bucket and make reading
  quadratic. Each decode starts from a seed made of the addresses of
  its table and of a local, which a document's author cannot know where
  the system randomises addresses; where it does not, nothing is worse
  than it was. Nothing a caller sees changes.
- **A test holds the library to it**: `test_marker` drives a marker
  value through every way a sensitive key is accepted or refused - each
  refusal reason, strict and with fallback, from memory, files, the
  environment, the command line and a loser's place - and fails if the
  marker, or its first six characters, is in any text the library
  writes: errors, `explain()`, the blind report, diffs, the fingerprint,
  the schema, log events, `cf_live`'s reloads and a store's edits. Both
  refusal leaks found by hand fail it when put back.

### Added

- **What kind of format a codec is**, told to the program (D-97):
  `CF_CODEC_SCHEMA` (cannot be read without a schema or layout the
  program gives; a TLV codec has it), `cf_codec_select` to find the
  built-in codecs by their capability bits, `cf_codec_kind` to say a
  codec's kind in words ("binary, self-describing, typed, arrays, read
  and written"), and `doctor formats [--format text|markdown]`. The
  table of kinds in `docs/Formats.md` is generated from them and a test
  holds the page to it. A TLV codec now says it is typed, has arrays and
  is binary, which it was. C++, Rust and Python bindings follow.
- **CBOR** (RFC 8949), read and written (D-91): `.cbor` files and
  documents named `cbor`, chosen from content when a name gives no
  format, and `cf_emit(c, "cbor", ...)` with numbers in
  their preferred serialization; maps of text keys, arrays, integers, floats of every width,
  text, booleans and null, each value placed in `explain()` by the byte
  it starts at. Byte strings, tags other than 0, 1, 32 and 55799,
  undefined and a key that is not text are refused by name. Held to
  RFC 8949's Appendix A vectors and its malformed examples: 68 of 68
  read, 94 of 94 refused, 55 of 55 values; fuzzed with the other
  readers. `CF_WITH_CBOR`, on by default.
- **`CF_CODEC_BINARY` and `cf_encoder_head`**: a codec of one's own that
  writes bytes can keep `${` literal as the built-in ones do.
- A codec can carry data of its own (`decode_self`, `data`,
  `cf_codec_decode`), and say it is never chosen from content
  (`CF_CODEC_NAMED_ONLY`): what a codec made from a description needs
  (D-92).
- **TLV by a layout** (`cf_tlv_layout`, `cf_tlv_codec`): a program
  describes its tags - widths, byte order, an end tag, each tag's key and
  type - and the library makes a codec that reads it, each value placed by
  the byte its tag starts at (D-93): nested tags as tables, repeated ones
  as lists, BCD and hex values, and an unknown tag refused, skipped or
  kept as `tag-<hex>`, as the layout says; and BER-TLV (ISO/IEC 7816-4,
  EMV): multi-byte tags, long-form lengths, padding. Fuzzed, and shown in
  the Guide and `examples/c/tlv.c`. `CF_WITH_TLV`, on by default.

- **Keys checked at compile time in C11** (D-75): `CF_DEFINE_INT` and
  `CF_DEFINE_TEXT` refuse, when compiled, a definition the library would
  refuse at `create` - a default outside its range, a range upside down,
  a text default outside its length bounds, an empty or overlong key, a
  key required and defaulted. A C89 program sees nothing new. The C that
  `doctor gen --schema` writes is checked the same way, as C11 and as
  C++11.

- **systemd's credentials are a source**: `cf_builder_credentials` reads
  the directory `$CREDENTIALS_DIRECTORY` names, as the secrets directory
  reads one, and every value says "systemd credential <id> (<file>)" in
  `explain()` and in a report, so it is told from a plain secret file.
  Outside systemd `CF_OPTIONAL` reads nothing; without it the error
  names the variable (D-80). C++ has it as `Builder::credentials()`,
  Rust as `Builder::credentials`, Python as `Builder.credentials`; a
  Python binding on an older library refuses the call by name.
- **Keys checked at compile time in C++** (D-75): from C++11 a
  `constexpr` `cf::Key` with a name the library would refuse, a range
  upside down or a default outside its range does not compile, and the
  error names which. C++17 adds constant field lists and C++20
  `constinit`; C++98 is as it was. `cf::key_is_valid` is the library's
  rule in every standard, and the check at `create` stays in all of
  them. Tests that must not compile are a kind of test now
  (`cmake/ConfigForgeMustNotCompile.cmake`).
- **Doctor is held to the marker too**: `doctor.marker` puts a marker
  secret into every state one configuration can hold - accepted,
  refused five ways, shadowed, under an old name, in a list, a number -
  and runs every Doctor command in every format on the reports. None
  prints the marker, its first six characters or its digits; with the
  redaction switched off, `dump` is the first to fail it.
- the plan and the plan: the work left, a card a unit, each
  with its design decided, its test and what done is - written so that
  whoever carries a card out has nothing to design.
- how the work is divided between whoever organises it and whoever
  carries out a card, and how work stops without being lost.

### Fixed

- **A reference to a key whose own expansion was refused**, with nothing
  to fall back to, is refused instead of read through NULL, which was a
  crash.
- **A name anchored again in YAML takes over its entry** instead of
  lengthening the lookup chain.
- **A real past the largest double is refused**: `1e309` in JSON or
  TOML, or an integer of 310 digits, entered the key space as infinity
  and was written back as `"a": ` with nothing after it.
- **A literal of hundreds of digits no longer becomes a wrong value**
  when its digits overflow the parser's 2048-bit integer: digits past the
  290th move the exponent and set the rounding. Known limit: a literal
  of more than 290 digits lying exactly on a halfway point may be one
  unit in the last place off. `0e999` now reads as 0.
- **A level of distinct sibling names no longer makes the XML reader
  quadratic**: each child's name asks a hash in the sink's work space,
  not every earlier name, and 40,000 siblings read in under a second
  where they took forty.
- **A multi-line string no longer reserves a key-space record a line**:
  the guess from a document's lines is capped at one record for four
  bytes of input, so two megabytes of one string reserve nothing like
  the ninety they did, on each reload.
- **`cf_codec_detect` with no arena detects TOML, and JSON with long
  strings**: it makes its own work space for the call, where TOML took
  the lack of one for running out of memory.
- **The Rust binding no longer quotes a string with a NUL in its
  error**, which could be a secret, and `Edit::set` refuses one at
  commit instead of writing a different value.
- **A section of many distinct `name[]` arrays in INI no longer takes
  quadratic time**: 60,000 lines took a minute and take seconds. The
  reader remembers the section's names in the sink's work space, and
  rescans as before only when none is lent.
- **A drop-in or secrets directory no longer loses files without a
  word** (D-78). Past 256 files the listing stopped at whatever the disk
  handed over first, so a `99-override.ini` could vanish; it is now an
  error naming the directory and the limit, which `CF_OPTIONAL` does not
  excuse. A name too long to carry, and an entry that is not a file (a
  FIFO, a socket, a link to nothing), are errors that name it; a FIFO no
  longer hangs `cf_create`, a reload or the kqueue watcher. Links are
  still followed, so Kubernetes mounts work as before; subdirectories are
  skipped on every platform. On Windows a watch on a drive-relative path
  to a missing drive (`Q:app.ini`) returns an error instead of looping
  for ever.
- **A document that starts with a UTF-8 byte order mark** - as Windows
  editors write one - is read by the TOML, INI, JSON and JSON5 readers,
  which refused it, as the `.properties` and YAML readers already did.
  The mark is skipped at the start only, and positions in `explain()`
  are as without it; `cf_blob_skip_bom` is the one check all of them use.

## 1.4.0 — 2026-11-07

### Changed

- **Response files are opt-in** (D-79). This changes a default inside
  1.x, on purpose. `cf_app` and `cf_app_builder` no longer expand an
  argument that starts with `@`: it is an ordinary positional argument,
  which the command line skips, so an untrusted one cannot inject
  options or tell which files exist. A program that relied on `@file`
  starts from `cf_app_builder`, calls the new
  `cf_builder_response_files` (C++ `responseFiles()`, Python and Rust
  `response_files()`), then `cf_builder_create`; `cf_app` itself never
  expands. A response file that cannot be read still fails the builder.

- A file whose extension no format claims was an error and is now read
  by its content, when one format reads it (D-73).
- **The key space is sized before it is filled** (D-76): from the lines
  of a document that start like a key, and on a reload from the
  generation before, in a heap arena; a wrong guess leaves the doubling
  as before. Loading 1,000 keys is 14% faster and asks the allocator for
  28% less; a reload of 10,000 is 14% faster. The definitions' index,
  the emitter's output and branch hints were measured and left as they
  are, as they did not pay (Maintaining.md, "Measured").

### Added

- **The format of a file is chosen from its name, then its content**
  (D-73). A file with no extension, or one no format claims, is read as
  the format its content turns out to be, decided by reading it with
  each codec - the builder's own first, then the strict formats, then
  YAML and INI, which must not read it differently; `.properties` is
  never chosen from content. An empty file, text no format reads and an
  ambiguous file are refused, naming what was tried. A name's format is
  still taken as it stands, and when it cannot read the file the error
  adds the format the content looks like. `cf_codec_detect` does the same
  for bytes of a program's own; `cf_source_file_format` says which format
  a file was read as, and how.
- **`cf_builder_document`**: a document the program holds in memory -
  fetched, embedded, read from a database - as a source, its format
  named, from its name, or from its content; its bytes are copied, and
  its places in `explain()` are its name and line.
- **The rest of D-73**: a drop-in directory reads a file with no
  extension by its content (one with an extension no format claims, such
  as a backup's `x.toml~`, is still refused); `cf_builder_env_document`
  reads a whole document from one environment variable, opt-in per
  variable; the report gives each document source its format and how it
  was chosen (`format`, `format_how`, optional), and Doctor's `explain`
  prints it; the conformance run asks each suite's valid documents, with
  no name, which format they are (`detect-<format>` floors).
- **Doctor checks a report's fingerprint against its own keys**, CFD019
  (error): a report whose `fingerprint` is not the one its keys give was
  edited, cut short or written by a broken build. A report without the
  field is not an error. Doctor computes it with the library's own steps,
  now public as `cf_fingerprint_seed` and `cf_fingerprint_step`, for a
  reader that holds keys as text.
- **INI is compared with Python's `configparser`**, value by value, in
  `-DEXTRA=conformance`: 36 of 36 documents read the same, with the floor
  `ini-configparser`; twelve more differ by design, each with its reason
  in the script and in Formats.md - quotes around a value, keys before a
  section, `:` as a separator, continuation lines, `name[]` arrays,
  trimmed section names, text after a header, `[DEFAULT]`.
- **Rust keys checked at compile time** (D-75): a `const` `Key` whose name
  the library would refuse, or whose range runs backwards, does not
  compile; `key_is_valid` is the rule, held by a test to the library's.
- **Continuous fuzzing with ClusterFuzzLite**: five minutes against each
  pull request, half an hour every night on `main`, findings in the
  Security tab.

## 1.3.1 — 2026-11-07

What 1.3.0 was to carry - it was tagged, and not published - and one
change since.

### Added

- **JSON5, and with it JSONC** (D-66): `.json5` and `.jsonc` files are
  read by the JSON reader in its JSON5 mode - comments, trailing commas,
  unquoted and single-quoted names, single-quoted strings, `\v`, `\0`,
  `\xHH` and line continuations, hexadecimal and signed numbers, `.5`
  and `5.`, Infinity and NaN, and Unicode white space - with every value's
  place exact for `explain()`. The codec is `json5`, the feature name
  `json5`; written, a configuration is JSON. Infinity and NaN are their
  text, as TOML's inf and nan are, so a key defined as real refuses one.
  Held to json5-tests: 83/83 valid, 31/31 invalid, 83/83 values against
  the `json5` package; fuzzed, a libFuzzer target of its own. A `.json`
  file is read exactly as before.
- **`doctor check --schema app.schema.json app.toml`** (D-67): files read
  against a JSON Schema contract as the program would, without it -
  unknown keys, types, ranges, spellings, required keys - the first
  refusal named, exit 1; and the `configforge-check` pre-commit hook,
  which checks each staged file.
- **`doctor gen --schema app.schema.json`**: the contract as one C89
  function of `cf_def` and `cf_builder_define` calls, so a build without
  the JSON reader has the same contract from the same schema. It reads
  back through `cf_schema` as the schema it came from.
- **A format of one's own, registered on the builder** (D-68):
  `cf_builder_codec(b, codec)` - its extensions choose it for the files
  and directories added after it, a named format finds it, ahead of the
  built-in codecs; `cf_emit` writes it and `cf_config_codec` returns it,
  and a derived configuration keeps it. A second codec of one name is
  refused. `conform --codec <library> <symbol>` and `conformance.py
  --codec` score a codec from a shared library on its format's suite
  and floors. New: `cf_builder_codec`, `cf_config_codec`,
  `cf_codec_among`, `cf_source_dir_codecs`.
- **`cf_diff_json`**: the changes between two configurations as JSON
  Lines, one object a key - its change, the values before and after,
  where the new value is from and the old one was - for a log pipeline;
  a sensitive key has `"sensitive": true` and no values, as in the text.
  `cf_sink_json_string` and `cf_sink_json_value` are the JSON writers the
  report, the encoder and the diff now share.
- **Signed provenance for every released file**: the release workflow
  attests each archive it publishes (GitHub's build provenance), and
  `gh attestation verify <file> -R develooper1994/configforge` checks it.
- **The build's limits in the report**: `"limits"` beside `"features"`
  in the library block - key, message and path lengths and the nesting
  depth - so a report from a build with other limits says so.
- **A settle interval for reloads**: `cf_live_options.settle`, the polls
  a change waits after it is seen, so a burst of writes is read once, at
  its end. 0, the default, reads it at once, as before.

### Changed

- **A file is read into a buffer of the size the system reports**
  (D-76): one allocation and no copy, where the buffer used to start at
  4 KB and double, copying each time. The size is taken as a
  prediction: a pipe, a device or a file that grows is still read whole,
  in chunks, as before. Reading a 1 MB file is 3.4 times faster and its
  peak in the transient arena a third (Maintaining.md, "Measured").

- **TOML 1.1.0**: times without seconds (`13:37`), `\e` and `\xHH`
  escapes, and inline tables over several lines, with comments and a
  comma after the last key. Held to toml-test's 1.1.0 files: 218/218
  valid, 502/502 invalid, 218/218 values. A TOML 1.0 file reads as it
  did; a few that 1.0 refused, such as a trailing comma in an inline
  table, now read, as 1.1 says.
- **One `define`, the type given or understood from the default**
  (D-74), beside the typed calls, which stay: `cf_builder_key(b, key,
  type, "default", min, max, flags)` in C, with `CF_TYPE_NULL` for "the
  default's text decides", the one call Python and Rust pass through, so
  the rules and errors are the library's everywhere; `CF_DEFINE(b, key, dflt)` in C11, by the default's C
  type; `Builder::define(key, dflt)` in C++98; `Builder.define(key,
  default, type=None)` in Python; `Builder::def(key, dflt)` in Rust. Each
  is tested to make the same contract as the typed calls.
- **A file's bytes are kept only while it is read** (D-61): a file, a
  `.env` file and a drop-in directory are read into an arena of their
  own, freed - zeroed first - once the reader is done, so a
  configuration holds its values and no longer the text of every file it
  came from; a 200 KB file of one key leaves the key. A fixed arena
  keeps the bytes in it, as before. `cf_blob_arena` and
  `cf_blob_arena_done` give a source of one's own the same, and
  `cf_source_read_blob` reads a document's bytes through a codec as the
  file sources do.
- **Every C++ standard from C++98, cumulatively** (D-72): C++98 is the
  floor and stays, and each later standard adds to the one before
  without changing it. `CF_CXX_LEVEL` says which layer a program has (98,
  11, 17, 20 or 23), and the header gate checks it at every standard.
- **YAML is read by a parser of the library's own, and is on by
  default** (D-69): YAML 1.2 by recursive descent, allocating nothing,
  every value with its place; all of yaml-test-suite - 308 of 308 valid
  cases event for event against the suite's own streams, 94 of 94
  invalid refused, and through the library 122/122, 94/94 and 110/110
  values, as libfyaml. `CF_WITH_YAML` defaults to ON and
  `CF_YAML_BACKEND=auto` takes the built-in parser; `libfyaml` and
  `libyaml` remain by name, and the vcpkg and Conan packages no longer
  need libyaml for YAML. A build that named neither and has libfyaml
  installed reads through the built-in parser now.
- **The Rust crate builds with cargo alone** (D-70): `build.rs` compiles
  the library's C sources with the `cc` crate instead of running CMake,
  so a C compiler is all a Rust build needs. `cc` is the one build
  dependency, pinned with its checksum in `Cargo.lock`; cargo runs with
  `--locked`. The packaged crate carries only the headers and sources.
- `setup.sh`'s Python environment (`/opt/cf-tools`) sees the system's
  packages and adds json5 0.17.3, the reference for JSON5's values; verify
  runs the conformance step with it.

## 1.3.0 — 2026-11-06

Tagged, not published: the release's Windows build left out the binary
of a Doctor test added in this version, and the release stopped before
publishing. What it would have carried is listed under 1.3.1.

## 1.2.0 — 2026-11-06

### Changed

- The formatting gate takes one clang-format major version, 22
  (`cmake/ConfigForgeClangFormat.cmake`): 18 and 22 lay out some code
  differently, so a file clean under one failed under the other. Another
  version is reported and not used. `setup.sh` and CI install 22.1.8
  from PyPI; the C++ header, tests and examples are now formatted and
  checked too.
- `setup.sh` installs Rust 1.99.1 with rustup, checked against its
  published checksum; Ubuntu's 1.75 could not read the tree's lock file.
- CI and the development environment (`setup.sh`, the Containerfile,
  `wsl-distro.ps1`) are on Ubuntu 26.04 LTS: GCC 15, clang 21, CMake 4.2,
  Python 3.14, libfyaml 0.9.4. CI's jobs name `ubuntu-26.04`, since
  `ubuntu-latest` still means 24.04; the kqueue job stays on 24.04, where
  libkqueue still is, and keeps the previous LTS in the matrix.

### Added

- MSVC's analyzer (`/analyze`) under `CF_ANALYZER`, on every C target,
  and in verify's Windows quick run (the analyze preset). Of its findings
  in the library and Doctor, five were fixed in the code and five are
  silenced at their line with the reason - `CF_ANALYZER_COUNTED` and
  `CF_ANALYZER_FILLED` in `cf_port.h`, one warning number each, nothing
  outside an analyzed build. The tests needed none: nine of them read
  through a pointer a failed check had found NULL, and crashed rather
  than reporting; each now reports and stops.
- `CF_GC_SECTIONS`: each function and object in its own section, the
  unused ones dropped at link (`--gc-sections`, `-dead_strip`, MSVC
  `/OPT:REF`), on in the `minimal` preset: a third of a small program.
  `CF_LTO`: link-time optimisation where the toolchain has it, off by
  default; the stack budget says it is not measured under it.
- A declared list with a separator splits a value from a file that
  carries no types - INI, `.properties`, a `conf.d` directory of them -
  as it splits the environment's: `ports = 80,443,8443,22` is four
  elements, typed by the definition. A key that is not a declared list
  keeps its text. Not a syntax: no INI reader has bracket lists, and
  `[80,443]` is TOML's, which this library reads (`cf_flatten_lists`,
  `cf_source_file_defs`).
- `doctor lint --base B --only-changed`: only what a change touched -
  the keys whose candidates differ from B's, or that one side lacks, and
  the sources those came from - with the rest counted, so a large
  configuration adopts Doctor one change at a time. The action's
  `only-changed`, the hook's `--only-changed`, Python's `lint(base=)` and
  `cf_doctor_only_changed_file` take it too.
- Arrays in INI, as PHP's `parse_ini_file` has them (D-60): `ports[] = 80`
  appends an element, `ports[1] = 8443` sets one, and both are the flat
  `ports.0` and `ports.count` every other format's array is. An array of
  values is written that way; an array of tables, of arrays, or an empty
  one is refused by name (`CF_CODEC_SCALAR_ARRAYS`). A second run of one
  array's `name[]` lines is refused with both lines named. Additive: a
  key with `[` was refused before.
- `bench/` (`-DCF_BUILD_BENCH=ON`): what building, reading, reporting
  and Doctor's diff cost at 100 to 20,000 keys - not a test, the numbers
  an optimisation starts from. It found both of the quadratic costs
  under Fixed.
- `scripts/prestage.cmake`: format, the API reference, the text check
  and the analyze build of a change, before it is staged.
- Conformance, measured (D-62, `docs/Conformance.md`): each reader
  against its standard's own suite - JSONTestSuite for JSON, toml-test
  for TOML 1.0.0 - fetched at a pinned commit by `verify
  -DEXTRA=conformance` (tier 2) and scored by `scripts/check/conformance.py`
  against a floor that only rises, `tests/conformance/floor.txt`. The
  same step reads the project's own configuration files with the
  library's readers and compares each key with Python's reference
  readers (`conformance.py --self`).
- All of TOML 1.0.0: multi-line strings, basic and literal; dates, times
  and date-times with or without an offset, checked against the calendar
  and read as their text; `inf` and `nan`, read as their text, since the
  library keeps every real finite - a key defined as real refuses them by
  name. toml-test: 208/208 valid documents read to the values it states,
  509/509 invalid ones refused. JSON's 95 valid documents read to the
  values Python's `json` reads.
- YAML anchors and aliases (D-63): an alias is its anchored node again,
  and an aliased value is explained at the line it was written. An alias
  inside its own anchor is refused, and so is expansion past 64 events
  per event read, so a "billion laughs" fails fast, by name. The core
  schema's tags - `!!str`, `!!int`, `!!float`, `!!bool`, `!!null`,
  `!!map`, `!!seq` - type a value as YAML 1.2 says; another tag is still
  refused by name. The conformance run scores YAML on yaml-test-suite,
  counting what the configuration model refuses apart from the grammar.
- YAML through libfyaml (D-62): `CF_YAML_BACKEND` is `auto`, `libfyaml`
  or `libyaml`, and `auto` takes libfyaml 0.9.1 or later where it is
  installed. Through it the reader reads all of yaml-test-suite as YAML
  1.2 says - 122/122 valid, 94/94 invalid, 110/110 values - where
  libyaml, which follows YAML 1.1, gives 100/133, 87/94 and 90/93.
  libyaml stays the backend for MSVC and C89-only compilers. libfyaml
  before 0.9.1, which Ubuntu 24.04 ships, hangs on malformed input
  (libfyaml issue 101) and is refused by name, at every point it could
  enter: by the build, from the `libfyaml.pc` beside the library; at run
  time, by asking the loaded library its version, since 0.8 and 0.9
  share a soname; and by `configforge.pc`'s `Requires.private`. CI has
  a libfyaml job, on Ubuntu 26.04's 0.9.4.
- Definitions from a JSON Schema (D-64): `cf_builder_schema`,
  `cf_builder_schema_file`, `cf_defset_schema` and
  `cf_defset_schema_file`, and C++'s `Builder::schema`/`schemaFile`. The
  reverse of `cf_schema`, and what it writes reads back as the same
  contract; a keyword the library cannot enforce (`$ref`, `allOf`,
  `pattern`, ...) is refused by name and place, never dropped. In a
  closed schema, `cf_schema` now writes `"additionalProperties": true`
  on an opened prefix, which is JSON Schema's default made explicit.
- `cf_doc_sink.reserve_work`: optional workspace a reader keeps
  bookkeeping in until decode returns (D-62); the loader lends it from
  the configuration's arena.

### Changed - look at this before upgrading

- TOML defines a key, and a table, once, as its standard says (D-62): a
  key set twice, a table with two `[headers]`, a key or a `[header]`
  added to an inline table or to a value, a dotted key adding to a table
  a `[header]` defined, and `[[name]]` on what is not an array of tables
  are refused with the name and the place. 1.1 read such a document,
  the later key winning, as a stated departure from TOML; a file that
  loaded under 1.1 can stop loading. A sink of its own without
  `reserve_work` still reads as 1.1 did.
- TOML refuses control characters in comments and DEL in strings, a
  carriage return that does not end a line, and malformed UTF-8 in
  comments and strings, and refuses a trailing comma in an inline
  table. With these, toml-test's 509 invalid documents are all refused.

### Fixed

- Numbers, as their standards write them. JSON accepted what RFC 8259
  forbids - a leading zero, `1.` with no digit after the point, a sign
  with no digits - and is 95/95 and 188/188 on JSONTestSuite now. TOML
  accepted underscores not between two digits, a sign on a hexadecimal,
  octal or binary integer, a leading zero, a point or an exponent with
  no digits after it, and letters after a number; refused now, by the
  TOML 1.0.0 grammar, with what was wrong named.
- TOML refused two valid documents as reopening an array of tables:
  `[[a.b]]` in the second element of `[[a]]`, which is an array of its
  own, and a second `[['']]`.
- Defining keys was quadratic: each definition was checked against the
  others by a scan, and sealing the set was an insertion sort, on the
  stated ground that "definition counts are in the tens". Ten thousand
  definitions took 1.15 s and now take 16 ms; twenty thousand, 3.96 s
  and 38 ms (a hash of the unsealed set, `qsort` to seal it).
  `test_complexity` holds it.
- Doctor's `diff` and `history` were quadratic in report size, looking
  each key up by a scan; two 20,000-key reports took 6.8 s and take
  1.3 s. `doctor_api` holds it, at a step wide enough that the scan
  cannot hide behind the cost of reading a report.
- `example.policy` and `example.policy_cpp` write one Registry key, and
  under a parallel ctest one read what the other rewrote; they hold a
  resource lock now.
- `verify -DEXTRA=abi` compares with the newest release that is not
  this version; with the release commit tagged first, it had compared
  1.1.0 with itself.

## 1.1.0 — 2026-11-05

### Added

- Probation for a reload: with `probation` set in `cf_live_options`, a
  swap keeps the snapshot it replaced for that many polls.
  `cf_live_rollback` returns readers to it, as does a `health` function
  that answers false at one of those polls; `cf_live_confirm`, or the
  last poll, ends it. A rollback is a new generation, a
  `"reload-rolled-back"` event with its reason, and a count in
  `cf_live_status` (`rollbacks`, `probation`), and the file it came from
  is not swapped in again until it changes. `CF_LIVE_ROLLED_BACK` is a
  new result. Off by default; an options struct of 1.0's size is read
  as 1.0's. C++, Rust (`LiveOptions`) and Python have the same, and
  the live example a fourth scene.
- The configuration's fingerprint where operators look:
  `cf_fingerprint` and `cf_fingerprint_format` ("fnv1a:" and sixteen hex
  digits), in the provenance report as `"fingerprint"`, in each
  `cf_live` log event as `previous` and `fingerprint` (new members after
  1.0's), in the reload's log line, and in Doctor's `dump` and Markdown.
  A secret enters it only as its blind-report digest, so it may be
  published wherever a blind report could. C++, Rust and Python have it;
  the Guide has a recipe for a log field and an OpenTelemetry attribute.

- Doctor on a pull request: the action takes the base branch's report
  as `base` and diffs the change against it, writes the findings to the
  job summary as Markdown and, with `comment: true`, to one comment
  that each push updates; a fork's read-only token is a note, not a
  failure. A pre-commit hook (`.pre-commit-hooks.yaml`) lints each
  staged report the same way. `doctor --format markdown` is new for
  every command that finds. The scripts behind both are tested by
  `doctor.action`.

- API reference entries link directly to their implementation lines,
  including platform variants. The reference gate checks the targets
  against source, keeping the Markdown usable without a site generator.
- Declared scalar lists with copied typed defaults, per-element
  constraints, separator-delimited environment/dotenv inputs and
  repeated command-line options. REPLACE keeps per-index resolution;
  APPEND combines source-local contributions in precedence or policy
  order while preserving original keys and assignment history.
  Reports and JSON Schema describe the list contract. Resolved
  snapshots do not append defaults twice.
- Python `Builder.define_list` and Rust `Def::list` with typed list
  defaults and aliases. The `lists` runtime capability lets bindings
  refuse unsupported libraries rather than silently define scalars.
- Whole-list restart protection during live reload, and source-local
  index translation for writes to existing appended elements.
  Ambiguous structural writes are refused before the source callback.
- `doctor history` and `doctor blame` follow one service through a
  sequence of reports, oldest first: each key added, removed, changed
  (by digest for a secret) or moved to another source, and the report a
  key's present state dates from. A step that cannot be compared is
  reported as such, not as unchanged; no message carries a value. Every
  report is read and room for every finding reserved before anything is
  recorded, so failure adds nothing. `cf_doctor_history_files`,
  `cf_doctor_blame_files` and Python `history`/`blame` expose the same.
- Default drift (CFD017): `doctor diff` warns where a key takes its
  declared default on either side and the defaults differ, or one side
  has none, so an upgrade's changed default is found by diffing the
  deployed report against the upgrade's. Report candidates that are a
  declared default carry `declared_default: true`, an additive schema-1
  field; Doctor reads an older report's defaults by source kind.
- Read coverage: `cf_builder_track_reads` records each key the program
  asks for; `cf_was_read`, `cf_read_count` and `cf_tracks_reads` answer,
  and a report from a tracking configuration gives every key a
  `read` boolean, blind reports included. Off by default, with no
  change to a read; on, each key's flag is atomic and set once, so
  concurrent reads stay safe (D-14). The Python, Rust and C++ bindings
  have the same calls, and Doctor's CFD018 names each key a source set
  and the program never read.

- A searchable documentation site built directly from the existing
  Markdown and generated API reference, retaining repository-relative
  links. Strict builds, anchor validation and search-index checks run
  before GitHub Pages deployment; pull requests cannot deploy.
- Python wheels carry the shared library alongside the binding. The
  root `pyproject.toml` uses scikit-build-core, and a source distribution
  includes the native sources needed to build without the checkout.
  `CONFIGFORGE_LIB` still selects a custom library; Doctor's Python
  driver still needs a separate Doctor executable.
- `scripts/package-rust.cmake` stages a standalone crate with its C
  sources, licence and examples, then verifies and tests the unpacked
  package with Cargo offline. Native sources are copied when packaging,
  not maintained twice. Nothing is published by either packaging path.

### Changed

- Releases use GitHub's source zip and tar downloads rather than
  uploading a duplicate source archive. The release workflow and local
  release script still build the amalgamation and platform archives;
  `SHA256SUMS` covers those uploaded artifacts.

### Fixed

- Rust's `Debug` for `Config` printed `cf_digest`, which hashes secret
  values themselves; it prints the fingerprint now.
- `CF_SANITIZE` under MSVC copies AddressSanitizer's runtime DLL
  beside every program it builds. Without it on PATH, Windows stopped
  each test with a dialog that waited for someone to press OK.
- Blind reports hash all sensitive text bytes and retain their actual
  length, including embedded NUL. Text longer than the numeric
  formatting buffer previously had length zero and the empty digest,
  so changes to long secrets were invisible to report comparisons.
- The list provenance table uses explicit byte-copy conversions for
  clang-tidy. Response-file argument growth uses an equivalent branch:
  PCC's preprocessor misplaced its ternary token at an input-buffer
  boundary after the flat list sink enlarged the source file.
- Reload preserves typed running values without reinterpreting literal
  `${...}` text. Replaying a snapshot retains original insertion order,
  including same-source duplicate precedence.
- Natural environment and dotenv spellings no longer also create an
  unknown underscore key. Exact canonical definitions win ambiguous
  spellings, and escaped names win independently of enumeration order.
- Blind reports and single-key JSON omit sensitive defaults from
  definition metadata as well as redacting candidates. Previously a
  selected or shadowed secret default was still visible there.
  Unsupported report modes now refuse output instead of producing
  unredacted values under a `blind` label; explicit full mode is
  unchanged.
- Configuration emission escapes literal `${` as `$${`, so values and
  defaults survive loading the written file without being expanded
  again. Measurement and every truncated buffer keep the same escaped
  length and prefix. Raw document encoding remains unchanged.
- JSON and TOML configuration strings are no longer limited by the
  error-message buffer. Decoders measure with the same grammar they
  use to copy, then borrow reusable workspace from the flattener's
  arena. The optional, size-gated `cf_doc_sink.reserve_text` callback
  gives custom readers the same facility; older sinks still work for
  strings up to 255 bytes. Encoders write only the original sink
  prefix, so a 1.0 caller's output object is not overrun.
- A selected key that is both a value and a container prefix is refused
  on emission as `CF_E_KEY`, naming the key, instead of producing
  duplicate members that other parsers reject. A selection containing
  only one side remains writable.
- `gate.abi` failed every Windows shared build: it listed the DLL's
  symbols with nm, which finds none in a PE export table, and reported
  all 292 public functions missing. It now reads the import library,
  which names them (on Linux and macOS the linker file is the shared
  library itself). CI's `shared (windows-latest)` job had failed on it
  since 2026-10-31; the library was never at fault.
- The Python binding remains importable when a selected library does
  not export read-tracking functions; requesting tracking reports the
  missing capability instead of failing during import.

## 1.0.0 — 2026-11-01

The C interface is frozen: from here it follows semantic versioning,
additive within 1.x (D-56), and `verify -DEXTRA=abi` fails an
incompatible change. Three things an emitted file holds do not come back
the same, and are written down rather than silent: a JSON or TOML string
longer than `CF_MESSAGE_MAX - 2` bytes, a text value holding `${`, and a
key that is both a value and a table (`docs/Guide.md`, section 10;
`docs/Roadmap.md` has the plan for each).

### Changed

- `cf_report_info` and `cf_doctor_gate` begin with `size`, as every struct a
  program fills does (D-51), and start from `CF_REPORT_INFO_INIT` and
  `CF_DOCTOR_GATE_INIT`. Code from 0.4 that cleared one with `memset` or
  listed its members now passes a size of 0: `cf_report` writes nothing for
  it, and `cf_doctor_live_check` refuses every snapshot, naming the macro.
  `NULL` is still the defaults. Done before 1.0 because a member added to
  either afterwards would have broken the ABI.
- `cf_derive_in` and `cf_watcher_open` are `CF_NODISCARD`, as every other
  call that creates something is (D-53): a result dropped is a leak.
- `cf_live_commit` without a `cf_live` is `CF_E_CAPABILITY`, as
  `cf_live_poll`, `cf_live_reload` and `cf_live_approve` are; it said
  `CF_E_SOURCE`.
- The longest key is `CF_KEY_MAX - 1` bytes, 255 by default, as
  `cf_build_options.h` has always said: the limit counts the terminator.
  `cf_key_valid` took a key one byte longer, which a builder's pairs, the
  command line and the environment then accepted, though no buffer that
  holds a key had room for it, and no reader took it back from a file.
  Every reader now takes a key of 255 bytes, which each refused, as one
  name or as many; and an array whose length key, `<array>.count`, would
  be longer than that is refused as a key this build cannot hold, where it
  was read without a length, which no source could then shorten.

### Fixed

- Doctor did not see a key no source won: an optional key with no default
  whose only value came from a source its policy refuses, which a report
  writes with `"selected": null`. CFD016 never fired for it, so a secret
  passed on the command line to such a key went unreported; `doctor explain`
  said the key was not in the report; and a report with no other key was
  refused as describing none. Doctor now finds a key by either entry.
  CFD004, CFD012 and CFD015 had no test at all, and now have one.
- `cf_emit` wrote some configurations as a different one. An array of
  eleven elements or more came out in the order of its keys, `0, 1, 10,
  11, 2`, so the third of twelve was the twelfth; an array that held both
  scalars and tables wrote the scalars first; a table in an array was
  given a name, which made the JSON `["a", "1": {...}]`; and a table with
  a member called `count` - a pool size, a retry count - was taken for an
  array and written as `[]` with everything else in it lost, or refused
  outright by INI. Members now come out in index order whatever they are,
  with no name inside an array, and a group is an array only when it holds
  index keys and the `count` the readers record and nothing else. INI also
  refused a configuration for an array that `CF_EMIT_CONFIGURED` or
  `CF_EMIT_FROM_RANK` would not have written; it refuses only what it
  would have written.
- A format's writer and its own reader disagreed about how deep a document
  may nest, so a configuration `cf_emit` wrote could be one its reader
  refused. TOML wrote a table nested nine levels or more, and its reader
  refused a header of more than eight parts, a limit nothing documented;
  it counted the levels of an inline array without the tables around
  them, and so wrote one a level too deep; and JSON wrote a level more
  than its reader takes. Every format now reads and writes the document
  and `CF_MAX_DEPTH - 1` levels inside it, and `cf_emit` refuses the next
  one in every format alike, as `CF_E_KEY`: "the document nests deeper
  than 32 levels". It said "sink refused 'a'", as `CF_E_SOURCE`, for the
  formats that stopped it, and wrote a document no reader would take for
  the rest. A refused `cf_emit` also leaves an empty string in the buffer,
  where it left the front of a document that stopped in the middle.
- An array's length did not end the array. A command line that said
  `hosts.count=1` over a file that listed three hosts left `hosts.1` and
  `hosts.2` in the key space: `cf_get_text` read them, `cf_iter_keys` listed
  them, `cf_emit` wrote them and the digest held them, a list no source had
  asked for. D-02 decided the elements past the length are discarded, and
  the report schema has a `truncated` outcome for them, but nothing ever
  assigned it. The source that wins `<array>.count` now fixes the length,
  and an element at or past it has no value, whichever source supplied it
  - the default count included. It is not read, listed, written or in the
  digest; `cf_explain` and the report still show it, as `truncated`, with
  "past the end: hosts.count is 1, from cli" (a sensitive length is not
  quoted), and CFD015 says the same. A count that is not an integer, is
  negative, or is a `${...}` template fixes no length, and a group with a
  member besides indexes and `count` is a table and is left alone. Code
  that read an element past a shortened array no longer finds it;
  `cf_count` still counts it as a key, as it counts one whose candidates
  were all refused, and `cf_has` says which have a value. D-02 and the
  Design also describe an append mode and separator and repeated-flag forms
  for lists; none was ever built, and they now say so.
- `cf_emit` wrote some configurations that its own readers read back as
  different ones. A group of index keys with one missing, or whose `count`
  did not match its elements, was written as an array, so the gap closed
  or the length changed; an index that was both a value and a table became
  two elements. Only a group that is an array exactly - the indexes 0 to
  n - 1 and a `count` of n, which may still be text in a key space no
  definition has typed - is written as one now, and any other is a table
  of the keys it holds. YAML wrote C1 control characters, U+FFFE and
  U+FFFF as they were, which a YAML reader refuses, and text that is not
  UTF-8; it escapes the first and refuses the second. INI wrote a value
  with a line break in it, which its reader cannot read, and wrote bare a
  value its reader takes differently: one with a carriage return at an end
  or wrapped in single quotes. It refuses the first and quotes the second.
  A new test writes some ten thousand values and shapes in every format
  and reads each back. What still does not come back the same - a JSON or
  TOML string longer than `CF_MESSAGE_MAX - 2` bytes, a value holding
  `${`, a key that is both a value and a table - is in the Guide, §10.
- `doctor diff` reported origin drift (CFD002) for every key whose source
  differed, a key whose value differed too among them, so one difference
  came out as CFD002, CFD003 and a value diff. CFD002 is now what Doctor.md
  says it is: the same value - the same digest, for a secret - from a
  different *kind* of source. Two sources of one kind under different names
  are not drift, and a digest set against a value (a blind report against a
  full one) is not compared at all.
- The reference says what the code does: `cf_live_open`'s example takes
  six arguments; `cf_app` reads no file, and `cf_app_builder` is the way
  to add one; `"edit-refused"` is among the stable log events; a refused
  `cf_live_commit` touches no status; `CF_LIVE_OPTIONS_INIT` sets
  `log_min`; `cf_edit_begin` also returns NULL for a NULL argument;
  a builder borrows the pairs, the environment and the command line it is
  given until `cf_builder_create`, and copies names and prefixes at once;
  `cf_error_clear`, `cf_app_builder` and `cf_builder_abort` have their own
  descriptions, and `cf_builder_file_codec` and `cf_live_commit` keep
  theirs.

## 0.4.1 — 2026-10-31

### Fixed

- The test suite builds under MSVC's Release configuration again: one test
  divided by a constant zero, which MSVC folds and refuses (C4723). The
  0.4.0 tag has this one difference and was not released; the library is
  the same.

## 0.4.0 — 2026-10-31

### Added

- **The development environment in one command**:
  `scripts/buildenv/dev-setup.sh` (apt, Homebrew, or a container) and
  `dev-setup.ps1` (winget for MSVC and the tools, and the WSL
  distribution), each run again to bring a machine up to date, and each
  with a check that names every missing tool and the step it serves.
- **What 1.x promises, checked** (D-56): semantic versioning over the C
  interface, with what counts as breaking written down, and
  `verify -DEXTRA=abi` (tier 2) comparing the shared library with the
  last release's by `abidiff` - an incompatible change within one major
  version from 1.0 fails the run.
- **WebAssembly** (D-55): the library and its unit tests for wasm32-wasi,
  through clang and wasi-libc (`cmake/toolchains/wasm32-wasi.cmake`), run
  under Node's WASI (`scripts/wasi-run.js`) - single-threaded, no change
  handle, every unit test passing. `verify -DEXTRA=wasm`, tier 2.
- **Proofs, not only tests, for the code untrusted input goes through**
  (`tests/proofs`, `verify -DEXTRA=proofs`, tier 2): CBMC shows for every
  input up to a bound that the integer parsers and printers,
  `cf_infer_scalar`, `cf_fmt` and the byte-order-mark skip every text
  reader begins with read and write nothing outside their
  buffers and overflow nothing - and names the line when an off-by-one
  is put in. `docs/Safety.md` lists what is proven and what is not yet.
- **What Rust guarantees, stated and held for the C** (`docs/Safety.md`):
  each design rule that rules a class of memory or thread error out, the
  tool that holds it, and what is not yet proven. With it, hardened
  shipped targets - stack protector, stack-clash probes, CET, fortified
  calls, full RELRO, `/guard:cf` (`CF_HARDEN`, on); Valgrind's memcheck
  over every unit test (`verify -DEXTRA=valgrind`, tier 2); and
  `gate.symbols` refusing unbounded copies and `strtok` as it refused
  the locale-dependent calls.
  Valgrind's first run found a key space whose init failed left with
  its fields as the stack held them - a later refusal read one
  uninitialised; `cf_ks_init` now defines every member before anything
  can fail.
- **No string borrowed past the call that took it**: a builder copies
  every source name, path, prefix and format it is given, and a
  definition every string and list in it - description, new name,
  allowed spellings, aliases, policy - so a caller's buffer freed after
  the call is never read, by create, by explain(), or by a watcher. A
  memory source's pairs and a command line's arguments are read by
  create and not after. `cf_define` also copies a caller's `cf_def` only
  as far as its `size` reaches (D-51). `test_lifetime` frees every one
  of them, scribbled over, before create, under AddressSanitizer.
  The bindings' `Live` no longer keeps every reload's strings for as
  long as it lives - only the last build's, and any log callbacks a
  snapshot may still call.
- **Create, update and delete as one edit** (`cf_edit.h`, D-54): set
  keys, typed or as text, and delete others so the next source down
  supplies them again; commit holds the whole change to the contract and
  each key's policy and writes it in one transaction, or writes nothing
  and names the key. `cf_live_commit` commits and reloads in one step.
  `cf_write_item` gained `op` (`CF_WRITE_SET`, `CF_WRITE_DELETE`), and
  any other value is refused, so an item left uninitialised fails
  loudly rather than deleting. C++ `cf::Edit`, Python `cf.edit()` (a
  `with` block commits, an exception drops it) and `Live.commit`, Rust
  `Edit` and `Live::commit`.
- **The program's own C standard at the interface** (D-53): under C11
  one `cf_get(cfg, key, &out)` typed by `out` - `int`, `long`,
  `long long`, `bool`, `double`, `const char*` - refusing an integer the
  target cannot hold; C11 atomics for a compiler that is neither
  GCC-like nor MSVC; under C23 and C++17, `[[nodiscard]]` on the calls
  whose result is the only sign of failure. Compile-time checks hold the
  library to what D-51 rests on, and the header gate compiles every
  header as C89, C11 and C23.
- **Rust reads text without a copy**: `Config::str` returns a `&str`
  borrowed from the snapshot, so the compiler holds the caller to its
  lifetime; and `Config` is `Debug`, showing its keys and digest and
  never a value, which may be a secret.
- **`gate.text`**: no tracked text file holds a NUL byte or a carriage
  return, the two ways a file written through a tool stops being the
  same file - named by file and line. It found `docs/API.md` and the
  symbol list written with CRLF on Windows; both generators write LF now.
- **A log for what is not an error** (`cf_log.h`, D-52): a function the
  program gives (`cf_builder_log`, `cf_live_options.log`) receives each
  unknown key under `CF_UNKNOWN_WARN`, deprecated key in use, value
  refused and fallen back from, reload, failed reload and key waiting
  for a restart - with a level, a stable event name, the key, the
  source and the code. Nothing is written anywhere by the library
  itself, and a secret's value never reaches a message. Python sends
  events to `logging` (the levels are the same numbers), Rust to a
  closure (`Builder::log`, `Live::open_logged`), C++ through
  `Builder::log`.
- **Verification in tiers, and fast enough to run every time** (D-50).
  Tier 1 - GCC through the five presets, Clang, MSVC - for every commit
  (`verify -DTIER=1`); tier 2 - the thread sanitizer, the shared build,
  musl, TinyCC and pcc, YAML, kqueue, clang-tidy, fuzzing, coverage -
  before a release (`-DTIER=2`). Ninja and ccache where installed, so a
  rerun compiles what changed; a private copy of the index, so the Linux
  and Windows runs start together; a per-test timeout.
- **Releases without CI**: `scripts/release-local.sh` (source,
  amalgamation, static musl Linux in podman) and `release-local.ps1`
  (Windows) run the release workflow's jobs from a tag, for while
  GitHub Actions cannot; `scripts/README.md` has the steps to publish.
  `version.cmake` and `gate.version` now cover the Rust crate's and the
  Python package's versions as well.
- **One guide for every contributor**: `CONTRIBUTING.md` is the way in -
  the map, the loop, the traps, the recipes - and `docs/Maintaining.md`
  what the code does not say about how the work is done and on which
  machines.
- **A reload's status, for a health page** (`cf_live_status_get`, any
  thread): the generation serving, rebuilds tried and failed, what the
  last one did, whether a change waits for approval, and the last
  failure's error. `status()` in C++ and Rust, `live.status` in Python.
- **Doctor as the gate a reload passes through**:
  `cf_doctor_live_check` and `cf_doctor_gate` (a profile, a level to
  fail on, a baseline and a severity file), handed to `cf_live`, lint
  every snapshot before readers can have it; the first finding at the
  gate's level is the refusal's reason, and the running configuration
  keeps serving. A test also shows `cf_live` noticing a Kubernetes
  ConfigMap updated the kubelet's way, by renaming the `..data` link.
- **Python: the library itself, not only Doctor** (D-49). The
  `configforge` package, over the shared library through ctypes, with
  the standard library only: `cfg.server.port` by attribute,
  `cfg["server.port"]`, `cfg.get(key, int)`, `explain`, `derive`,
  `to_dict`, a refusal as `cf.Error` with the key; a dataclass whose
  fields (`cf.setting`, `cf.section`) are the contract; `cf.Live`. Typed,
  packaged by `pyproject.toml` with `configforge_doctor` beside it, and
  tested against a shared build by verify's new `EXTRA=shared` step -
  CI's shared job, run locally.
- **Rust: typed reads, keys, a struct, and reloading**:
  `cfg.get::<T>()` (nothing for a value `T` cannot hold), `Key<T>`
  constants that define and read, `settings!` for the program's struct
  with ranges and flags, and `Live` with a `LiveReader` for the workers;
  a panic in a build function is a failed build. `examples/rust/live.rs`,
  and `cargo test` in the suite under `CF_RUST`.
- **A configuration that reloads itself, in a mode the program chooses**
  (`cf_live`, D-48): manual, approved (a change is built and waits for
  `cf_live_approve`, and an edit after it replaces it) or automatic. A
  check sees every snapshot before readers do; a build or a check that
  fails leaves the running one serving and says why. `cf_live_get` is
  safe on any thread, and a reader keeps the snapshot it took. A key
  defined `CF_RESTART` keeps its running value, shown by explain() as
  the source `running` over the file's new value, and listed by
  `cf_live_restarts`. No thread of the library's: the loop polls, or
  `cf_live_wait` waits on a watcher. `cf::Live` in C++, with lambdas
  under C++11; `examples/c/live.c` and `live.cpp`.
- **One C++ header for every standard** (D-47): `configforge.hpp` offers
  what the standard it is compiled as can say. Under C++11 the classes
  move, have an explicit bool and derive from pairs in braces. C++17
  adds `cf::find<T>` as `std::optional` (nothing, never a truncated
  integer), `cf::value` as a `std::variant`, `cf::items` and
  `cf::children` for structured bindings, and `cf::fields` - the
  program's struct by member-pointer paths known at compile time. C++20
  adds the `cf::readable` concept, `cf::Items` as a range view,
  `std::format` of a `cf::Setting` and `std::span` pairs; C++23
  `cf::lookup<T>` as `std::expected`. Each part turns on by what the
  standard library has, so a C++20 compiler without `<format>` still
  compiles it. The header gate builds it under every standard from 98
  to 23.
- **Reading a value without repeating its default, in C++** (D-46): a
  declared `cf::Key<T>` defines the contract and reads it
  (`cfg[port]`); `cfg["server"]["port"]` is a `cf::Setting`, typed where
  it is converted, with the contract's default; and `cf::Binding<S>`
  fills the program's own struct from a field list that is also the
  contract, so the program reads `settings.server.port`. C++03, so
  every later standard has it.
- **XML, through expat, behind `CF_WITH_XML`** (D-23), which until now
  was an option that compiled nothing while `cf_has_feature("xml")`
  said yes. Read only; the root's name is in no key, attributes and
  children share one namespace, adjacent same-named siblings are a
  list, a leaf's text is trimmed and typed by the contract, and a
  DOCTYPE, mixed content, namespaces and a scattered list are refused
  by name. An XML document and the JSON written for it resolve to the
  same digest. Conan `with_xml`, vcpkg feature `xml`, fuzzed with the
  other readers.
- **A SQLite store, behind `CF_WITH_SQLITE`** - the other option that
  compiled nothing. `cf_builder_store` reads the table `configforge(key,
  type, value, meta)` as a source: each value typed by its row, and
  located as `app.db: <meta>`, so explain() says who changed a value,
  when and why, after a restart. `cf_store_set` writes typed values in
  one transaction, every item or none, and creates the store; reading
  never does. The contract applies to it as to any source. This is
  where a running program's changes go, as Design.md section 39 has
  it: hand-written files stay read only. Conan `with_sqlite`, vcpkg
  feature `sqlite`, `Builder::store` in C++.
- **A directory of secrets as a source** (`cf_builder_secrets`), one
  file a key, as Docker and Kubernetes mount secrets and systemd passes
  credentials: a secret never goes through the environment, where
  every child process can read it. A file named as its key is that key,
  one named as its environment variable would be maps the same way, a
  name that is neither is an error, the trailing newline is dropped and
  explain() names the file. Under `CF_WITH_DIR`, whose listing it uses.
- **Java `.properties`, read** (`CF_WITH_PROPERTIES`, on by default, no
  dependency): `=`, `:` or whitespace between key and value, `#` and
  `!` comments, continuation lines, the escapes and `\uXXXX` with
  surrogate pairs, as java.util.Properties reads them, in UTF-8. Keys
  are the library's keys: Spring's camelCase is Spring's to relax and
  is refused here rather than guessed at. Values are typed by the
  contract. Read only, because the format has no quoting and text
  written as 8080 would come back a number.

- **`cf_explain_json`: explain() for a machine** - one key's chain as
  JSON, for an administration endpoint, the way Spring's
  `/actuator/env` serves it. It is exactly the object the provenance
  report holds under `keys.<key>` (`cf_report_key_write` for a key
  space), redacted as the report is, so a sensitive key shows where it
  came from and its digest and never its value.
- **The report names the build that wrote it**: `library.build`, beside
  `library.version`, is `cf_build_id()`. An added field, which a reader
  of schema 1 does not object to, so the schema number stays.
- **Doctor's rules as a library** (D-41): `cf_doctor.h`,
  `libconfigforge_doctor`, of which `doctor` is now the command line. A
  program lints its own configuration in process - `cf_doctor_lint(d,
  cfg, "production", &err)` writes the full report in memory, reads it
  as `doctor lint` would and wipes it - or a report as text or a file,
  diffs two, and keeps a baseline and severities; the findings come
  back with rule, level, key, place and message. What the program kept
  in globals is a context now, and nothing in it prints. A static
  library of its own, installed as `ConfigForge::configforge_doctor`
  and left out of the amalgamation, so a device that reads
  configuration carries none of it. Every Doctor test passes against
  the program unchanged; `doctor.api` tests the library.
- **`cf_write`: a change kept, if it may be** (D-42). Before writing,
  it asks whether the source can be written (a store; nothing else),
  whether the program granted it (`cf_builder_writable`, checked at
  create, so a grant to the environment or to a misspelt source fails
  at start), and whether the contract would accept each value from it -
  the read side's own rules, so a value that would be rejected on every
  restart is never stored, and a key whose policy says "environment
  only" stays that way. Every item or none, and the error says which
  question said no. `Builder::writable` in C++. `cf_store_set` stays,
  for provisioning a store, and asks nothing.
- **Doctor from Python** (`bindings/python/src/configforge_doctor.py`):
  `lint`, `diff` and `version`, each finding with its rule, level, key,
  message, file and line. It runs the `doctor` program and reads its
  SARIF output, so a script sees what CI sees; the standard library
  only, and no ABI, since Doctor's library is static.
- **The feature-flag scenario, in C, C++ and Rust**: every feature
  shipped off, a canary drop-in turning two on, an environment variable
  killing one at three in the morning, and the flags discovered by
  iterating an open prefix rather than listed in the program;
  `explain()` says which layer turned it off. The Rust binding gained
  `children()` and `keys()` for it.
- **A Rust binding** (`bindings/rust`, D-44): a crate with no
  dependencies whose `build.rs` builds the library from the checkout with
  CMake, so `cargo build --offline` downloads nothing. A consuming
  `Builder`, `Result<Config, Error>`, reads that cannot fail,
  `explain()`, `derive()`, `Def` for a full definition; `Config` is
  `Send + Sync`. Five examples in `examples/rust`, the C ones saying the
  same lines, run by the suite under `-DCF_RUST=ON`.
- **Scenario examples, each in C and C++**: `preflight`, a service that
  lints its own configuration with Doctor's library and refuses to serve
  with a password typed as a flag; `policy`, a Windows editor whose
  administrator's Registry policy overrides the user's settings and
  alone may set the update channel. Checked by the suite for the same
  lines in both languages; `policy` where there is a Registry.
- **A renamed key keeps working** (D-43): a definition that is
  `CF_DEPRECATED` with `replaced_by` - a field nothing read until now -
  offers each value written under the old name to the new key, at the
  same rank and below the new spelling in the same source, and
  `explain()` places it `app.ini:2:1 (as db.host)`. Doctor's CFD009 says
  what to rename it to. `examples/c/migration.c` and its C++ twin.
- **`cf_build_limit`: the build's limits, by name** (D-45). The three
  that size `cf_error` - key, source, message - are part of a build's
  ABI, and a consumer that cannot see the headers the library was built
  with can now ask; the Rust binding checks all three before its first
  call and refuses a library built with others.
- **The symbol list**: `cmake/configforge.symbols` names every `CF_API`
  function, and `gate.abi` holds the headers and the built library to
  it - every declaration listed and every listed name declared, each
  defined in the library, and a shared library exporting nothing else.
  The interface is a file now, so a change to it is a line in a diff.
- **References between values, `${key}`** (D-10, decided): a value
  somebody wrote can use another key's - `url = https://${server.host}`.
  Precedence chooses every key first and references are replaced after,
  so a reference reads what a program reading that key would; the result
  is typed by the contract; `explain()` shows the template it was made
  from, and the report records it as `written`. A cycle, a reference to
  a key with no value, and a plain key showing a sensitive one are
  refused naming the key. `${HOME}`, naming no key, is still refused, and
  `$${` is still the literal.
- **The Windows Registry as a source** (`cf_builder_registry`, D-30):
  every value under a key such as `HKCU\Software\MyApp`, a subkey a
  section, names lowered. DWORD and QWORD are integers, REG_SZ is text
  the contract types, REG_EXPAND_SZ is kept unexpanded, REG_MULTI_SZ is
  a list; any other type and a set unnamed value are refused naming the
  value, and `explain()` gives each value's full path. A platform
  capability rather than an option - there is no dependency - so on any
  other platform the source fails by name, optional or not.
  `Builder::registry` in C++.
- **`doctor import-systemd`**: `systemd-analyze cat-config` or
  `systemctl cat` in, a report out. Each file is a source in the order
  systemd applies them, the later above the earlier, and each value is
  placed at its file's line - so CFD001 finds a key set twice in one
  file and CFD010 a drop-in that wins nothing. Blind unless `--full`.
- **`doctor import-spring` and `doctor import-dotnet`**, the second and
  third foreign adapters. Spring Boot's `/actuator/env` gives the
  sources in Spring's order and an origin for most properties, which
  become the report's precedence and places
  (`application.properties:1:13`); what Spring's sanitiser masked is
  sensitive, so a masked password on the command line is CFD007, and a
  variable not yet relaxed into a property is counted, not re-spelled.
  .NET's `GetDebugView()` names only the provider that won each key, so
  that report has winners and no chain, blind unless `--full`, for
  comparing environments with `doctor diff`. Neither adapter knows its
  ecosystem's precedence rules; each writes down what the ecosystem
  published (Doctor.md, section 12).

### Fixed

- **The C++ wrapper compiled only as C++98 on LP64 systems.** Under
  C++11 and later `cf_i64` is `int64_t`, which is `long` there, so
  `get<long>` and `get<cf_i64>` were one specialization twice. Every
  example and test built the header as C++98, so nothing noticed. The
  reads are an overload set now, and a test builds it as C++17 too.
- **The INI reader could refuse without saying why.** When its consumer
  refused to close a section, it returned failure and an empty error -
  breaking the one promise every reader makes, that a refusal names its
  reason. It says where now, as the TOML reader does; and it no longer
  ignores the consumer's answer at the end of a document. Found by
  feeding each codec a sink that refuses at each event in turn.

- **`explain()` ran a wide source name into its value.** A name or a
  value as wide as its column left no space before the next one -
  `features.inifalse` - in every chain with a source called
  `features.ini`. A column is always followed by a space now.

- **`cf_derive` kept the caller's source name, not a copy.** Every
  `explain()` of the derived configuration names the change's source, so
  a name passed from a buffer the caller then reused - a request
  handler's, or a Rust `String` - came back as whatever the buffer held
  next. It is copied into the derived configuration's arena, as its
  values always were. The Rust binding's first run found it.

- **A per-key policy refused the program's own default.** A key locked
  to one source (D-33) with nothing in that source had no value at all,
  so the program read the getter's fallback instead of the default it
  declared. A policy says who may set a key, and nobody sets a default:
  it now wins when no permitted source has a value, and only then, in a
  derived configuration too. Inherited candidates also keep what they
  were, so one the original refused keeps its reason.

- **CI was red, and nobody here could see it.** Two jobs had failed on
  every commit since the change-diff commit: clang-tidy refused
  `cf_diff` and `cf_diff_text` declaring `before`/`after` and defining
  `a`/`b`, and a branch chain with two identical bodies; and the shared
  build's gates had only ever been written for an archive -
  `gate.amalgamation` and `gate.install` linked a shared library
  without telling the program where to find it, `gate.install` looked
  for `libconfigforge.a`, and `gate.symbols` read crtbegin's
  `completed.0` and `__dso_handle` as this library's mutable globals and
  could not tell the allocator's file from the others in a library
  with no members. All four are fixed, and the shared build passes on
  Linux here; with `gh` now signed in, CI is watched rather than
  assumed.

### Changed

- **The interface made ready to freeze** (D-51), after an independent
  review of every public header and both bindings. Breaking, as 0.x
  may be, and the last time it can be:
  * a struct the caller allocates is filled only as far as its `size`
    reaches: `cf_error_copy` instead of whole-struct copies,
    `cf_def_init` a macro over `cf_def_init_sized` with the caller's
    size, `cf_live_status_get` accepting any size from 1.0's up, and
    the last error moved out of `cf_live_status` to
    `cf_live_last_error`;
  * `cf_source_vtable`, `cf_codec` and `cf_doc_sink` begin with a
    `size`; `cf_iter` and `cf_image` end with reserved room;
  * source flags moved to bit 16 and up (`CF_OPTIONAL` was bit 0, the
    same as `CF_REQUIRED`), and a flag a function does not know is
    refused by name; `cf_builder_replay` takes flags, and
    `CF_OPTIONAL` there means a missing report supplies nothing;
  * `cf_live_open_with` and `cf_live_options`, with a `user` each for
    build and check;
  * the internal layers are marked outside the 1.x promise;
  * each Doctor finding is its own struct, so two can be held at once;
  * C++: a build or check that throws inside `cf::Live` no longer
    unwinds through C; `Live::lastError()`;
  * Rust: `sys` hidden, `#[non_exhaustive]` on what can grow, a NUL in
    a string an error rather than a panic, a single-threaded library
    refused;
  * Python: `Config` is a `collections.abc.Mapping`, and
    `get(key, default, *, type=...)` takes its arguments as
    `Mapping.get` does; a single-threaded library is refused.
- **Branch coverage is past 80%**, and the floors follow it: 89% of
  lines and 80% of branches (`EXTRA=coverage`, CI's coverage job), up
  from 84 and 74. The tests that did it go where the refusals are: every
  facade call handed NULL or the wrong type; the core's names, values
  and contradictory definitions; each codec's malformed and edge-case
  documents, from data files, and a consumer that refuses at every
  event; the number conversions and the lexers at their limits; damaged
  reports for Replay; and every source and feature together in a fixed
  arena swept eight bytes at a time, with `cf_derive_in` the same way.
- **`CF_OPTIONAL` is the spelling of "may be absent"**: the flag now
  also means a Registry key, a store, a directory or a `.env`, so
  `CF_FILE_OPTIONAL` said less than it did. The old spelling is the same
  flag, kept, so nothing written against it changes; the documents and
  examples use the new one.
- **The examples are in a directory a language**: `examples/c` and
  `examples/cpp`, so the C++ wrapper in use is not one file among the C
  programs. Targets and tests keep their names.
- **C++ examples beside the C ones**: `tier0`, `layers`, `mistakes`,
  `runtime` and `reload` join `tier1` in `examples/cpp`, each the C
  program through the wrapper and checked by the suite for the same
  lines, so the two cannot drift. The wrapper gained what they needed:
  `Config::derive()` and `Config::write()`, `Builder::memory()` and
  `Builder::define()` for a full `cf_def`.
- **`cf_source_vtable` has a `write` member**, the source's capability,
  after `path`. A custom source sets it to NULL; one that does not
  compile until it does, by the same `-Wmissing-field-initializers`
  that made `path` a decision. `cf_write_item` moved above it.
- **Every package says who made it.** The Conan recipe's `author`, the
  vcpkg manifest's `maintainers` and the SBOM's `supplier` and
  `originator` name Mustafa Selçuk Çağlar, as the licence and the
  SBOM's copyright already did.

### Fixed, and it mattered

- **An image read out of bounds wherever size_t is 32 bits.** An image
  header's record count was multiplied by the record size before it was
  checked; on i386, armv7 or wasm32 a count of 2^28 made the product wrap
  to 0, the regions "fit", and every record past the real ones was read
  outside the image - an untrusted file, read past its end. Invisible on
  64-bit, found by the fuzz test the first time it ran on wasm32. The
  count is checked against the image's size before it is multiplied.
  The FNV prime the digests use, and two of the fuzz test's constants,
  were 64-bit literals a 32-bit long makes `long long`, which C89 has
  not; they are written as expressions.
- **A TinyCC build claimed to be safe on any thread, and was not.**
  tcc defines no `__GNUC__`, so it got no atomic operations: reference
  counts were plain additions, while the build did not say
  "single-threaded". `cf_port.h` now refuses a build without atomics
  unless `CF_SINGLE_THREADED` is set, as the support matrix always said
  it would, and `CF_FORCE_PORTABLE` - which turns the atomics off -
  requires it at configure time. The installed `cf_build_options.h`
  says when a build is single-threaded, so a program including its
  headers is too, without a `-D` to remember; cppcheck is told the
  compiler's version, and analyses the atomic path the build compiles
  rather than the one with none. Found by `cf_live`'s thread test,
  which spun for two hours under tcc.
- **`cf_live`'s lock could livelock** (never released): a lock of one
  count, taken from 0 to 1 or given back and retried, can have every
  contender step up and back forever. It is a ticket lock now, served in
  order. `cf_ref_get` is an atomic read on every path, so a loop waiting
  on it sees another thread's write.

## 0.3.0 — 2026-10-24

### Fixed, and it mattered

- **A derived configuration lost the names of its sources.** `cf_derive`
  carried the original's candidates in one snapshot source called
  "inherited", so the derived configuration knew no other source:
  `explain()` said `?` for the file and the command line and listed the
  default twice, and a configuration with a per-key policy - `{ "env",
  NULL }` for a password - could not be derived at all, because no
  source called "env" was left ("the policy names only env, and this
  build has none of them"). A run-time change to any configuration
  with a policy was impossible. The original's sources now travel by
  name, rank, kind and file, their candidates are loaded ahead of the
  new source rather than as one, defaults are not seeded twice, and the
  original's files keep the stamps they had. Found by writing
  `examples/runtime.c`; `test_derive` covers it and fails without it.

### Added

- **The version is written in one place** (D-40). `cf_version.h` is the
  source; CMake reads it before `project()`, the Conan recipe reads it,
  and `cmake -DTO=x.y.z -P scripts/version.cmake` rewrites the header,
  the vcpkg manifest and the CHANGELOG heading together. `gate.version`
  fails when any of them disagree - before, it compared two of four
  copies. Tags are `vX.Y.Z`, and the release workflow refuses one that
  is not the header's version.
- **Four more examples, each a situation rather than a function**
  (`docs/Guide.md` has a table of all of them): `mistakes` (what the
  person running the program reads for each kind of mistake, and the one
  a contract may forgive), `secrets` (a password only the environment may
  set, refused from a file, redacted everywhere, wiped), `plugins` (a
  strict contract with one prefix handed over, discovered by iteration)
  and `runtime` (an admin's change in a running service, explained the
  next morning). Each is checked for its output by the suite.
- **`cf_build_id()` and `doctor --version`**: the commit a build comes
  from, `20d0f4b` or `20d0f4b-dirty`, refreshed on every build and
  carried by a `git archive` source tarball; empty when the build
  cannot know.

## 0.2.0 — 2026-10-24

### Added

- **Releases from a tag** (`.github/workflows/release.yml`): the source,
  the amalgamation, and the library with Doctor for Linux, Windows and
  macOS, each built and tested on its platform before it is packaged,
  with `SHA256SUMS` and notes taken from this file's section for the
  version. The Linux build is musl in Alpine, linked statically: one
  Doctor binary for any Linux. The Windows Doctor is linked against the
  static C runtime, so it needs no Visual C++ redistributable, while
  the library keeps the DLL runtime that programs linking it expect. A
  tag is refused before anything builds if it disagrees with
  `project(VERSION)` or if its section here still says "unreleased".
  Running the Linux and Windows jobs on a workstation before the first
  tag found Doctor over the stack budget at `-O3` and the suite not
  building in MSVC's Release, both fixed below.
- **The development environment as a file** (`scripts/buildenv`): one
  list of every tool the build, the gates and each `EXTRA` step use,
  `setup.sh`, and two ways to have it - a container (`Containerfile`)
  and, for Windows, a WSL distribution whose disk is on the drive you
  name (`wsl-distro.ps1`), so builds do not grow C:. `freebsd.sh` boots
  a throwaway FreeBSD machine inside it - FreeBSD's CI image, emulated
  where there is no KVM - and runs the unit tests against the real
  kqueue, which until now only macOS CI saw: all 41 pass on FreeBSD
  14.4, after the fix below that its first build found. Downloads come
  from the projects that publish them and are checked against their
  published checksums or signatures.
- **A usage guide and the examples it walks through** (`docs/Guide.md`):
  getting the library into a build, a contract, sources and precedence,
  asking why, errors, formats, secrets, reloading, the editor and
  Doctor, small targets, C++ and threads. Four new examples, each run
  by the suite and checked for the lines that show it does what its
  comment says: `layers` (six sources at once, and why each value won),
  `reload` (watch, rebuild, log what changed), `embedded` (a fixed
  buffer and an image, no heap) and `schema`.
- **Any C89 compiler, any C library**, checked rather than claimed:
  `EXTRA=compilers` in `verify.cmake` and a CI job run the whole suite
  against musl (`musl-gcc`) and with the Tiny C Compiler and the Portable
  C Compiler, and an Alpine job runs it on musl as a distribution ships
  it. All three pass. pcc found that `cf_port.h` trusted `__GNUC__`,
  which pcc defines without having GCC's builtins (fixed by `CF_GNUC`),
  and that its lexer reads `"\\u"` as a universal character name (two
  messages split after the backslash). tcc showed that it puts `const`
  data in `.data`, which the symbol gate now says and skips for it, and
  that it accepts `-fstack-usage` without measuring anything, so the
  stack budget is checked with GCC and Clang only. `CF_WERROR` (on by
  default) lets a compiler that warns at the C library's own headers -
  pcc at glibc's `__cold__` - build with its warnings shown.
- **Conan and vcpkg packages**, built from the checkout and consumed by a
  project that knows only the package, in CI and here: `conanfile.py`
  with every `CF_WITH_*` as an option (`with_yaml` brings libyaml from
  ConanCenter), static and shared; and an overlay port in
  `packaging/vcpkg` with a `yaml` feature. The installed headers state
  the build's options, so neither recipe passes a define a consumer
  could disagree with.
- **YAML** (D-39, `CF_WITH_YAML`, off by default: the one codec with a
  dependency). Read through libyaml's event parser, which maps onto the
  document events one to one, and written by hand in block style. A
  plain scalar is text until a definition types it, a quoted one is text
  and says so, and with the library's one spelling of a boolean (D-24)
  `country: no` is the text "no" under YAML 1.1 and 1.2 alike - the
  problem every YAML configuration has met, answered by the contract
  instead of by whichever schema a reader picked. Anchors, aliases,
  tags, several documents and non-scalar keys are refused by name. A
  `.yaml` file in a build without it names the option, as every disabled
  format does. `test_yaml` reads, refuses and round-trips.
- **An API reference that cannot fall behind** (`docs/API.md`): every one
  of the 241 public functions with the comment written above it, under
  its header's section banners, generated from the headers by
  `scripts/apiref.cmake`. `gate.apiref` regenerates it and fails when it
  differs from the committed file, so documenting a function means
  writing its header comment, and nothing else can disagree with it. No
  Doxygen: the comments are prose and stay prose.
- **The fuzz corpus is kept**: each reader's inputs that reached new code
  are written to `corpus_<reader>`, which the next run starts from; CI
  caches the directories and minimises them with `-merge=1` before
  saving, so they move forward without growing with every run.
- **Coverage-guided fuzzing** (`fuzz` preset, `CF_FUZZ`, `EXTRA=fuzz`, a
  CI job a minute per reader): libFuzzer harnesses for JSON, INI, TOML,
  `.env`, the image, Report Replay and the command line, under the
  address and undefined-behaviour sanitisers. They are `test_fuzz.c`'s
  own readers fed by libFuzzer instead of a fixed generator, and they
  start from its corpora, so there is one corpus and not two; a finding
  leaves its input as `crash-<hash>`, which CI keeps.
- **Coverage, measured and held** (`coverage` preset, `EXTRA=coverage`
  in `verify.cmake`, a CI job): 85.4% of the library's lines, 93.3% of
  its functions and 74.8% of its branches are reached by the suite.
  The step fails below `COVERAGE_MIN`, 84% of lines, or
  `COVERAGE_BRANCH_MIN`, 74% of branches - ratchets, to be raised as
  tests are added, not targets to reach once.
- **pkg-config**: an installed, relocatable `configforge.pc` - the prefix
  is found from where the file is, so an install moved with `--prefix`
  still describes itself - for builds that are not CMake. The install
  gate now also builds a consumer from what `pkg-config` says, and from
  nothing else.
- **A thread-sanitiser preset** (`tsan`, `CF_SANITIZE_THREAD`; `EXTRA=tsan`
  in `verify.cmake`, a CI job): the threading contract (D-14) under a race
  detector rather than reasoned about. The whole suite passes, `test_threads`
  included. On Linux 6.x the runtime cannot place its shadow memory when
  mmap is randomised with 32 bits, and every test dies before its first
  line; the step runs with randomisation off, as the CI job does.
- **Doctor as a GitHub Action** (`actions/doctor`): builds Doctor from the
  checkout, lints a report, prints the findings and writes SARIF for
  `upload-sarif`. Inputs reach the shell through the environment, never
  pasted into the script, because a path from a pull request is text
  somebody else wrote. A CI job uses it on a fixture report.
- **The contract as a JSON Schema** (`cf_schema`, `cf_schema_write`;
  C++: `Config::schema`), Design.md section 41: a configuration file
  that names it gets completion, inline documentation and validation in
  an editor, from the definitions the program already declared. Types,
  ranges, lengths, enumerations, descriptions, deprecation; a sensitive
  key is `writeOnly` and its default is left out. Objects are closed
  (`additionalProperties: false`) when the configuration rejects unknown
  keys, except under a prefix opened with `cf_defset_open`, so an editor
  flags a misspelt key as the program would. `required` is not written:
  a required key may come from the environment, so a file without it is
  not wrong, and a schema that said so would flag correct files.
  `test_schema` walks the result with the library's own JSON reader.
- **What a reload changed** (`cf_diff`, `cf_diff_text`; C++:
  `Config::changesSince`). One pass over two sorted key spaces, a line
  per changed key with where the new value came from - the line a
  program that watches its files should log, instead of two dumps side
  by side. A value that is the same but now comes from somewhere else
  is a change of its own kind: the configuration means the same thing,
  and the file an edit would have to touch is a different one. Secrets
  read `changed, <sensitive>` - not even their lengths, since a changed
  length is a fact about the secret. Proved by disabling the origin
  check: four of `test_diff`'s checks failed.
- **Parts of the library can be left out** (D-38): `CF_WITH_DIR`,
  `CF_WITH_DOTENV`, `CF_WITH_EMIT` (which takes every encoder with it),
  `CF_WITH_IMAGE` and `CF_WITH_REPORT`, all on by default. Off, the
  functions stay - a program links against any build - and each refuses
  by name, the rule a disabled format already followed. Everything
  optional off takes the library from 92 KB to 58 KB at `-Os`.
  `test_features.c` checks every part both ways, and the `minimal`
  preset turns them all off. Every `CF_WITH_*` is now listed once, in
  `CF_FEATURES`; the amalgamation gate had been given only the formats
  and none of the limits, so under `minimal` it compared two different
  libraries as if they were one.
- **Limits and the stack budget are the builder's** (D-37):
  `CF_KEY_MAX`, `CF_MESSAGE_MAX`, `CF_PATH_MAX`, `CF_MAX_DEPTH` and
  `CF_STACK_BUDGET` are build options, the limits written into the
  generated `cf_build_options.h` because they shape the public structs.
  Every library frame is measured with the compiler's own figures after
  the link (`scripts/stack.cmake`), checked against the budget, and
  reported by feature - "what fits in a kilobyte" is answered with
  options, and the same script answers "what if" for another budget
  without a rebuild. One nesting limit replaces three that disagreed:
  JSON accepted 64 levels that the flattener then refused at 32. The
  `minimal` preset runs the suite at 64-byte keys, 128-byte messages and
  256-byte paths.
- **Binary snapshot image** (`docs/ImageFormat.md`, decision D-28). Loads
  without parsing and without allocating, which is what a target with no
  filesystem and no heap needs and what the freestanding profile was
  missing. Optionally carries the provenance chain, so a device with no
  filesystem can still answer why a value is what it is.
- **`src/bridge`**: the flattener, the file source and the image, which
  are the only components that legitimately use both the configuration
  model and the serialization layer.
- **Flat lexers separated from recording.** `cf_lex_env` and
  `cf_lex_cli` produce entries into a sink and need no arena, no key
  space and no source object, so they are tested against an array.
- **Key mappings** (`cf_keymap`), which made the reverse direction
  possible and closed D-06: with a definition set the environment
  accepts `MYAPP_SERVER_PORT` as well as `MYAPP_SERVER__PORT`.
- **The command line's remaining forms** (D-29): `--key value`,
  `--no-key`, and aliases such as `-p`. All three need to know whether
  an option takes a value, which is the one thing a command line cannot
  be parsed correctly without, so all three arrive with a definition set
  and none exist at Tier 0. The lexer asks through a small spec
  interface rather than taking the definitions, which is what lets a
  test answer the questions with no definition set existing.
- **`.env` file source.** An environment written down, so it takes the
  same key mapping and `export NAME=value` is accepted and ignored.
  Unlike the environment it belongs to this program, so a name that
  derives no key is an error with a line number rather than somebody
  else's variable.
- **`@file` response files**, because the Windows command-line length
  limit is real and this is the universal way around it. Expansion is a
  pass of its own, so the lexer keeps needing nothing but its arguments.
  Nesting is refused: a response file that includes another is a command
  line nobody can follow from the one they typed.
- **`cf_cli_args()`**, which returns the arguments in UTF-8. On Windows
  `main`'s argv arrives in the active code page, so a value containing
  any non-ASCII character is wrong before any parser sees it — and what
  the code page dropped cannot be converted back, which is why it reads
  `GetCommandLineW` rather than converting argv. Identity everywhere
  else.
- **Drop-in directory source** (`conf.d`), which is how systemd, sudo
  and apt let a package add configuration without editing a file it does
  not own. Files are read in byte order at one shared rank, so
  `10-base` losing to `90-site` is precedence rather than a merge rule
  and `explain()` names the file that won — which is the ordering that
  fell out of last-occurrence-wins rather than needing a rule of its
  own. Dotfiles are skipped, because an editor's `.swp` and a package
  manager's `.dpkg-new` both land in such a directory.
- **Prefix iteration** (`cf_iter_keys`, `cf_iter_children`) and array
  helpers. The questions a program actually asks are rarely "what is
  server.port" — they are "what are the elements of this array" and
  "which plugins are configured", and both needed the caller to build
  keys by hand and guess where to stop. Both are now a scan from one
  binary search, and nothing is allocated.
  A prefix matches at a segment boundary only, so `server` does not
  match `servername` — the bug every hand-written prefix check has.
- **Per-parameter policy** (D-33). A definition can carry the source
  names permitted to supply that key, in decreasing precedence —
  `{ "env", "user-file", NULL }`, which reads as the specification
  writes it. One list restricts and reorders at once, which is how an
  operator-controlled setting survives a command line trying to override
  it.
  A violation rejects the candidate rather than failing construction:
  refusing to start would let any user stop the program by passing a
  locked option, and for a secret on the command line the damage is done
  the moment it is typed. It is reported instead — in `explain()`, in
  the report, and at error severity in Doctor.
- **`cf_emit`**, which writes a configuration out — restricted, as the
  specification says, to a file ConfigForge owns and rewrites in full.
  `CF_EMIT_CONFIGURED` is the one that matters: it writes what a source
  configured and leaves out what nobody touched, so an overrides file
  stays small and a later release can still move a default.
  "Configured" means "did not come from the defaults source" rather than
  "differs from the default value". The two part company when someone
  sets a value that happens to equal the default: comparing values would
  drop it and let a later release move it, while provenance keeps the
  intent that was expressed.
  An array is all or nothing — emitting only the members that pass a
  filter would produce a shorter array, which is a different
  configuration rather than a subset of one. And a format with no array
  syntax refuses before writing anything, keeping the promise the INI
  encoder made.
- **Open prefixes** (`cf_builder_open`). Unknown-key rejection and a
  dynamic key space were mutually exclusive: a plugin's settings cannot
  be in the program's contract because the plugin is not in the program
  either. An exempt prefix is a hole of a stated size — everything
  outside it is still checked, and the prefix matches at a segment
  boundary so opening `plugins` does not open `pluginsomething`.
- **`CF_TRANSIENT`**, for a key that is a command rather than a setting.
  `--cf.explain` asks a question; a file that recorded it would ask the
  question again on every run that read the file.
- **The C++03 wrapper now covers iteration, emitting and reporting.**
  A wrapper that covers half its library is worse than none: it lets
  someone believe they can stay in C++ and then drops them into C.
  Iteration is `begin`/`end` over a real iterator type, which is valid
  C++03 and gives a C++11 consumer range-for over the same interface.
- **The threading contract is settled and written into the public
  header** (D-14): reads are safe concurrently, building and releasing
  are the caller's to synchronise. An unstated threading contract is
  assumed to be full internal locking by users and nothing at all by
  implementers.
- **Snapshots are reference counted** (`cf_config_ref`), which is
  stronger than the contract requires and gives the reload story a
  foundation. Retrofitting ownership later is the same class of mistake
  as retrofitting the provenance chain.
- **`cf_derive`** (D-34), which is what setting a value means when a
  snapshot is immutable: it returns another one. The original stays
  valid and unchanged, so a reader holding it does not have it move
  underneath them and a thread reading while another sets needs no lock.
  Provenance grows rather than collapsing. The change arrives from a
  source of its own above the command line, and the displaced value
  stays in the chain — so `explain()` afterwards says what it is now,
  what it was, and where that came from, which is the question somebody
  asks right after changing a setting.
  The contract travels with it: definitions, open prefixes and the
  unknown-key policy are inherited, because a derived configuration that
  accepted what the original refused would be a different contract
  wearing the same name.
- **Change notification** (D-35): `cf_changed`, `cf_watch_count`,
  `cf_watch_path`. Pollable, never a callback — a library that owns a
  thread and calls you back has made a threading decision that belongs
  to the caller, and calling back while that caller reads is the race
  the threading contract exists to avoid.
  A conflict the design expected did not appear. It predicted that
  enabling watch would change `cf_get_text`'s lifetime contract; because
  snapshots became immutable and reference counted for other reasons, a
  reload produces a *new* snapshot and the old one stays valid while
  anything holds it. Watching changes no contract at all.
  What is compared is modification time and size, which misses a file
  rewritten inside one clock tick at the same length. That is documented
  as a hint worth acting on rather than a guarantee; the exact answer is
  to rebuild and compare digests.
- **A codec from outside the library**: `cf_builder_file_codec` (C++:
  `Builder::fileWith`) reads a file through a `cf_codec` the caller
  defines - over libyaml's events, expat's callbacks, any streaming
  parser - since the document events are already format-neutral. It is
  handed over rather than registered, because a run-time registry would
  be global mutable state. `test_codec.c` is a complete one written
  against the public headers alone, and the values it produces are
  typed, validated and explained like any other.
- **A way in for whoever continues the work.** A guide for any
  contributor, on any machine, maps the repository, gives the
  build-verify-commit loop, the house rules and every trap this work
  fell into, and the recipes for extending it (now `CONTRIBUTING.md`).
  `docs/Roadmap.md` holds what is next, what is known to be wrong, and
  the ideas not yet built, and is kept in the same commit as the work.
  `CONTRIBUTING.md`, `SECURITY.md` (private reporting, and what is in
  scope: every reader of untrusted bytes), `CODE_OF_CONDUCT.md`, issue
  and pull request templates, and Dependabot for the CI actions.
- **Usage as a test.** `tests/unit/test_usage.c` is the smallest real
  program for each usage tier, compiled and run, so the tiers cannot
  name an interface that does not exist - which Design.md's did: its
  Tier 1 and Tier 2 examples called functions from an early draft that
  the library never had. They show the real API now.
- **jq recipes for reports** (Doctor.md, section 7a), each run against
  a real report, and the reasoning for not writing a query language of
  our own (Roadmap.md).
- **TOML**, as the subset D-23 described, built in and on by default:
  tables and arrays of tables, inline tables, dotted keys, basic and
  literal strings with every escape, integers in four bases, floats,
  booleans and arrays, each value with its line and column. Dates,
  multi-line strings and inf/nan are refused with a message saying what
  to write instead. It reads, it writes for `cf_emit`, and what it
  writes reads back as the same configuration; it is in the fuzzer and
  the amalgamation like the other readers.
  The round trip found that the emitter wrote arrays after tables,
  which TOML cannot express - an array after a sub-table's header lands
  in the sub-table. Arrays come before tables at every level now, which
  every format with arrays writes inline.
- **A handle an event loop can wait on** (D-35, option 3): `cf_watcher`,
  an inotify descriptor on Linux and one event HANDLE on Windows, plus
  `cf_watcher_wait` for a program with no loop. Still no callback and no
  thread. It watches each file's *directory*, because editors save by
  renaming a new file over the old one, so a wake-up means "ask now" and
  `cf_changed` remains the answer. A directory that does not exist yet
  is watched through its nearest ancestor and the watch moves down as
  the levels appear, so an optional file nobody has created can still
  wake the caller when it arrives. On macOS and the BSDs it is a kqueue,
  which watches what it has open rather than a name, so it watches each
  file as well as its directory and reopens everything on every drain.
  `CF_WAKE_KQUEUE` builds that path on Linux against libkqueue, and CI
  runs it there on every commit as well as on macOS.
- **Doctor proves CFD001, CFD007 and CFD013.** CFD001, an unreachable
  value, fires where it can be proved from one report: the same source
  sets a key twice in one file or command line, the later occurrence
  wins wherever it is read, and editing the earlier line has no effect.
  The broader reading - every shadowed candidate - cannot be proved from
  one environment and would bury the finding under precedence working
  as designed. CFD007 is a secret on the command line that no policy
  refused; CFD013 a policy that ranks a less specific source above a
  more specific one, which is what explains an `explain()` where the
  command line loses to a variable.
- **Doctor can be adopted on a project's own terms.** `--severity`
  reads a file of `CFD010 warning` lines, with an optional profile -
  `CFD008 error production` - and `off`; `--fail-on` sets the threshold;
  `--format sarif` writes SARIF 2.1.0 so a forge shows each finding on
  the line that caused it. Doctor.md had asked for all three from the
  first release, because a lint tool that cannot be tuned is turned off.
  Profiles arrive the way D-12 decided: as a label a rule's severity can
  follow - CFD008, "default-only in production", is a warning there and
  information elsewhere - not as a concept in the library.
  CFD010 is a warning by default now. A system file wholly overridden by
  a user's is often what somebody meant, and an error made that a
  failed build.
- **`doctor import-git`**, the first foreign adapter. It turns
  `git config --list --show-origin --show-scope` into a provenance
  report through the library's own writer, so every Doctor command runs
  on git's configuration unchanged - a scope that wins nothing is CFD010
  there too. Blind unless `--full`, because git configuration carries
  credentials more often than it looks; a key a report cannot carry is
  left out and counted rather than mangled into one that collides.
- **A licence: zlib.** A binary built with the library, firmware
  included, owes nobody a notice; every source distribution keeps one,
  so the single-file amalgamation carries it at its top. Installed with
  the headers. The options weighed are D-36.
- **A bill of materials.** `docs/Dependencies.md` lists every
  dependency with its licence and when it is needed - the default build
  needs none - and each build generates an SPDX 2.3 SBOM from the
  options it was configured with, installed beside the licence.
  `gate.dependencies` fails when the build looks for something the page
  does not name, and `gate.sbom` when the SBOM does not parse or
  disagrees with the project's version and licence.
- **CFD007 sees files.** A report records, for a sensitive value that
  came from a file, whether every user of the machine can read that
  file - the library records it because Doctor judges other machines'
  reports and must never look at its own disk. Windows cannot say with
  a single bit, so it says nothing rather than guessing.
- **The C++03 wrapper covers change notification**: `Config::changed()`
  and `Watcher`, which owns the handle and is not copyable - two owners
  of one descriptor is a double close - plus the `dir()` and `dotenv()`
  sources it had been missing.
- **Three more Doctor rules** that a single report can prove from its
  definitions alone: `CFD005` a key with no definition, `CFD009` a
  deprecated key something is still supplying, `CFD011` a key set to an
  empty value — which is not the same as being unset, and is usually a
  variable that expanded to nothing rather than a decision.
- **ConfigForge Doctor**: `dump`, `explain`, `lint`, `diff`, and
  `lint --baseline`, which records existing findings as accepted so that
  only new ones fail. A tool that cannot be adopted gradually is a tool
  nobody adopts.
- **Provenance report** (schema v1) and **Report Replay**.
- **C++03 wrapper**, compiled as C++98 by a gate.
- **Amalgamation**, compiled and run by a gate.
- `cf_version()`, `cf_feature_at()`, and a gate that fails when the
  header version and the project version disagree.
- **A deterministic mutation fuzzer** over the codecs, the `.env` lexer
  and the binary image. The seed is the bug report; the generator is
  written out rather than taken from `rand()`, which is reproducible on
  no two machines.
- **`gate.formats`**, which checks every format string in the library
  against what `cf_fmt` actually supports. `cf_fmt` has no width,
  precision or flags, and an unsupported conversion is copied out
  literally — which is how every provenance report carried `%08x` for
  many commits. Proved by putting that bug back.
- **`test_complexity`**, which measures the claims that are shapes:
  resolution at one size and four times it, where `O(n log n)` and
  `O(n squared)` are 4.3x and 16x apart. A regression from a binary
  search to a scan would have passed every other test here.
- clang-format and clang-tidy as build targets and gates.
- cmake-format and cmake-lint, so the build files get the same treatment
  as the C sources.
- **A compiler-verified warning standard** (D-32). The flags are grouped
  by what they protect rather than by which compiler has them, and each
  one is put to the compiler at configure time with `-Werror` set, so a
  compiler that merely warns about an unknown `-W` flag still fails the
  check. No table to keep true.

### Changed

- **A value containing `${` is refused** (D-10). References to other
  values are not supported yet, and taken literally,
  `cache.dir = ${HOME}/cache` created a directory called `${HOME}` -
  and the day references arrive, every such configuration would have
  changed meaning without a word. It is an invalid value like any other:
  construction fails and says where, unless the parameter asked for
  fallback, in which case `explain()` shows it refused. `$${` is a
  literal `${`. A program's own default is code rather than
  configuration and is left alone, and a replayed report is not refused
  the second time round. A `.env` written for a tool that does expand
  `${VAR}` now fails loudly rather than silently meaning something else.

- **Within one source, the later occurrence of a key now wins.** It was
  the first, which is the convention nowhere: a command line where
  `--port=1 --port=2` gives 2, an INI file where the second assignment
  wins, a drop-in directory where `90-site` overrides `10-base`. Found
  by an end-to-end run where a response file beat the arguments typed
  after it.
  The environment is a set and has no order of its own, so where both
  the escaped and the natural spelling are present the escaped one wins
  by construction rather than by which pass happened to run second.

### Fixed, and it mattered

- **The library did not build on FreeBSD.** The stack check reads the
  `.su` files `-fstack-usage` writes, and expected GCC's
  `file:line:column:function`; FreeBSD's clang 19 writes
  `file:line:function`, so nothing was read and the check failed the
  build on an empty table. Both forms are read now, and a file in
  neither form fails with its first line quoted rather than an internal
  error. Found by the first build in a real FreeBSD machine
  (`scripts/buildenv/freebsd.sh`).

- **Doctor did not build at CMake's own Release settings on Alpine.**
  At `-O3` Alpine's gcc inlined every lint rule into `main` - each is
  called exactly once - without sharing their buffers, and `main` came to
  4416 bytes against a budget of 2048; `-Werror` made that a failed
  build. Ubuntu's gcc at the same level, and every preset (none of which
  is `-O3`), stayed under, which is why only the release job found it.
  The rules now run from a table through a pointer, which no compiler
  inlines into one frame, and `main` is 1328 bytes there. The CI Alpine
  job now builds Release, so it is checked before a tag rather than at
  one.
- **The suite did not build in MSVC's Release.** `test_numeric` makes
  infinity and NaN by dividing by a zero in a variable, since `INFINITY`
  and `NAN` are C99; the optimiser saw the constant, warned "potential
  divide by 0" (C4723), and `/WX` made it an error. Every Windows preset
  is Debug, so only the release job would have built it. The zero is
  `volatile` now.
- **`test_complexity` failed on correct code under load.** It compared
  one key space of 4000 keys against one of 16000, and on a 12 MiB cache
  the first fit and the second did not, so the ratio measured the cache:
  8 to 12 times for fourfold data, against a bound of 8. It now resolves
  the same total number of keys as many small spaces or a few large
  ones, both in cache, so the ratio is the cost per key: 0.8 to 1.7 for
  correct code under any load tried, about 4 for a quadratic one, and
  the bound is 2.5.

- **An image's provenance travelled and nothing read it.** With
  `CF_IMAGE_PROVENANCE` the writer stored every candidate - source,
  outcome, value, location - and the reader loaded the winners and said
  "image" for all of them, so the reason to carry the chain, a device
  with no filesystem still able to say why a value is what it is, was a
  claim. Loading now takes each value's location from its winning
  candidate: on the device, `explain()` says `release.ini:2:1`, the line
  on the build machine. Found by writing `examples/embedded.c`, whose
  comment said so before the code did. With the lookup disabled,
  `test_image` fails.

- **Frames that were larger than they needed to be**, found by the stack
  report on its first run. The flattener kept 24 bytes for each of its
  32 nesting levels where 8 hold the same (a 32-bit index, a 16-bit
  length, a flag): 512 bytes off every frame that reads a document,
  `dir_load` 1344 to 832 at short limits. The inotify drain read into a
  kilobyte where two of the largest records are enough, the loop
  draining until empty either way. `cf_emit` held a fixed kilobyte for
  encoder state; `CF_ENCODER_STATE_MAX` follows the limits now, and each
  encoder asserts at compile time that it fits. The INI encoder had its
  nesting fixed at 32 regardless of the limit. Without floating point
  and with 64-byte keys, every library function now fits in a kilobyte.

- **The TOML decoder broke the stack budget**, by four times: thirty-two
  open tables and two dotted keys each held a key-sized buffer per name,
  8.7 KB in one frame (10.9 KB once `-Os` inlined the callers). Linux
  CI had been red since TOML landed, because MSVC, where it was tested,
  has no stack check. The names now share one key-sized buffer, which
  costs nothing: the whole path has to fit in one key anyway. The
  `portable` and `minimal` presets now build optimised (`-O2`, `-Os`),
  so the inlined case is checked on every verify; that also found a
  `system()` result that a `(void)` cast does not silence under glibc's
  fortified headers.
- **TOML did not compile without floating point** (`CF_WITH_REAL=OFF`,
  the `minimal` preset): its number buffer was sized by the float
  digits. It is sized by `CF_VALUE_TEXT_MAX` now, and a float in such a
  build is refused by name, which `test_toml` checks.
- **`cf_ks_resolve` could fail silently.** It allocated a scratch array
  for the merge sort, set the key count to zero when there was no room,
  and returned `void`. Between roughly 11.7 and 12 kilobytes of fixed
  arena, `cf_builder_create` therefore *succeeded* and handed back a
  configuration with no keys in it — a device in that window would have
  booted with every value at its default and no indication that anything
  had gone wrong, which is worse than not booting.
  It returns `cf_bool` now and the builder reports it, naming the number
  of candidates it could not sort.
- **`cf_build_in`**, which was missing. `cf_arena_fixed` existed and
  nothing in the builder accepted an arena, so the claim that a target
  with no heap can hand over a buffer and have the library work inside
  it had no way to be true. The arena is borrowed: `cf_config_free`
  never frees a buffer this library did not allocate.

### Interface safety

- **An installed library now ships facts about itself, not defaults.**
  The `CF_WITH_*` options were defaulted in `cf_port.h`, so a consumer
  compiling with a plain `-I` against an installed library saw
  `CF_WITH_REAL` as 1 even when the library had been built with 0. That
  is not a link error in general: `CF_WITH_REAL` decides whether
  `cf_value`'s union holds a double, so the two sides disagree about
  `sizeof` and the corruption surfaces somewhere else entirely. The link
  error that revealed it was the lucky outcome.
  The defaults moved to `cf_build_options.h`, which exists twice on
  purpose: the source tree's copy holds `#ifndef`-guarded defaults for
  someone compiling the sources, and the copy generated at configure
  time states this build's values unconditionally and is the one that
  gets installed. `gate.install` compiles a consumer with a plain `-I`
  and checks both the headers and the compiled library agree — proved by
  making the generated header lie.

### Security

- **explain() and inspect() printed sensitive values in the clear**, and
  so did the reason a sensitive value was refused - which explain()
  shows and a strict definition raises as an error. Design.md said
  secrets must not appear in diagnostics; nothing checked it. The chain
  is still shown in full - which source won, which lost, where each was
  set - and each value of a `CF_SENSITIVE` key reads
  `<sensitive, N bytes>`, what a blind report gives. A refusal names
  the range or the type and not the value. `test_secrets` checks all of
  it; with the redaction disabled it fails five times, printing exactly
  the leak it is there to prevent. `cf_ks_explain` and `cf_ks_inspect`
  stay the raw renderers for a key space with no definitions;
  `cf_ks_explain_redacted` and `cf_ks_inspect_redacted` take them.
- **Freed memory no longer holds the configuration's secrets.** An
  arena now zeroes every byte it handed out before giving it back -
  through a volatile pointer, because a store to memory about to be
  freed is the textbook dead store an optimiser removes. That covers
  every value and the raw text of every file read, on a successful
  build, a failed one and an abandoned one; `cf_arena_wipe` does the
  same for a caller-owned arena (`cf_build_in`). `test_wipe` watches
  every block as it is released and searches it for the secret; with
  the wipe disabled, all three of its cases fail. A first version also
  tested an abandoned builder, which never holds the secret because
  nothing is read before create - a test that passed either way, so it
  was replaced by a build that fails after reading.
- **The binary image reader dereferenced a file-supplied index without
  bounding it.** Every region the header describes was validated against
  the image's length; the value index inside each entry was not, so a
  corrupt image could read anywhere. Found by a mutation fuzzer on its
  first run — the image reader is the one reader here that dereferences
  offsets taken from its input, which is exactly why it was the most
  valuable thing to fuzz.
  Bounds are now written as subtraction rather than addition, because
  two 32-bit values and a one can wrap where `size_t` is 32 bits and a
  wrapped bound passes every check it was meant to fail. The chain
  region is validated too, so a reader added later does not inherit an
  unchecked offset.

### Fixed

- **A path outside the Windows code page could not be opened.** The
  platform layer called the code-page ("A") functions and the file
  reader called `fopen`, so a configuration under a name the active code
  page cannot spell - a Greek letter on a Turkish or Western machine -
  was unreadable, unstampable and unlistable. Paths are UTF-8 at the
  interface (D-15) and now UTF-16 to Windows: every path goes through
  one conversion into a "W" function, and files open through
  `cf_platform_fopen`, which is `_wfopen` there and `fopen` everywhere
  else. `test_unicode` builds such a tree and reads it as a file, a
  drop-in directory and a change check; against the old calls it fails.
  Its first version used only Turkish letters and passed against the
  old code too, because this machine's code page spells them - the
  alpha in its directory name is the part that proves anything.
- **A shared library was unusable on Windows and leaked internals
  elsewhere.** Nothing was marked for export, so a DLL exported nothing.
  Every public function is `CF_API` now - dllexport building the DLL,
  dllimport using it, `visibility("default")` under
  `-fvisibility=hidden` on ELF and Mach-O - and whether the build is
  shared is stated in the generated `cf_build_options.h`, so a consumer
  of an installed DLL is told rather than having to know. A CI job
  builds and runs the whole suite as a shared library on all three
  systems.
- **The Windows build had never been built.** The first MSVC run failed
  to compile `win32.c` - `_environ` declared by hand collided with the
  CRT's macro - and two `/W4` warnings stopped the tests and Doctor. The
  suite then failed one test for the right reason: `cf_cli_args` reads
  the real wide command line on Windows, and the test handed it an
  invented argv. It now uses the process's own arguments, and
  `unit.test_lex.utf8` asserts the non-ASCII round trip the wide path
  exists for. The four gates that drive the compiler with a GCC-style
  command line are registered only where one exists.
- **A drop-in directory edited in place was not a change.** `cf_changed`
  stamped a directory by its own modification time, which moves when a
  file is added or removed and not when one is rewritten. A directory is
  now stamped by what it holds.
- **The `analyze` preset had never analysed anything.** cppcheck defines
  none of the compiler's macros, so `cf_port.h` stopped it at its
  `#error` for want of a 64-bit type in every translation unit. Told
  which compiler it is looking at, it analyses the library clean; the
  tests get its warnings and not its style class, which calls a test
  asserting a constant on purpose "a condition that is always true".
- **The clang job could not have passed.** Clang 18 rejected the fixed
  arena's casts under `-Wcast-align`, and clang-tidy 18 failed the
  library on nineteen findings, two of them analyzer paths through an
  image that had not opened and an explain buffer that was NULL with a
  capacity. Both are closed - the image is zeroed before anything can
  fail, a NULL buffer always measures - and the rest were one-line
  fixes. clang-tidy now checks the library and Doctor, not the tests
  and examples, whose forty findings were unchecked `printf` results.
- **The C format gate depended on the formatter's version.**
  clang-format 18, which CI installs, and 22 disagreed on three lines;
  they are written so that both leave them alone.
- **One leaked secret was three Doctor errors.** A candidate rejected by
  policy was also counted as a contract violation (CFD006) and as a
  source that lost (CFD010). A rejection is reported once, by the rule
  that owns it.
- **Rounding carry did not travel past the last digit.** The formatter
  handled a carry out of the leading digit and silently produced `"1:"`
  when the last one overflowed. Found by clang-tidy noticing the dead
  store that was the symptom.
- **Digest was the literal format string.** The report wrote `%08x%08x`
  through a formatter that has no width specifiers, so every report
  carried `fnv1a:%08x%08x`. The test only checked the prefix.
- **Emission put root keys after the first section**, so an INI file
  written by the library read back as a different configuration. Fixed by
  ordering leaves before containers at every level, which fixes it for
  every format rather than in one codec.
- **Key space insertion was quadratic.** Two-phase construction with one
  merge sort at resolve.
- **GCC-only warning flags were handed to every compiler**, which would
  have broken a real clang build. Found by clang-tidy's front end.
- Arena leak in Doctor, unaligned fixed arenas, a key space that kept
  working after a failed init, `-Wundef` on a feature macro visible in
  one translation unit and not another.

### Notes

- `cmake-format` with `keyword_case: upper` rewrote the *variable* in
  `get_filename_component(name "${f}" NAME)` to `NAME`, because the token
  matches a keyword of that command, and silently broke two gates. The
  setting is now `unchanged`: a formatter that can change meaning by
  spelling gets one job, whitespace. The gates caught it, which is the
  argument for having them.

### Removed

- **`CF_WITH_WATCH`**, which switched nothing. It was off by default, so
  `cf_has_feature("watch")` said no on every build while `cf_changed`
  and `cf_watcher` worked on all of them. The feature list now reports
  "watch" where the platform has a handle to wait on, which is the only
  thing the word could honestly mean.

- The hand-written `Makefile` (D-31). The no-build-system path is the
  amalgamation, which is generated from the real sources and tested on
  every commit rather than merely present.

## 0.1.0

Milestone M0: portability layer, exact shortest-round-trip numeric
conversion, arena, value model, flat key space with the provenance
chain, definitions and validation, sources, `explain()` and `inspect()`,
and the `cf_config` facade.
