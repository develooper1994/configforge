# Formats

Which standard each reader and writer follows, which version, how it is
held to it, and what it does not do - each refusal by name, never a file
read as something else. The scores are `docs/Conformance.md`'s, measured
by `verify -DEXTRA=conformance` against floors that only rise.

## Reading and writing

A reader and a writer are two things, and a format may have the one without the
other. A writer here makes a whole document from values; a value changed in place
in a document that is there is a third thing, and the table below says where a
format has that.

| | Formats |
| --- | --- |
| Read and written | JSON, JSON5 (written as JSON), TOML, YAML, INI, `.properties`, KDL, HCL, HOCON, XML, property lists (XML and binary), Ion, Bencode, CSV, TSV, JSON Lines, CBOR, MessagePack, BSON, UBJSON, Smile, Avro; by a schema Protocol Buffers, Thrift, FlatBuffers, Cap'n Proto |
| Read only, on purpose | HTML: a page's data is read, and a page is not made from it |

## Each format

| Format | Standard, version | Read | Write | Held to | Not supported, and what happens |
| ------ | ----------------- | ---- | ----- | ------- | ------------------------------- |
| JSON | RFC 8259 (ECMA-404, 2nd edition) | built in | yes | JSONTestSuite: 95/95 valid, 188/188 invalid, 95/95 values | a root that is not an object, refused by name (a configuration is a table) |
| JSON5, JSONC | JSON5 1.0.0; JSONC as its subset | built in (D-66) | as JSON | json5-tests: 83/83, 31/31, 83/83 values | identifier characters past ASCII are any non-space character, not Unicode's letter classes; Infinity and NaN are text |
| TOML | TOML 1.1.0, which takes in 1.0.0 | built in | yes | toml-test 1.1.0: 218/218, 502/502, 218/218 values | dates and times, inf and nan are their text, typed by the contract (D-62) |
| YAML | YAML 1.2.2 | built in (D-69); libfyaml 0.9.1+ or libyaml by choice | yes, block style | yaml-test-suite: 308/308 events, 122/122, 94/94, 110/110 values | several documents, a top level that is not a mapping, a key that is not a scalar, an empty key, an application's tag - each refused by name (D-39, D-63); YAML 1.1's booleans (yes/no) are text; read as a stream by the built-in reader only |
| INI | none: PHP's `parse_ini_file` for arrays (D-60) | built in | yes | the unit tests, and Python's `configparser`: 36/36 documents read the same, 12 more differing by design (below) | interpolation, multi-line values, escapes; a value with a line break is not written, by name |
| CBOR | RFC 8949 | built in (`CF_WITH_CBOR`, D-91) | yes: indefinite-length maps and arrays, numbers in preferred serialization | RFC 8949 Appendix A: 68/68 read and the rest refused by name; Appendix F.1: 94/94 refused; 55/55 values | byte strings, tags other than 0, 1, 32 and 55799, undefined and the other simple values, a key that is not text, an integer past 64 bits - each refused by name; Infinity and NaN are their text |
| MessagePack | MessagePack (`spec.md`) | built in (`CF_WITH_MSGPACK`, D-141) | yes: array 32 and map 32 heads, their counts patched; numbers and text in their shortest forms | msgpack-test-suite: 211/211 read and the rest refused by name; 7/7 malformed refused; 207/207 values | bin and every ext but the timestamp, which is its text (D-326), a key that is not a string, a uint 64 past 63 bits, the byte 0xc1 - refused by name; told from its content (D-341) |
| BSON | BSON 1.1 (bsonspec.org) | built in (`CF_WITH_BSON`, D-142) | yes: each document's length patched at its end; an integer in 32 bits when it fits, else in 64 | the bson-corpus of the MongoDB specifications: 56/56 read, to the values stated, and the rest refused by name; 75/75 malformed refused | byte strings, ObjectId, the internal timestamp, Decimal128, regular expressions, code, symbols, min and max key - refused by name; an array whose names do not count from 0; told from its content (D-341) |
| UBJSON | Universal Binary JSON, draft 12 (ubjson.org) | built in (`CF_WITH_UBJSON`, D-142) | yes: containers with their end markers, numbers in their narrowest type | no corpus exists: the draft's examples, and documents of `py-ubjson` with and without counts: 3/3 read the same | the high-precision number, a negative length, `$` without `#`, more than 65536 items that take no byte - refused by name; the no-op is read past; told from its content (D-341); Infinity and NaN are read as their text and refused by the writer |
| Smile | the Smile format, version 0 (FasterXML/smile-format-specification) | built in (`CF_WITH_SMILE`, D-142) | yes: nothing shared, integers and texts in their shortest token, reals as float 64 | no corpus exists: 8 documents that Jackson 2.17.2 wrote (`tests/fixtures/smile`), shared names and texts past a table's 1024 among them, read the same | big integers, big decimals, byte strings, a reference to a string that was not seen - refused by name; Infinity and NaN are read as their text |
| Ion | Amazon Ion 1.0, the binary encoding | built in (`CF_WITH_ION`, D-142) | yes: a length as short as it can be, a real in four bytes where they hold it; a name that came among the last ones is not repeated in the table of names | amazon-ion/ion-tests at 2635ef9, its binary files, each put in a list in a struct: valid 50/50, invalid 96/96, 37 more refused by the configuration model, by name; values 51/51 as `amazon.ion` reads them; 1500 random documents written here and read by `amazon.ion` to the same values | a timestamp of a year or a month alone, blobs, clobs, S-expressions, shared symbol tables, symbols without a text, integers past 64 bits signed, decimals of more than 63 bits - refused by name; annotations and padding are read past; a decimal is read as a real, Infinity and NaN as their text |
| Bencode | BitTorrent's encoding, BEP 3 | built in (`CF_WITH_BENCODE`, D-142) | yes: the keys in the order of their bytes; a real, a boolean and a null as their text | no corpus exists: BEP 3's examples, and documents that the `bencode.py` package writes, 4/4; 1500 random documents written here, each byte as `bencode.py` has it | a string that is not UTF-8 (the `pieces` of a torrent is one), a number that is not canonical, integers past 64 bits signed - refused by name; keys out of order are read |
| Avro, its container file | Apache Avro 1.11 | built in (`CF_WITH_AVRO`, D-148) | a whole document, whose schema it makes (D-340): 36,000 random ones read by `fastavro` 1.16.0 to the same values | no corpus exists: files that `fastavro` writes, 8/8 to the values it reads, and 15/15 malformed refused | several records, a compressed file, `bytes`, `fixed` and a `decimal`, a schema of more than 1024 types - each refused by name |
| Protocol Buffers, by a descriptor set | proto2, proto3 and editions as `protoc` describes them | built in (`CF_WITH_PROTOBUF`, by `cf_schema_codec`, D-262) | yes, a whole document by its schema (`cf_dom_write`, D-339): fields by number, lists packed as the schema says | no corpus exists: messages that Google's `protobuf` writes, 5/5 to the values it reads; 13,907 random messages of random schemas written here to that library's bytes | `bytes`, a uint64 past 63 bits, a number past its type, a field of another wire type, a missing `required` field; an unknown field unless the schema skips it, and an extension unless it reads them (D-282) - each refused with its byte; not detected from content |
| Thrift, by its compiler's JSON | the binary and the compact protocol, a struct without a message's header | built in (`CF_WITH_THRIFT`, by `cf_schema_codec`, D-264) | yes, a whole document by its schema (`cf_dom_write`, D-339): fields by number | no corpus exists: structs that Apache's library writes in both protocols, 8/8 to their values; 6,000 random structs of random schemas written here and read by that library to the same values | `binary`, a map whose key is no text, integer, boolean, enum or UUID; a field twice or of another type, a missing `required` field, a union without its one field; an unknown field unless the schema skips it - each refused with its byte; not detected from content |
| FlatBuffers, by its binary schema | a finished buffer, without a size before it | built in (`CF_WITH_FLATBUFFERS`, by `cf_schema_codec`, D-265) | by the same schema (D-339): 47,200 random buffers pass FlatBuffers' own verifier and are read by it to the same values | no corpus exists: buffers that `flatc` writes of JSON, 5/5 to their values | an offset out of the buffer, a missing `required` field, a union without its type, a `ulong` past 63 bits; the schema's file identifier when it is not there; an unknown field unless the schema skips it - each refused with its byte; not detected from content |
| Cap'n Proto, by its compiled schema | a message in the stream's framing, plain or packed | built in (`CF_WITH_CAPNP`, by `cf_schema_codec`, D-266) | by the same schema, plain or packed (D-339): 33,800 random messages are read by `capnp convert` to the same values | no corpus exists: messages that `capnp convert` writes, 5/5 to their values | a pointer out of its segment or to another kind of thing, `Data`, a `UInt64` past 63 bits, bytes after the message; a later schema's field unless the schema skips it - each refused with its byte; not detected from content |
| Property list, XML | Apple's PropertyList-1.0.dtd | built in (`CF_WITH_PLIST`, D-143) | yes: as Python's `plistlib` writes it; a null and a control character are not written, by name | no corpus exists: documents that Python's `plistlib` writes, each in both forms, 6/6; 1500 random documents written here in each form and read by `plistlib` to the same values | `data`, a document type with an internal subset, an entity that is not one of XML's five, an encoding that is not UTF-8 - refused by name; a `.plist` file of the binary form is read as that |
| Property list, binary | Apple's bplist00 | built in (`CF_WITH_PLIST`, D-143) | yes: references and offsets as narrow as they can be; equal texts are not shared | the same | data, UIDs, sets, an object inside itself, integers past 64 bits signed - refused by name |
| HCL, its values | HashiCorp HCL 2, native syntax | built in (`CF_WITH_HCL`, D-144) | yes: `name = value` a line, a table in braces, which is an object and no block; a name at the top that is no identifier is not written, by name | hashicorp/hcl at 94e232b, its specification's tests and its fuzzers' seeds: 20/20 read, 3/3 refused, 21 refused as code; 49/49 documents to the values its own reader has; 1500 random documents written here and read by that reader to the same values | expressions, templates (`${` and `%{`), a block defined twice, an identifier past ASCII - refused by name |
| HOCON, one document | lightbend/config's HOCON.md | built in (`CF_WITH_HOCON`, D-145) | yes: `name = value` a line, a table in braces | lightbend/config at a9e5a9d, its test files and its unit tests' lists: 115/115 read, 82/82 refused, 44 refused for a value from elsewhere; 11/11 equiv files as their original.json; 60/60 documents to the values its own reader has; 1500 random documents written here and read by that reader to the same values | substitutions, `include`, `+=` - refused by name; `.conf` is INI's, so an `application.conf` is read by naming the format |
| KDL 2, a node is a key | draft-marchan-kdl2 | built in (`CF_WITH_KDL`, D-146) | yes: a node a line, a text and a name that is no plain word quoted | kdl-org/kdl at 89c1087, its cases: 192/192 read, 95/95 refused, 51 refused for what a configuration has no place for; 192/192 as the canonical form expected of them; 60/60 documents to the values that @bgotink/kdl has; 2000 random documents written here and read by it to the same values | arguments with properties or children, type annotations - refused by name; of nodes with one name the last stands; version 1 is not read; an array of one value (it would be that value), an empty array or table, and an array of tables or of arrays are not written, by name |
| TLV | a layout the program gives; BER-TLV as X.690 section 8.1 and ISO/IEC 7816-4, DER (`CF_TLV_DER`), SIMPLE-TLV (`CF_TLV_SIMPLE`), KLV (`CF_TLV_KLV`, SMPTE ST 336: universal and local sets, a pack as bytes); a fixed layout's order of the fields, widths, implied length and packed head | `CF_WITH_TLV`, by `cf_tlv_codec` (D-93, D-147) | edited in place where each field is whole bytes in the order T, L, V, and not KLV (D-131) | the unit tests, fuzzed | indefinite BER lengths, a tag past 4 bytes, an unknown tag unless the layout skips or keeps it, under DER a form that is not the shortest - each refused by name |
| HTML, its data | the HTML standard's tokenizer, as far as it decides what is a tag, a script or a comment | built in (`CF_WITH_HTML`, D-313) | no | the unit tests, and 20000 random pages to the values that the lexbor engine's tree has | a page that ends inside a tag, a script, a comment or an element of text; one key from two places; a character set that is not UTF-8 - refused by name; character references other than numbers and `amp`, `lt`, `gt`, `quot`, `apos` stay as written; `application/ld+json` and everything else is passed over |
| CSV, TSV | RFC 4180, with UTF-8, LF as well as CRLF, and a tab for the comma in TSV | built in (`CF_WITH_CSV`, D-312) | yes: the columns in the order the records name them, CRLF, quotes where a field needs them | the unit tests, and random documents against a second reader of the same rules and Python's `csv` | a record of more or fewer fields than columns, a name twice, a quote inside a bare field, a lone CR - refused with their place; other separators and backslash escapes are not read; a column without a value in any record is not kept |
| JSON Lines | one JSON object a line (RFC 8259), UTF-8, LF or CRLF | built in (`CF_WITH_JSONL`, D-322) | yes: a record a line without blanks, LF | the unit tests, and fuzzed against the JSON reader line by line | an array or a scalar for a line, two objects on one line or one on two, an empty line before another - refused with their place |
| Java `.properties` | what `java.util.Properties.load` reads, as UTF-8 | built in | yes: a value a line by its whole path, escaped as `Properties.store` does, UTF-8 as it is; edited in place too | the unit tests, and Java's `Properties`: 60 of 60 documents read the same, 4 more differing by design; 1500 random documents written here and read by Java's `Properties` to the same values | an array, an empty table and a name with a `.` in it are not written, by name; a null is written as the text `null`, as INI's is; every value is read back as text |
| XML | XML 1.0, fifth edition | `CF_WITH_XML` | yes: the root `config`, a table an element, a value its text, an array its name repeated, `#text` beside attributes; `xmlns` and `xmlns:p` attributes of their table; a name that is no XML name, a prefix that no table around it declares, blanks at a text's end, an array of one element or none and an empty table are refused (D-308, D-311) | the unit tests | a DOCTYPE with an internal subset and so every entity but XML's five, a prefix that none declares, mixed content, an attribute and a child of one name, a list whose elements are apart - refused by name (D-23, D-308) |
| `.env` | none: the common dotenv convention | built in | no | the unit tests | variable expansion: `${...}` is the library's own references (D-10) |
| SQLite store | SQLite 3.35+ | `CF_WITH_SQLITE` | yes (`cf_write`) | the unit tests | - |
| the image | the library's own (`cf_image.h`) | built in | yes | the unit tests, fuzzed | - |
| the provenance report | the library's own, its JSON Schema published | yes (Report Replay) | yes | the report's schema | - |

What kind of format each built-in codec is - text or binary, self-describing
or bound to a schema, typed or not, with arrays or without, read, written or
both - is its capability flags (`cf_codec.caps`), which a program asks with
`cf_codec_kind` and searches with `cf_codec_select` (D-97). This table is
generated from them by `configforge codec formats --format markdown`, and a test fails
when the page and the codecs differ. "Read as" is `cf_format_reads`' answer
(2.4): events are `cf_codec_decode`, a tree `cf_dom_read`, a stream
`cf_codec_decode_stream` in a fixed window, lazily `cf_lazy_open`, in situ
`cf_codec_decode_insitu`, and a build may leave any but the first out:

<!-- formats:begin -->
| Format | Extensions | Kind | Read as | Write |
| ------ | ---------- | ---- | ------- | ----- |
| ini | .ini, .cfg, .conf | text, self-describing, untyped, arrays of values | events, tree, stream | yes |
| json | .json, .jsn | text, self-describing, typed, arrays | events, tree, stream, lazily, in situ | yes |
| json5 | .json5, .jsonc | text, self-describing, typed, arrays | events, tree, stream, lazily | yes |
| toml | .toml | text, self-describing, typed, arrays | events, tree, stream | yes |
| yaml | .yaml, .yml | text, self-describing, untyped, arrays | events, tree, stream | yes |
| xml | .xml | text, self-describing, untyped, arrays | events, tree | yes |
| properties | .properties | text, self-describing, untyped, no arrays | events, tree, stream | yes |
| csv | .csv | text, self-describing, untyped, arrays | events, tree, stream | yes |
| tsv | .tsv, .tab | text, self-describing, untyped, arrays | events, tree, stream | yes |
| jsonl | .jsonl, .ndjson | text, self-describing, typed, arrays | events, tree, stream | yes |
| cbor | .cbor | binary, self-describing, typed, arrays | events, tree, stream, lazily, in situ | yes |
| msgpack | .msgpack, .mpk | binary, self-describing, typed, arrays | events, tree, stream | yes |
| bson | .bson | binary, self-describing, typed, arrays | events, tree, stream | yes |
| ubjson | .ubj, .ubjson | binary, self-describing, typed, arrays | events, tree, stream | yes |
| smile | .smile, .sml | binary, self-describing, typed, arrays | events, tree, stream | yes |
| ion | .ion, .10n | binary, self-describing, typed, arrays | events, tree, stream | yes |
| bencode | .torrent, .bencode | binary, self-describing, untyped, arrays | events, tree, stream | yes |
| avro | .avro | binary, self-describing, typed, arrays | events, tree, stream | yes |
| hcl | .hcl, .tfvars | text, self-describing, typed, arrays | events, tree | yes |
| hocon | .hocon | text, self-describing, typed, arrays | events, tree | yes |
| html | .html, .htm | text, self-describing, typed, arrays | events, tree | no |
| kdl | .kdl | text, self-describing, typed, arrays | events, tree | yes |
| plist | .plist | text, self-describing, typed, arrays | events, tree | yes |
| bplist | .bplist | binary, self-describing, typed, arrays | events, tree | yes |
<!-- formats:end -->

`CF_FORMATS` says which formats a build has, in one list of names and families
(D-342); what it does not name is off, and what a named one reads with comes
along:

```sh
cmake -B build -DCF_FORMATS=text,cbor    # every text format, and CBOR
cmake -B build -DCF_FORMATS=json,yaml    # these two
```

The families are `text` (JSON among them), `binary`, `all` and `none`. Left
empty, each format's own option decides, and two switches beside them:
`CF_WITH_TEXT_FORMATS=OFF` and `CF_WITH_BINARY_FORMATS=OFF` leave out all
formats of one of the two kinds at once, whatever each one's own option says;
the TLV layouts go with the binary ones. JSON and JSON5 are in neither switch,
because reports are read with them: `CF_WITH_JSON` decides alone (D-150).

## Filter the format catalogue

`configforge codec list` is an alias for `configforge codec formats`. With
no filters it lists the built-in codecs available in the current build,
in the same order and output format as before.

- `configforge codec list --tag binary --tag length-prefixed --show-tags`
  requires both tags. Add `--match any` to accept either tag.
- `configforge codec list --support read --support write` requires both
  capabilities in this build. Support filters are independent of tags.
- `configforge codec list --support planned --tag schema-required --show-tags`
  shows the readers that are planned (Thrift, X-23, is one), which cannot
  read or write yet. Do not combine `planned` with `read` or `write`.

Use `--show-tags` to print hashtags, but enter tag names without the hash.
The known names are `text`, `binary`, `self-describing`, `schema-required`,
`delimiter`, `length-prefixed`, `item-count`, `fixed-width`, `varint` and
`break-marker`. A framing tag means at least one construct uses that
method; `self-describing` means an external schema is not required to
decode the representation. An empty match is not an error; an unknown
tag is. `--format markdown` works with the filters too.

A format that is read by the caller's schema is not a built-in codec and is not listed here:
Protocol Buffers, Thrift, FlatBuffers and Cap'n Proto are read with `--schema`, `--message` and
`--as` ([By a schema](Tools.md#by-a-schema)). A TLV layout is C, and no command takes one. Tags are catalogue metadata, not detection rules.

A document that starts with a UTF-8 byte order mark has it skipped, by
the JSON, JSON5, TOML, INI, YAML and `.properties` readers alike, at the
start only and with every line and column as if it were not there.

## Inspect and check from C

`cf_inspect_file(path, NULL, &how, &err)` returns the borrowed codec and
whether it was selected by name, extension or content. The selection is
not proof that a named or extension-selected file is valid.
`cf_check_file(path, NULL, &how, &err)` also validates the file and
reports a reader error and its location, without constructing a tree.
Pass a format string instead of NULL to disable guessing. An application
with its own buffer and codec may call `cf_codec_check` with a scratch
arena; the CLI uses that same validation operation.

`cf_write_new_file(cfg, path, NULL, &err)` is the non-overwriting variant
of `cf_write_file`: it finds the output format from the extension and
publishes a complete file only when the target is absent. Set a format
explicitly if the extension is missing. A filesystem that cannot publish
without replacing a target returns an error. The usual export and
managed-source writes are unchanged.

## What each format holds, and what a conversion loses

A file converted from one format to another is trusted because the new
file says what the old one said, so what a format cannot hold is written
once, as the bits `cf_format_holds` returns (D-109), and `configforge codec
convert`, the tests and this page all read it. A format that lacks a type
(integers, reals, booleans, and null for the formats that write one as
text) does not fail to write: the value is written as its text, and the
reader gives text back. Anything else a format lacks is left out by the
converter, which names it on standard error; nothing is lost quietly. No
pair keeps the order of keys (the converter writes a table's values, then
its arrays, then its tables), the order of an array's members is kept,
and NaN and the infinities are text in every format. A path of names to a
table, array or value is left out of a TOML or INI file when it is more
than `CF_KEY_MAX` less two bytes (254 by default), and a table or array
nested deeper than a format's reader accepts (`cf_format_limits`: 31
levels below the document for INI, JSON, JSON5, YAML and CBOR, 32 for TOML)
is left out of it. The tables are generated by `configforge codec pairs
--format markdown`, and a test fails when the page and the program differ:

<!-- pairs:begin -->
| What | ini | json | json5 | toml | xml | yaml | properties | csv | tsv | jsonl | cbor | msgpack | bson | ubjson | smile | ion | bencode | hcl | hocon | kdl | plist | bplist |
| ---- | --- | ---- | ----- | ---- | --- | ---- | ---------- | --- | --- | ----- | ---- | ------- | ---- | ------ | ----- | --- | ------- | --- | ----- | --- | ----- | ------ |
| integers | as text | yes | yes | yes | as text | as text | as text | as text | as text | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes |
| reals | as text | yes | yes | yes | as text | as text | as text | as text | as text | yes | yes | yes | yes | yes | yes | yes | as text | yes | yes | yes | yes | yes |
| booleans | as text | yes | yes | yes | as text | as text | as text | as text | as text | yes | yes | yes | yes | yes | yes | yes | as text | yes | yes | yes | yes | yes |
| null | as text | yes | yes | left out | as text | yes | as text | left out | left out | yes | yes | yes | yes | yes | yes | yes | as text | yes | yes | yes | left out | yes |
| arrays of values | yes | yes | yes | yes | yes | yes | left out | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes |
| empty arrays | left out | yes | yes | yes | left out | yes | left out | left out | left out | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | left out | yes | yes |
| arrays of tables | left out | yes | yes | yes | yes | yes | left out | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | left out | yes | yes |
| arrays of arrays | left out | yes | yes | yes | left out | yes | left out | left out | left out | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | left out | yes | yes |
| empty tables | left out | yes | yes | left out | left out | yes | left out | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | left out | yes | yes |
| names beyond letters, digits, _ and - | left out | yes | yes | yes | yes | yes | left out | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes |
| an empty name | left out | yes | yes | yes | left out | left out | left out | left out | left out | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes |
| line breaks in text | left out | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes |
| NUL bytes in text | yes | yes | yes | yes | left out | yes | yes | left out | left out | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | yes | left out | yes |

| From | To | Lost |
| ---- | -- | ---- |
| ini | json | nothing |
| ini | json5 | nothing |
| ini | toml | nothing |
| ini | xml | NUL bytes in text (left out) |
| ini | yaml | nothing |
| ini | properties | arrays of values (left out) |
| ini | csv | NUL bytes in text (left out) |
| ini | tsv | NUL bytes in text (left out) |
| ini | jsonl | nothing |
| ini | cbor | nothing |
| ini | msgpack | nothing |
| ini | bson | nothing |
| ini | ubjson | nothing |
| ini | smile | nothing |
| ini | ion | nothing |
| ini | bencode | nothing |
| ini | hcl | nothing |
| ini | hocon | nothing |
| ini | kdl | nothing |
| ini | plist | NUL bytes in text (left out) |
| ini | bplist | nothing |
| json | ini | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| json | json5 | nothing |
| json | toml | null (left out), empty tables (left out) |
| json | xml | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), an empty name (left out), NUL bytes in text (left out) |
| json | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| json | properties | integers (as text), reals (as text), booleans (as text), null (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| json | csv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| json | tsv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| json | jsonl | nothing |
| json | cbor | nothing |
| json | msgpack | nothing |
| json | bson | nothing |
| json | ubjson | nothing |
| json | smile | nothing |
| json | ion | nothing |
| json | bencode | reals (as text), booleans (as text), null (as text) |
| json | hcl | nothing |
| json | hocon | nothing |
| json | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| json | plist | null (left out), NUL bytes in text (left out) |
| json | bplist | nothing |
| json5 | ini | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| json5 | json | nothing |
| json5 | toml | null (left out), empty tables (left out) |
| json5 | xml | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), an empty name (left out), NUL bytes in text (left out) |
| json5 | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| json5 | properties | integers (as text), reals (as text), booleans (as text), null (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| json5 | csv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| json5 | tsv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| json5 | jsonl | nothing |
| json5 | cbor | nothing |
| json5 | msgpack | nothing |
| json5 | bson | nothing |
| json5 | ubjson | nothing |
| json5 | smile | nothing |
| json5 | ion | nothing |
| json5 | bencode | reals (as text), booleans (as text), null (as text) |
| json5 | hcl | nothing |
| json5 | hocon | nothing |
| json5 | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| json5 | plist | null (left out), NUL bytes in text (left out) |
| json5 | bplist | nothing |
| toml | ini | integers (as text), reals (as text), booleans (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| toml | json | nothing |
| toml | json5 | nothing |
| toml | xml | integers (as text), reals (as text), booleans (as text), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| toml | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| toml | properties | integers (as text), reals (as text), booleans (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| toml | csv | integers (as text), reals (as text), booleans (as text), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| toml | tsv | integers (as text), reals (as text), booleans (as text), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| toml | jsonl | nothing |
| toml | cbor | nothing |
| toml | msgpack | nothing |
| toml | bson | nothing |
| toml | ubjson | nothing |
| toml | smile | nothing |
| toml | ion | nothing |
| toml | bencode | reals (as text), booleans (as text) |
| toml | hcl | nothing |
| toml | hocon | nothing |
| toml | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out) |
| toml | plist | NUL bytes in text (left out) |
| toml | bplist | nothing |
| xml | ini | arrays of tables (left out), names beyond letters, digits, _ and - (left out), line breaks in text (left out) |
| xml | json | nothing |
| xml | json5 | nothing |
| xml | toml | nothing |
| xml | yaml | nothing |
| xml | properties | arrays of values (left out), arrays of tables (left out), names beyond letters, digits, _ and - (left out) |
| xml | csv | nothing |
| xml | tsv | nothing |
| xml | jsonl | nothing |
| xml | cbor | nothing |
| xml | msgpack | nothing |
| xml | bson | nothing |
| xml | ubjson | nothing |
| xml | smile | nothing |
| xml | ion | nothing |
| xml | bencode | nothing |
| xml | hcl | nothing |
| xml | hocon | nothing |
| xml | kdl | arrays of tables (left out) |
| xml | plist | nothing |
| xml | bplist | nothing |
| yaml | ini | null (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), line breaks in text (left out) |
| yaml | json | nothing |
| yaml | json5 | nothing |
| yaml | toml | null (left out), empty tables (left out) |
| yaml | xml | null (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), NUL bytes in text (left out) |
| yaml | properties | null (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out) |
| yaml | csv | null (left out), empty arrays (left out), arrays of arrays (left out), NUL bytes in text (left out) |
| yaml | tsv | null (left out), empty arrays (left out), arrays of arrays (left out), NUL bytes in text (left out) |
| yaml | jsonl | nothing |
| yaml | cbor | nothing |
| yaml | msgpack | nothing |
| yaml | bson | nothing |
| yaml | ubjson | nothing |
| yaml | smile | nothing |
| yaml | ion | nothing |
| yaml | bencode | null (as text) |
| yaml | hcl | nothing |
| yaml | hocon | nothing |
| yaml | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| yaml | plist | null (left out), NUL bytes in text (left out) |
| yaml | bplist | nothing |
| properties | ini | line breaks in text (left out) |
| properties | json | nothing |
| properties | json5 | nothing |
| properties | toml | nothing |
| properties | xml | NUL bytes in text (left out) |
| properties | yaml | nothing |
| properties | csv | NUL bytes in text (left out) |
| properties | tsv | NUL bytes in text (left out) |
| properties | jsonl | nothing |
| properties | cbor | nothing |
| properties | msgpack | nothing |
| properties | bson | nothing |
| properties | ubjson | nothing |
| properties | smile | nothing |
| properties | ion | nothing |
| properties | bencode | nothing |
| properties | hcl | nothing |
| properties | hocon | nothing |
| properties | kdl | nothing |
| properties | plist | NUL bytes in text (left out) |
| properties | bplist | nothing |
| csv | ini | arrays of tables (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), line breaks in text (left out) |
| csv | json | nothing |
| csv | json5 | nothing |
| csv | toml | empty tables (left out) |
| csv | xml | empty tables (left out) |
| csv | yaml | nothing |
| csv | properties | arrays of values (left out), arrays of tables (left out), empty tables (left out), names beyond letters, digits, _ and - (left out) |
| csv | tsv | nothing |
| csv | jsonl | nothing |
| csv | cbor | nothing |
| csv | msgpack | nothing |
| csv | bson | nothing |
| csv | ubjson | nothing |
| csv | smile | nothing |
| csv | ion | nothing |
| csv | bencode | nothing |
| csv | hcl | nothing |
| csv | hocon | nothing |
| csv | kdl | arrays of tables (left out), empty tables (left out) |
| csv | plist | nothing |
| csv | bplist | nothing |
| tsv | ini | arrays of tables (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), line breaks in text (left out) |
| tsv | json | nothing |
| tsv | json5 | nothing |
| tsv | toml | empty tables (left out) |
| tsv | xml | empty tables (left out) |
| tsv | yaml | nothing |
| tsv | properties | arrays of values (left out), arrays of tables (left out), empty tables (left out), names beyond letters, digits, _ and - (left out) |
| tsv | csv | nothing |
| tsv | jsonl | nothing |
| tsv | cbor | nothing |
| tsv | msgpack | nothing |
| tsv | bson | nothing |
| tsv | ubjson | nothing |
| tsv | smile | nothing |
| tsv | ion | nothing |
| tsv | bencode | nothing |
| tsv | hcl | nothing |
| tsv | hocon | nothing |
| tsv | kdl | arrays of tables (left out), empty tables (left out) |
| tsv | plist | nothing |
| tsv | bplist | nothing |
| jsonl | ini | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| jsonl | json | nothing |
| jsonl | json5 | nothing |
| jsonl | toml | null (left out), empty tables (left out) |
| jsonl | xml | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), an empty name (left out), NUL bytes in text (left out) |
| jsonl | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| jsonl | properties | integers (as text), reals (as text), booleans (as text), null (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| jsonl | csv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| jsonl | tsv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| jsonl | cbor | nothing |
| jsonl | msgpack | nothing |
| jsonl | bson | nothing |
| jsonl | ubjson | nothing |
| jsonl | smile | nothing |
| jsonl | ion | nothing |
| jsonl | bencode | reals (as text), booleans (as text), null (as text) |
| jsonl | hcl | nothing |
| jsonl | hocon | nothing |
| jsonl | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| jsonl | plist | null (left out), NUL bytes in text (left out) |
| jsonl | bplist | nothing |
| cbor | ini | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| cbor | json | nothing |
| cbor | json5 | nothing |
| cbor | toml | null (left out), empty tables (left out) |
| cbor | xml | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), an empty name (left out), NUL bytes in text (left out) |
| cbor | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| cbor | properties | integers (as text), reals (as text), booleans (as text), null (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| cbor | csv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| cbor | tsv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| cbor | jsonl | nothing |
| cbor | msgpack | nothing |
| cbor | bson | nothing |
| cbor | ubjson | nothing |
| cbor | smile | nothing |
| cbor | ion | nothing |
| cbor | bencode | reals (as text), booleans (as text), null (as text) |
| cbor | hcl | nothing |
| cbor | hocon | nothing |
| cbor | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| cbor | plist | null (left out), NUL bytes in text (left out) |
| cbor | bplist | nothing |
| msgpack | ini | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| msgpack | json | nothing |
| msgpack | json5 | nothing |
| msgpack | toml | null (left out), empty tables (left out) |
| msgpack | xml | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), an empty name (left out), NUL bytes in text (left out) |
| msgpack | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| msgpack | properties | integers (as text), reals (as text), booleans (as text), null (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| msgpack | csv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| msgpack | tsv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| msgpack | jsonl | nothing |
| msgpack | cbor | nothing |
| msgpack | bson | nothing |
| msgpack | ubjson | nothing |
| msgpack | smile | nothing |
| msgpack | ion | nothing |
| msgpack | bencode | reals (as text), booleans (as text), null (as text) |
| msgpack | hcl | nothing |
| msgpack | hocon | nothing |
| msgpack | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| msgpack | plist | null (left out), NUL bytes in text (left out) |
| msgpack | bplist | nothing |
| bson | ini | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| bson | json | nothing |
| bson | json5 | nothing |
| bson | toml | null (left out), empty tables (left out) |
| bson | xml | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), an empty name (left out), NUL bytes in text (left out) |
| bson | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| bson | properties | integers (as text), reals (as text), booleans (as text), null (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| bson | csv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| bson | tsv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| bson | jsonl | nothing |
| bson | cbor | nothing |
| bson | msgpack | nothing |
| bson | ubjson | nothing |
| bson | smile | nothing |
| bson | ion | nothing |
| bson | bencode | reals (as text), booleans (as text), null (as text) |
| bson | hcl | nothing |
| bson | hocon | nothing |
| bson | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| bson | plist | null (left out), NUL bytes in text (left out) |
| bson | bplist | nothing |
| ubjson | ini | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| ubjson | json | nothing |
| ubjson | json5 | nothing |
| ubjson | toml | null (left out), empty tables (left out) |
| ubjson | xml | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), an empty name (left out), NUL bytes in text (left out) |
| ubjson | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| ubjson | properties | integers (as text), reals (as text), booleans (as text), null (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| ubjson | csv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| ubjson | tsv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| ubjson | jsonl | nothing |
| ubjson | cbor | nothing |
| ubjson | msgpack | nothing |
| ubjson | bson | nothing |
| ubjson | smile | nothing |
| ubjson | ion | nothing |
| ubjson | bencode | reals (as text), booleans (as text), null (as text) |
| ubjson | hcl | nothing |
| ubjson | hocon | nothing |
| ubjson | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| ubjson | plist | null (left out), NUL bytes in text (left out) |
| ubjson | bplist | nothing |
| smile | ini | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| smile | json | nothing |
| smile | json5 | nothing |
| smile | toml | null (left out), empty tables (left out) |
| smile | xml | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), an empty name (left out), NUL bytes in text (left out) |
| smile | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| smile | properties | integers (as text), reals (as text), booleans (as text), null (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| smile | csv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| smile | tsv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| smile | jsonl | nothing |
| smile | cbor | nothing |
| smile | msgpack | nothing |
| smile | bson | nothing |
| smile | ubjson | nothing |
| smile | ion | nothing |
| smile | bencode | reals (as text), booleans (as text), null (as text) |
| smile | hcl | nothing |
| smile | hocon | nothing |
| smile | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| smile | plist | null (left out), NUL bytes in text (left out) |
| smile | bplist | nothing |
| ion | ini | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| ion | json | nothing |
| ion | json5 | nothing |
| ion | toml | null (left out), empty tables (left out) |
| ion | xml | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), an empty name (left out), NUL bytes in text (left out) |
| ion | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| ion | properties | integers (as text), reals (as text), booleans (as text), null (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| ion | csv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| ion | tsv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| ion | jsonl | nothing |
| ion | cbor | nothing |
| ion | msgpack | nothing |
| ion | bson | nothing |
| ion | ubjson | nothing |
| ion | smile | nothing |
| ion | bencode | reals (as text), booleans (as text), null (as text) |
| ion | hcl | nothing |
| ion | hocon | nothing |
| ion | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| ion | plist | null (left out), NUL bytes in text (left out) |
| ion | bplist | nothing |
| bencode | ini | integers (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| bencode | json | nothing |
| bencode | json5 | nothing |
| bencode | toml | empty tables (left out) |
| bencode | xml | integers (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), an empty name (left out), NUL bytes in text (left out) |
| bencode | yaml | integers (as text), an empty name (left out) |
| bencode | properties | integers (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| bencode | csv | integers (as text), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| bencode | tsv | integers (as text), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| bencode | jsonl | nothing |
| bencode | cbor | nothing |
| bencode | msgpack | nothing |
| bencode | bson | nothing |
| bencode | ubjson | nothing |
| bencode | smile | nothing |
| bencode | ion | nothing |
| bencode | hcl | nothing |
| bencode | hocon | nothing |
| bencode | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| bencode | plist | NUL bytes in text (left out) |
| bencode | bplist | nothing |
| hcl | ini | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| hcl | json | nothing |
| hcl | json5 | nothing |
| hcl | toml | null (left out), empty tables (left out) |
| hcl | xml | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), an empty name (left out), NUL bytes in text (left out) |
| hcl | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| hcl | properties | integers (as text), reals (as text), booleans (as text), null (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| hcl | csv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| hcl | tsv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| hcl | jsonl | nothing |
| hcl | cbor | nothing |
| hcl | msgpack | nothing |
| hcl | bson | nothing |
| hcl | ubjson | nothing |
| hcl | smile | nothing |
| hcl | ion | nothing |
| hcl | bencode | reals (as text), booleans (as text), null (as text) |
| hcl | hocon | nothing |
| hcl | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| hcl | plist | null (left out), NUL bytes in text (left out) |
| hcl | bplist | nothing |
| hocon | ini | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| hocon | json | nothing |
| hocon | json5 | nothing |
| hocon | toml | null (left out), empty tables (left out) |
| hocon | xml | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), an empty name (left out), NUL bytes in text (left out) |
| hocon | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| hocon | properties | integers (as text), reals (as text), booleans (as text), null (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| hocon | csv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| hocon | tsv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| hocon | jsonl | nothing |
| hocon | cbor | nothing |
| hocon | msgpack | nothing |
| hocon | bson | nothing |
| hocon | ubjson | nothing |
| hocon | smile | nothing |
| hocon | ion | nothing |
| hocon | bencode | reals (as text), booleans (as text), null (as text) |
| hocon | hcl | nothing |
| hocon | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| hocon | plist | null (left out), NUL bytes in text (left out) |
| hocon | bplist | nothing |
| kdl | ini | integers (as text), reals (as text), booleans (as text), null (as text), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| kdl | json | nothing |
| kdl | json5 | nothing |
| kdl | toml | null (left out) |
| kdl | xml | integers (as text), reals (as text), booleans (as text), null (as text), an empty name (left out), NUL bytes in text (left out) |
| kdl | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| kdl | properties | integers (as text), reals (as text), booleans (as text), null (as text), arrays of values (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| kdl | csv | integers (as text), reals (as text), booleans (as text), null (left out), an empty name (left out), NUL bytes in text (left out) |
| kdl | tsv | integers (as text), reals (as text), booleans (as text), null (left out), an empty name (left out), NUL bytes in text (left out) |
| kdl | jsonl | nothing |
| kdl | cbor | nothing |
| kdl | msgpack | nothing |
| kdl | bson | nothing |
| kdl | ubjson | nothing |
| kdl | smile | nothing |
| kdl | ion | nothing |
| kdl | bencode | reals (as text), booleans (as text), null (as text) |
| kdl | hcl | nothing |
| kdl | hocon | nothing |
| kdl | plist | null (left out), NUL bytes in text (left out) |
| kdl | bplist | nothing |
| plist | ini | integers (as text), reals (as text), booleans (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| plist | json | nothing |
| plist | json5 | nothing |
| plist | toml | empty tables (left out) |
| plist | xml | integers (as text), reals (as text), booleans (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), an empty name (left out) |
| plist | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| plist | properties | integers (as text), reals (as text), booleans (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| plist | csv | integers (as text), reals (as text), booleans (as text), empty arrays (left out), arrays of arrays (left out), an empty name (left out) |
| plist | tsv | integers (as text), reals (as text), booleans (as text), empty arrays (left out), arrays of arrays (left out), an empty name (left out) |
| plist | jsonl | nothing |
| plist | cbor | nothing |
| plist | msgpack | nothing |
| plist | bson | nothing |
| plist | ubjson | nothing |
| plist | smile | nothing |
| plist | ion | nothing |
| plist | bencode | reals (as text), booleans (as text) |
| plist | hcl | nothing |
| plist | hocon | nothing |
| plist | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| plist | bplist | nothing |
| bplist | ini | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out), line breaks in text (left out) |
| bplist | json | nothing |
| bplist | json5 | nothing |
| bplist | toml | null (left out), empty tables (left out) |
| bplist | xml | integers (as text), reals (as text), booleans (as text), null (as text), empty arrays (left out), arrays of arrays (left out), empty tables (left out), an empty name (left out), NUL bytes in text (left out) |
| bplist | yaml | integers (as text), reals (as text), booleans (as text), an empty name (left out) |
| bplist | properties | integers (as text), reals (as text), booleans (as text), null (as text), arrays of values (left out), empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out), names beyond letters, digits, _ and - (left out), an empty name (left out) |
| bplist | csv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| bplist | tsv | integers (as text), reals (as text), booleans (as text), null (left out), empty arrays (left out), arrays of arrays (left out), an empty name (left out), NUL bytes in text (left out) |
| bplist | jsonl | nothing |
| bplist | cbor | nothing |
| bplist | msgpack | nothing |
| bplist | bson | nothing |
| bplist | ubjson | nothing |
| bplist | smile | nothing |
| bplist | ion | nothing |
| bplist | bencode | reals (as text), booleans (as text), null (as text) |
| bplist | hcl | nothing |
| bplist | hocon | nothing |
| bplist | kdl | empty arrays (left out), arrays of tables (left out), arrays of arrays (left out), empty tables (left out) |
| bplist | plist | null (left out), NUL bytes in text (left out) |
<!-- pairs:end -->

Every text format is UTF-8 and nothing else (D-108): JSON, JSON5, TOML,
YAML, INI, `.properties` and `.env` refuse a byte that is not, with its
line and column and, when the bytes look like another encoding, its name,
and so do the response files, the environment, the arguments and the
program's own values (the memory and defaults sources). The binary
formats check the text strings they hold as they read them. XML is the
exception, for it declares its own encoding in the document
(`<?xml ... encoding="ISO-8859-1"?>`), and is read by that declaration. A
file in another encoding is read when its source names it, or by its
UTF-16 byte-order mark (`docs/Guide.md`, "Files in another encoding").

INI has no standard, so its reader is compared with the one most INI is
written for, Python's `configparser` (`RawConfigParser`: interpolation
off, keys keeping their case, a repeated key or section read with the
last one winning). `scripts/check/conformance.py` reads a set of small
documents - sections, dotted sections, keys, quoting, comments, blank
lines, empty values, duplicates, line endings, Unicode, refusals - with
both and compares the keys and their text, or that both refuse; the
score (`ini-configparser`) is in `tests/conformance/floor.txt` and
only rises. Where the two differ on purpose, the case is in the script's
`INI_CASES` with its reason, and the run fails if one of them starts to
agree, so the list stays true:

- quotes around a whole value are removed here, and kept by configparser;
- keys before any section are the root table's here, and refused by
  configparser (`MissingSectionHeaderError`);
- only `=` separates a key from its value here; configparser takes `:`
  too;
- no continuation lines here: an indented line is a line of its own and,
  with no `=`, is refused; configparser joins it to the value above;
- `name[]` and `name[i]` are an array's elements (D-60); configparser
  takes them as keys named so;
- a section's name is trimmed here, and text after its header's `]` is
  refused here, where configparser keeps the spaces and drops the text;
- `[DEFAULT]` is an ordinary section here, and configparser's values for
  every section;
- values are text, typed by the definition or by inference; configparser
  has `getint` and the like, and the comparison is of text.

A comment after a value is not one in either (configparser's
`inline_comment_prefixes` is off by default), and neither reads
interpolation: `%(a)s` and `${a}` are text in both reads of the file
(the library's `${...}` references belong to the configuration model,
D-10, not to the reader).

`.properties` is compared the same way with Java's
`Properties.load(Reader)` over UTF-8 (`scripts/check/PropsDump.java`, run
by `conformance.py` when a JDK is on the path; the score is
`properties-java`, D-134). Where the two differ on purpose, the case is in
`PROPERTIES_CASES` with its reason, and the run fails if one starts to
agree:

- an empty key (`=v`, `:v`) is the key `""` in Java and refused here: the
  key space has no empty key (D-24);
- a lone surrogate escape is kept by Java and refused here, as half a
  surrogate pair;
- a byte-order mark at the start is skipped here, as in every format
  (D-108), and is part of the first key in Java.

A format of one's own is a `cf_codec` (D-68), measured the same way:
`conformance.py --codec`.

## How the format is chosen (D-73)

Strategies in turn, the first that answers deciding; each says why
(`cf_source_file_format` reports it: named, extension or content).

1. The format the program names.
2. The name's extension, the builder's own codecs ahead of the built-in
   ones. It is taken as it stands. If it cannot read the file, the file is
   refused as before, and the error adds the format the content looks
   like: `(the content looks like yaml)` for a renamed file.
3. The content, when the name gives no format - no extension, or one no
   format claims. The first bytes only order the candidates (a CBOR map's
   first byte or the self-describe tag CBOR first, `{` or `[` JSON first,
   `<` XML, a `[section]` or `key =` line TOML and INI, a `key:` line
   YAML); reading decides. A CBOR map begins with a byte from `A0` to `BB`
   or `BF`, a UTF-8 continuation byte, or with the tag `D9 D9 F7`, and no
   UTF-8 text begins so: the look cannot send a text document to CBOR, and
   a binary file that is not CBOR is still refused, since the reading
   decides. Each codec reads the bytes into a
   sink that keeps a hash of the events, and one that accepts them and
   yields at least one keyed value is a candidate. A strict format - the
   builder's own, a binary one, JSON, JSON5, JSON Lines, TOML, XML - is taken at once. A loose one -
   YAML, INI - is taken only when no other loose format reads the bytes
   into different events; otherwise the file is refused as ambiguous,
   naming both. `.properties` is never chosen from content. A TLV codec
   is never chosen from content (`CF_CODEC_NAMED_ONLY`): a layout reads
   bytes no other format would refuse, so its name or its extensions
   choose it.

What the content tells, and by what (D-341):

| Format | Told by |
| --- | --- |
| JSON, JSON5, TOML, XML, property lists | reading it |
| YAML, INI | reading it, where nothing stricter does and the two agree |
| CBOR, MessagePack | a map's first byte, which no text begins with, then reading it |
| Smile, Ion, Avro, binary property lists | the mark that the format begins with |
| BSON | the length in its first four bytes, which is the document's |
| UBJSON, Bencode | its first two bytes, then reading it |
| JSON Lines | two lines at least, each a JSON value |
| CSV, TSV | asked last: a first line of two names or more, without blanks beside them, and records of as many fields |
| HCL, HOCON, KDL | not told, unless TOML reads the same document: name it |
| `.properties` | never: INI reads most of them |
| Protocol Buffers, Thrift, FlatBuffers, Cap'n Proto, TLV | never: the schema is named in any case |

A source of a configuration takes JSON Lines, CSV and TSV only by name or extension:
rows are data, and read by a guess they would set nothing and say nothing.

A drop-in directory chooses each file this way, with one difference: only a
name with no extension at all - a bare `10-base` - is read by its content, and
refused like any file when no format reads it. A name with an extension no
format claims - an editor's `x.toml~`, a package manager's `x.conf.dpkg-old` -
is refused, as before: read by its content, a backup would win over the file
it was copied from. Dotfiles - an editor's `.x.swp` - are still not listed at
all. A whole document in one environment variable
(`cf_builder_env_document`) is read the same way, the variable's name
standing for the file's: no extension to give a format, so the content
decides unless one is named. The provenance report records, for each source
that read a document, the format it was read as and how it was chosen
(`format`, `format_how`; Doctor.md section 4), and Doctor's `explain` prints
it beside the source.

An empty file, and text no format reads, is refused. `cf_codec_detect`
does the same for bytes of a program's own, and `cf_builder_document`
for a document held in memory.
