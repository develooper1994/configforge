# X - more formats, and what a format is

The group for `docs/Roadmap.md` lines 156-225 ("More formats, and what a
format is", asked 2026-11-13) and lines 1013-1037 (the serialization
sources, laid out by what they share). Every card here adds a codec to the
library `lib/serialize/` the way CBOR was added (D-91,
`lib/serialize/src/cbor.c`) or measures what that library does with them.
The first card, X-1, spells out every file a new binary codec touches; the
later codec cards say "as X-1" and name only what differs. Each card is
read cold against the tree before it opens (docs/Plan.md, "Read again
after the layout changes"); line numbers are those of `main` at b507f16 (checked 2026-11-26).

Versions (docs/Maintaining.md:99-114): X-1 to X-17 belong to **2.1.0**
("more formats"): their CHANGELOG heading is `## 2.1.0 — unreleased` (the
first of them creates it above `## 1.9.0 — unreleased`, `CHANGELOG.md:6`).
X-18 to X-21 belong to **1.8.0**'s theme ("the serialization sources laid
out by what they share"); 1.8.0 is released (`CHANGELOG.md:76`), so their
entries go under `## 1.9.0 — unreleased` and each card says so.

Order: X-18 to X-21 do not wait for X-1 to X-17 and should land first
(Roadmap: "before MISRA and before the P cards: moving the code after
they have touched it is moving it twice"). Once X-19 has landed, a new
codec's writer is `<fmt>_emit.c` and its reader `<fmt>.c` (D-150), and
X-1's file list reads that way; a codec that landed before X-19 is split
by X-19.

Decisions D-141 to D-150 are allotted: D-141 MessagePack and the pattern
every binary codec after it follows; D-142 the other self-describing binary
formats (BSON, UBJSON, Smile, Ion, Bencode: each card appends its own
paragraph to D-142 with a "Built:" line); D-143 property lists; D-144 HCL;
D-145 HOCON; D-146 KDL; D-147 TLV as it is met; D-148 formats bound to a
schema; D-149 the codec benchmark and text handed over in place; D-150 the
serialization sources' layout.

Not here: "whole or as a stream" (`docs/Roadmap.md:181-`) is the 2.0 stream
reader, the maintainer's.

Common to the codec cards (so a card need not say it again):

* Every new codec is an option of the build, on by default, with no
  dependency (`docs/Roadmap.md:185-187`: every format is an option of the
  build): `CF_WITH_<NAME>`, in the list `CF_FEATURES`
  (`cmake/ConfigForgeOptions.cmake:112-130`).
* Every text a codec reads is checked UTF-8 by `cf_text_is_utf8`
  (`lib/text/include/configforge/cf_text.h`; D-108) and refused by name
  when it is not. A byte string is refused by name as in CBOR (D-91): a
  configuration has no type for bytes.
* Every refusal goes through `cf_error_set` then `cf_error_place`, one
  reason from `CF_REASON_*` (D-107), as `cbor_fail` does (`cbor.c:91-96`);
  the place is `<file>, byte <n>` (D-91, "Places").
* A length, a count and a depth are checked against the bytes left and
  `CF_MAX_DEPTH` before anything is read or reserved (D-91, D-82), so a
  count of four billion costs nothing.
* Text a binary format stores whole is handed to the sink where it lies in
  the document, not copied: `cf_value_text(&v, (const char*)p, n)` with `p`
  into `in->p` (as `cbor_definite` does, `cbor.c:214-230`).
* The codec is read and written unless its card says why not. The writer is
  a `cf_encoder` over `cf_sink` (`cbor.c:925-945`), never deterministic, and
  a literal `${` stays literal (D-91): the encoder doubles each `${` in a
  text it writes, with `CF_CODEC_BINARY` set and `cf_encoder_head` first in
  its state (`cbor.c:711-715`).

---

---

<a id="x-27"></a>
## X-27 - The codec tool reads by a schema: `--schema` and `--message`

* **id**: X-27
* **goal**: `configforge codec` reads a Protocol Buffers, Thrift, FlatBuffers or Cap'n Proto document when it is given its compiled schema, in every command that only reads the document.
* **why**: `cf_schema_codec` (D-262, D-264 to D-266) is reachable from C alone; a person with such a file can check nothing in it, nor say where a value stands, without writing a program.
* **needs**: nothing
* **size**: medium
* **version**: 2.8.0
* **status**: done (952caccc)
* **decided**:
  * D-275. The tool has no such option today: `codec_named` (`tools/codec/detect.c:124`) knows the built-in codecs only.
  * Four options, on `check`, `dump`, `textconv`, `convert`, `get`, `split`, `patch`, `select` and `redact`:
    * `--schema <file>`: the compiled schema, read whole; no default. `-` is a usage error, since the document may be standard input.
    * `--message <name>`: the full name of the message, struct or table a document is; no default.
    * `--as <kind>`: with `--schema` its names are `protobuf`, `thrift-binary`, `thrift-compact`, `flatbuffers`, `capnp` and `capnp-packed`, for the six kinds of `cf_codec_schema`; no default, and the kind is never guessed from a file's name or content.
    * `--unknown refuse|skip`: `CF_SCHEMA_UNKNOWN_REFUSE` or `CF_SCHEMA_UNKNOWN_SKIP`; default `refuse`, the library's.
  * `--schema` without `--message` or without `--as`, `--message` or `--unknown` without `--schema`, and an option given twice are the command's usage error, exit 2. `check` with several files reads them all by the one schema.
  * Messages, all exit 2: `codec: no schema format '<x>'; there are: protobuf, thrift-binary, thrift-compact, flatbuffers, capnp, capnp-packed`; `codec: cannot read <file>` as for a document; for a schema that is not one, a message it lacks or a kind that the build left out, `codec: ` and the library's own message, unchanged. A document that the schema does not fit is exit 1, as any malformed document.
  * The code: a new file `tools/codec/schema.c` with `typedef struct codec_schema { const char* path; const char* message; const char* unknown; cf_codec_schema by; cf_codec codec; } codec_schema;`, `int codec_schema_option(codec_schema* s, const char* arg, const char* next)` (1 taken, 0 not its own, -1 malformed, as `em_option` of `tools/codec/embed.c` answers) and `int codec_schema_open(codec_schema* s, const char* as, cf_arena* ar, const cf_codec** out)`. `codec_read` (`tools/codec/detect.c:143`) gets a last parameter `codec_schema* by`, NULL from a command without the options; when it has a path, `codec_schema_open` stands where `codec_named` does. The codec is named by its kind and has no extensions.
  * Read only. None of the four has a writer, so a write back in place is refused as it is today by `codec_writes` (`tools/codec/convert.c:168`): `patch`, `select`, `redact`, `split` and `convert` need a target that writes (`--to`, or `--out` with a known extension).
  * Compressed documents are unpacked first, as for any format; the schema itself is not.
  * `detect`, `format`, `recode`, `set`, `unset`, `uncomment` and `combine` do not take the options: the first is about a format that is not known, the next five write the document's own format, and `combine` would need a schema for each file.
  * No CMake option: a build without the four formats keeps the options and answers with the library's message. The library does not change, so nothing is paid outside this tool.
  * Taken from `protoc --decode`, `flatc --json`, `capnp convert` and `buf convert`, by their documentation: schema and message by name on the command line. No code is copied.
  * Rejected: reading `.proto`, `.thrift`, `.fbs` or `.capnp` text (a second compiler, D-262); a guess of the kind (the bytes do not say which of Thrift's protocols, or of Cap'n Proto's forms, they are in); a writer (four encoders for a tool nobody asked to write with); one option that holds all (`--schema kind:message:file` breaks on a Windows path).
* **files**: `tools/codec/schema.c` (new), `tools/codec/codec.h`, `tools/codec/codec.c`, `tools/codec/detect.c`, `tools/codec/dump.c`, `tools/codec/convert.c`, `tools/codec/edit.c`, `tools/codec/split.c`, `tools/codec/patch.c`, `tools/codec/combine.c`, `tools/codec/CMakeLists.txt`, `tests/codec/schema.cmake` (new), `tests/codec/data/` (new fixtures), `tests/codec/CMakeLists.txt`, the four `scripts/check/*_fixtures.py`; last `docs/Tools.md`, `docs/Formats.md`, `docs/Guide.md`, `docs/decisions/D-275.md`, `CHANGELOG.md`.
* **steps**:
  1. Fixtures: each of `scripts/check/protobuf_fixtures.py`, `thrift_fixtures.py`, `flatbuffers_fixtures.py` and `capnp_fixtures.py` also writes its first schema and first document as files, `tests/codec/data/schema.<kind>` and `tests/codec/data/doc.<kind>`, from the bytes that the vectors header already has. Where its compiler is not installed, the bytes are taken from the header.
  2. The test: `tests/codec/schema.cmake`, one more name in `cf_codec_scripts`, given `-DPROTOBUF=${CF_WITH_PROTOBUF}` and the same for the other three. For each kind that is built: `check` is 0; `dump` and `convert --to json` hold a value the vectors name; `get` prints it; a document cut by one byte is exit 1; a schema cut by one byte and a message that does not exist are exit 2 with the library's text. For one that is not built: exit 2 and the option's name.
  3. The usage cases in the same script: each option alone, twice, without its value; `--schema -`; an unknown `--as`; `--unknown maybe`; `set --schema`; `patch` without a target that writes; standard input as the document; a document in gzip.
  4. Build, run `ctest --test-dir build -R codec.schema --output-on-failure`, see it fail.
  5. `tools/codec/schema.c`, its prototypes in `codec.h`, its line in `tools/codec/CMakeLists.txt`.
  6. The parameter of `codec_read` and its callers; then the options in each command's own loop. Where a command's sink lends no work storage the reader says so: lend it from the command's arena, as `dp_work` does.
  7. The usage text and the header comment of `codec.c`.
  8. The pages; format, code map, `git add -A`.
* **accept**: `codec.schema`, `codec.usage` and the other `codec.*` tests; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI. A build with the four options off passes too.
* **stop if**: a command needs a function that the library does not export; the tool links the public library only.
* **docs**: `docs/decisions/D-275.md` and its row; `CHANGELOG.md` "### Added"; `docs/Tools.md` (the synopsis, a section "By a schema" with one example a format, the table of commands and their C calls: `cf_schema_codec`); `docs/Formats.md` (the sentence that a Protocol Buffers schema is no built-in CLI codec now names the options; a TLV layout still is not one); `docs/Guide.md` (one line in each of the four sections); `docs/Roadmap.md`.

---

<a id="x-28"></a>
## X-28 - TOML numbers of any length

* **id**: X-28
* **goal**: a TOML integer or real is read whatever its number of digits, and a number is refused only for its value or its syntax.
* **why**: `x = 1.0000000000000000000000000000000000000000` is valid TOML and is refused for the room of a buffer (`malformed number: too many digits`), which says nothing true about the document; JSON and YAML read it.
* **needs**: nothing
* **size**: small
* **version**: 2.8.0
* **status**: done (751ccaa0)
* **decided**:
  * D-274. `toml_number` (`lib/serialize/src/toml.c:1309`) copies the digits without `_` into a buffer of `CF_VALUE_TEXT_MAX + 8` bytes. A number that fits keeps that path, byte for byte.
  * One that does not is read on for its syntax, with `long_number` set, as `CF_NUMBERS_TEXT` has it today: `toml_number_put` (`lib/serialize/src/toml.c:1071`) loses the condition and the sentinel, and `TOML_NUMBER_CAPACITY` goes away with its three uses as a syntax message.
  * A long integer is refused as `the integer does not fit in 64 bits` (`CF_REASON_NUMBER_RANGE`): it has no leading zero, so it is past the range. Under `CF_NUMBERS_TEXT` it is its text, as now.
  * A long real without `_` is parsed from the document's own bytes by `cf_text_to_f64_flags`, as now under `CF_NUMBERS_TEXT`. It rounds right at any length.
  * A long real with `_` is copied without them into storage from the sink's `reserve_work`, of the token's length, and parsed there. A sink that has or lends none refuses with `a real this long with digit separators needs work storage, which its sink does not lend` (`CF_REASON_STORAGE`). The configuration's and the tree's sinks lend it.
  * Without `CF_WITH_REAL` a real of any length is refused as before (`this build has no floating point support`).
  * Every other message stays: `malformed number`, a leading zero, no digit after the point or in the exponent, out of a real's range, underflow. A number that is long and malformed now has the message of its fault.
  * No option, no public name, no limit of its own: the document's size bounds it, and the time is linear in it.
  * The way is ConfigForge's own under `CF_OVERFLOW_TEXT`; `cf_text_to_f64_flags` is what the other readers call. No code is copied.
  * Rejected: a larger buffer (stack for everybody, and still a limit); `_` cut out in the document (it is const); a real cut to its first digits (rounds wrong).
* **files**: `lib/serialize/src/toml.c`, `lib/config/tests/test_toml.c`, `lib/config/tests/test_number_options.c`, `lib/config/tests/test_reader_corpus.c`, `tests/fuzz/tomldiff.known`; last `docs/Limits.md`, `docs/decisions/D-274.md`, `CHANGELOG.md`.
* **steps**:
  1. The tests. In `test_toml.c`, the six cases that want `too many digits`: the integer wants `does not fit in 64 bits`; `1.000…0`, `1e000…0`, `1.000…0e-5`, `1000…0.1` and `1000…0e1` are read and have the double that a C compiler gives the same text. New: each with one `_`; with a `+` and a `-`; 1,000 digits after the point; the halfway case `9007199254740993.` with 40 zeros, and the same with a last `1`; 39 and 40 characters (the buffer's end); a long number followed by `x`, `_`, `.`, by `__` inside and by the end of the file; 400 digits and `e-400`; 400 digits alone (out of range).
  2. In `test_number_options.c` the case `1.0_000…` is read; in `test_reader_corpus.c` the comment about a float of 60 digits says that it is read.
  3. A sink whose `reserve_work` is NULL, and one whose `reserve_work` returns NULL, refuse the real with `_` by the new message and read the one without. `test_oom_paths.c` meets it through the configuration.
  4. Build, run `ctest --test-dir build -R 'unit.test_(toml|number_options|reader_corpus)' --output-on-failure`, see them fail.
  5. The code. `toml_number` keeps its 1,024 bytes of stack in `minimal`.
  6. The rule `too many digits` out of `tests/fuzz/tomldiff.known`; run `fuzz.toml` and `fuzz.tomldiff` for ten minutes each. tomlc17 may refuse a longer real than its own buffer holds: that is a `lib-refuses` rule with its message.
  7. The stream: the same documents through `cf_codec_decode_stream`, a byte at a time, give the same values.
  8. Measure: `cf_bench` on the TOML documents before and after, within 1 % (instructions, by callgrind); one real of 1 MiB of digits reads in time linear to one of 256 KiB.
  9. The page, format, `git add -A`.
* **accept**: the tests above, `unit.test_fuzz`, the TOML conformance suites; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI.
* **stop if**: TOML's instructions grow by more than 1 %, or the text of a long number is not one run of bytes in the streaming reader.
* **docs**: `docs/decisions/D-274.md` and its row; `CHANGELOG.md` "### Changed"; `docs/Limits.md` (the TOML paragraph: no limit on digits, and what a sink without work storage refuses); `docs/Roadmap.md`.

---

<a id="x-29"></a>
## X-29 - Protocol Buffers extensions, when asked

* **id**: X-29
* **goal**: a program that asks for it reads the extensions that a descriptor set defines, each under the name `[pkg.ext]`.
* **why**: a proto2 or an edition's file that uses `extend` can only be refused, or read with the extension passed over in silence, though the set says what it is.
* **needs**: the codec tool's `--schema`, for its flag alone (named in words, so that `ready.py` can pass before it is)
* **size**: medium
* **version**: 2.8.0
* **status**: done (6b8e85f0)
* **decided**:
  * D-282. It comes last in 2.8.0, after X-27, whose tool is where it is of most use.
  * `cf_codec_schema` gets a last member `size_t extend`, with `CF_SCHEMA_EXTEND_REFUSE = 0`, the default, and `CF_SCHEMA_EXTEND_READ = 1`. `CF_CODEC_SCHEMA_INIT` ends with the first. Another value is `CF_E_DEFINITION`: `` schema '%s': `extend` is neither CF_SCHEMA_EXTEND_REFUSE nor CF_SCHEMA_EXTEND_READ ``.
  * **It is a `size_t` and not an `int`**: `unknown` is an `int` at the end of the structure, with four bytes of padding after it where a pointer has eight, so an `int` would lie inside the size of a program built before, on bytes nobody set. The member is read only when `size` reaches its end; a shorter structure is `REFUSE`.
  * With another kind than `CF_SCHEMA_PROTOBUF`, `READ` is `CF_E_DEFINITION`: `schema '%s': only Protocol Buffers has extensions`.
  * `REFUSE` is today's behaviour whole (D-262): the field is one that the schema does not have, and `unknown` decides.
  * The name is `[` and the full name and `]`, as protobuf's text format and its JSON write it: `[acme.trace]`, and `[acme.Outer.trace]` for one declared inside a message. A key of a configuration cannot hold `[`; with the source's `CF_FOLD_NAMES` the key is `_acme.trace_`, and without it the source is refused by the message there is. So it is for documents (`cf_dom_read`, `cf_convert`, the tool) first, and the guide says so.
  * Where they are: field 7 of a file's descriptor and field 6 of a message's, each a `FieldDescriptorProto` whose field 2 is the message it extends. `pb_index` (`lib/serialize/src/protobuf.c:411`) keeps them in the sink's work storage when they are asked for, and does not look at them when they are not. After `pb_names` (`lib/serialize/src/protobuf.c:678`) each finds the message it extends by the hash once and is put in that message's chain, so that the cost is the set's size and not messages times extensions. One that extends a message which the set does not define is passed over: no document can reach it.
  * `pb_load_message` (`lib/serialize/src/protobuf.c:928`) adds its chain after its own fields, before they are sorted, through `pb_field_of`. The full name is built in the work storage. Everything after is a field's: repeated, packed, group, message, enum, the last one stands, a message in pieces.
  * Refused as the schema's fault, with the byte: an extension whose number is in none of the ranges that its message opens (field 5 of the message's descriptor, `start` in 1 and `end`, not included, in 2), `an extension outside the ranges that its message opens`; two of one number in one message, by the message there is; one named by less than its full name, by `pb_refer`'s; a message with `message_set_wire_format` (field 1 of its options) that has extensions, `a MessageSet, whose extensions have a form of their own`.
  * The tool of X-27 gets `--extensions`, a flag, off by default, valid with `--as protobuf` only, else the usage error.
  * No CMake option: about 1 KB inside `CF_WITH_PROTOBUF`, under the 4 KB that an option is worth. A build without Protobuf pays nothing; a document read without `extend` pays one comparison.
  * Taken from Google's protobuf, whose JSON form names an extension in brackets, and from nanopb, where an extension is read only when the program asks for it. No code is copied.
  * Rejected: the last part of the name alone (two packages may both have `trace`, and one may hide a field of the message); reading them by default (a document refused today would get keys nobody defined); an `extensions` table (a level that no other tool of the format has); custom options of the schema itself.
* **files**: `lib/serialize/include/configforge/cf_serialize.h`, `lib/serialize/src/protobuf.c`, `lib/serialize/src/schema_codec.c`, `scripts/check/protobuf_fixtures.py`, `lib/config/tests/protobuf_vectors.h`, `lib/config/tests/test_protobuf.c`, `lib/config/tests/test_fuzz.c`, `tests/fuzz/CMakeLists.txt`, `tools/codec/schema.c`, `tests/codec/schema.cmake`; last `docs/Guide.md`, `docs/Formats.md`, `docs/Tools.md`, `docs/decisions/D-282.md`, `docs/decisions/D-262.md`, `CHANGELOG.md`.
* **steps**:
  1. Fixtures: `protobuf_fixtures.py` gets a file with extensions of `t.base.Old`, which has `extensions 100 to 199`: a scalar, a packed list, an enum, a message, a group, one declared inside a message, and one of another package with the same last name. Messages with each, written by Google's library.
  2. The tests in `test_protobuf.c`: without `extend` each is refused by its number, and passed over with `skip`; with it each has its value under its name; the message is met inside another, in a list and in a map's value; an extension in pieces; one that comes before the message's own fields.
  3. The structure: the size before `extend` reads as `REFUSE`, with the padding after `unknown` filled with 0xFF; the value 2; the kind Thrift.
  4. Malformed sets, by hand: a number outside the ranges, at `start`, at `end - 1` and at `end`; a range with `end` below `start`; two extensions of one number; an extension with the number of a field; no extendee; an extendee without its dot; one that the set lacks (passed over); a MessageSet; 4,096 extensions of one message, whose time is linear.
  5. A configuration: refused without `CF_FOLD_NAMES`, `_t.base.trace_` with it.
  6. See them fail; the code; the storage running out at each place (`test_oom_paths.c`).
  7. `fuzz.protobuf` and `fuzz.protobuf_set` read each input a second time with `extend`; the new set and messages are seeds. Ten minutes each.
  8. Compare with Google's library on 10,000 random sets with extensions, as D-262 did; the script stays outside the repository and its result goes into D-282.
  9. The tool's flag and its cases; the pages; format, API reference, code map, `git add -A`.
* **accept**: `unit.test_protobuf`, `unit.test_fuzz`, `codec.schema`, `gate.abi`; ACCEPT-LINUX, ACCEPT-WINDOWS and ACCEPT-CI. The benchmark of a message without extensions is within 1 %.
* **stop if**: it takes more than 2 KB of code at `-Os` on a Cortex-M4, or a document read without `extend` gets slower.
* **docs**: `docs/decisions/D-282.md` and its row; a line in `docs/decisions/D-262.md` that D-282 amends "Refused"; `CHANGELOG.md` "### Added"; `docs/Guide.md` ("A Protocol Buffers message"); `docs/Formats.md`; `docs/Tools.md`; `docs/Roadmap.md`.
