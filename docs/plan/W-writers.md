# W - the writers that are missing

The maintainer, 2026-12-31: reading comes first, then writing, and a format that is
read and not written is planned and then done. HTML has no writer on purpose: a
page's data is read, and a page is not made from it.

What holds for every card here:

- The writer is a file of its own, `lib/serialize/src/<format>_emit.c`, on the
  `cf_sink`, compiled where `CF_WITH_EMIT` is on (D-150); `bson_emit.c` is the model of a
  binary one and `yaml_emit.c` of a text one. The codec gets `CF_CODEC_WRITE`, its
  encoder and the size of its state; nothing public is added for it.
- What the format has no form for is refused, never dropped or changed: `cf_dom_write`,
  `cf_emit` and `convert` say it with the path, as they do for the formats there are.
- The document read again by the reader here has the same values. The same document is
  read by a reader that others use, and gives the same values there.
- The new file is named in `scripts/generate/amalgamate.py` and
  `scripts/check/mutation-long.txt`. docs/Formats.md, README's table and CHANGELOG say it.
- Tests: the format's own unit test, `unit.test_fuzz`'s round trip, `codec.convert`.

<a id="w-1"></a>
## W-1 - A writer of `.properties`

* **id**: W-1
* **goal**: `configforge convert app.yaml --to properties` writes a file that Java reads.
* **why**: `.properties` is changed in place already and cannot be made from nothing.
* **needs**: nothing
* **size**: small
* **version**: 2.16.0
* **status**: done (b6c9f231)
* **decided**:
  * A table is a prefix: `server.port=8080`. A name with a `.` in it is refused, since it would be read as two.
  * A value is its text; the reader gives text, as INI, XML and CSV do, and the contract types it (D-24).
  * An array and an empty table are refused. A null is the text `null`, as INI writes it and as an edit in place already did.
  * `\\`, a line break, a tab, `=`, `:`, `#`, `!` and a blank at a text's beginning are escaped as `Properties.store` escapes them; the rest is UTF-8 as it is.
* **files**: `lib/serialize/src/properties_emit.c`, new; `lib/serialize/src/properties.c`; its unit test.
* **steps**:
  1. The test first: documents of every type, name and depth written and read again. See it fail: the codec has no writer.
  2. The writer, and what it refuses.
  3. The other reader over the same documents, and the round trip in `unit.test_fuzz`.
  4. The documents.
* **accept**: random documents read by `java.util.Properties` to the same values, where a Java is at hand, and by a reader of its rules in the test where none is.
* **stop if**: the reader here cannot take a form that Java writes.
* **docs**: `docs/Formats.md`, `README.md`, `CHANGELOG.md`.
* **notes**: empty.

<a id="w-2"></a>
## W-2 - A writer of KDL

* **id**: W-2
* **goal**: `convert --to kdl` writes a KDL 2 document.
* **why**: KDL is read, by D-146, and not written.
* **needs**: nothing
* **size**: small
* **version**: 2.16.0
* **status**: open
* **decided**:
  * The projection D-146 reads, the other way: a key is a node, a value its one argument, a table its children, an array its arguments when it holds values only.
  * An array of tables or of arrays is refused if D-146 has no form for it that is read back the same.
  * A name that is no bare identifier and every text is quoted; `#true`, `#false`, `#null`.
* **files**: `lib/serialize/src/kdl_emit.c`, new; `lib/serialize/src/kdl.c`; its unit test.
* **steps**:
  1. The test first: documents of every type, name and depth written and read again. See it fail: the codec has no writer.
  2. The writer, and what it refuses.
  3. The other reader over the same documents, and the round trip in `unit.test_fuzz`.
  4. The documents.
* **accept**: the documents read by `@bgotink/kdl`, which held the reader too, to the same values.
* **stop if**: a value of the model has two readings in D-146.
* **docs**: `docs/Formats.md`, `README.md`, `CHANGELOG.md`.
* **notes**: empty.

<a id="w-3"></a>
## W-3 - Writers of HOCON and HCL

* **id**: W-3
* **goal**: `convert --to hocon` and `--to hcl` write documents that their own readers take.
* **why**: both are read (D-144, D-145) and not written.
* **needs**: nothing
* **size**: medium
* **version**: 2.16.0
* **status**: open
* **decided**:
  * HOCON: `name = value` a line, tables in braces, the outer braces left out; a name with anything but letters, digits, `-` and `_` is quoted.
  * HCL: attributes only, `name = value`, a table as an object value, since a block and an object are read as one; a name that is no identifier is quoted in an object and refused at the top.
  * A `${` and a `%{` in a text of HCL are doubled; every text is quoted in both.
* **files**: `lib/serialize/src/hocon_emit.c` and `hcl_emit.c`, new; `hocon.c`, `hcl.c`; their unit tests.
* **steps**:
  1. The test first: documents of every type, name and depth written and read again. See it fail: the codec has no writer.
  2. The writer, and what it refuses.
  3. The other reader over the same documents, and the round trip in `unit.test_fuzz`.
  4. The documents.
* **accept**: the documents read by lightbend/config and by HashiCorp's reader, as the readers here were held, to the same values.
* **stop if**: an object of HCL at the top cannot hold what a block does.
* **docs**: `docs/Formats.md`, `README.md`, `CHANGELOG.md`.
* **notes**: empty.

<a id="w-4"></a>
## W-4 - Writers of property lists, XML and binary

* **id**: W-4
* **goal**: `convert --to plist` and `--to bplist` write what `plutil` and `plistlib` read.
* **why**: both forms are read (D-143) and not written.
* **needs**: nothing
* **size**: medium
* **version**: 2.16.0
* **status**: open
* **decided**:
  * XML: Apple's DOCTYPE, `<plist version="1.0">`, tabs as `plistlib` has them; a null is refused.
  * Binary: `bplist00`; the objects as they come, the table of offsets last, equal texts written once only when that needs no storage. Offsets and references in the narrowest width that holds them.
  * The binary form needs the count of its objects before the first reference: the places are kept in the sink's work storage; a sink that lends none is refused by name.
* **files**: `lib/serialize/src/plist_emit.c` and `bplist_emit.c`, new; `plist_xml.c`, `bplist.c`; the unit test.
* **steps**:
  1. The test first: documents of every type, name and depth written and read again. See it fail: the codec has no writer.
  2. The writer, and what it refuses.
  3. The other reader over the same documents, and the round trip in `unit.test_fuzz`.
  4. The documents.
* **accept**: random documents read by Python's `plistlib` to the same values, both forms.
* **stop if**: `cf_sink` cannot be given the storage without a change of its interface.
* **docs**: `docs/Formats.md`, `README.md`, `CHANGELOG.md`.
* **notes**: empty.

<a id="w-5"></a>
## W-5 - Writers of Bencode and Ion

* **id**: W-5
* **goal**: `convert --to bencode` and `--to ion` write them.
* **why**: both are read (D-142) and not written.
* **needs**: nothing
* **size**: medium
* **version**: 2.16.0
* **status**: open
* **decided**:
  * Bencode: a dictionary's keys are sorted by their bytes, as BEP 3 asks: `cf_dom_write` gives them sorted, and the encoder refuses one out of order. A boolean, a null and a real are refused.
  * Ion: the version marker, a symbol table of the names before the document, then the struct. Lengths come first, so a container's is patched as BSON's is, in a VarUInt of a fixed width, which Ion allows.
  * An Ion name is numbered when it is met; the table comes first, so the tree is gone through twice.
* **files**: `lib/serialize/src/bencode_emit.c` and `ion_emit.c`, new; `bencode.c`, `ion.c`, `dom.c`; their unit tests.
* **steps**:
  1. The test first: documents of every type, name and depth written and read again. See it fail: the codec has no writer.
  2. The writer, and what it refuses.
  3. The other reader over the same documents, and the round trip in `unit.test_fuzz`.
  4. The documents.
* **accept**: `bencode.py` and `amazon.ion` read random documents to the same values.
* **stop if**: the order of the keys cannot be had without a change of what other formats write.
* **docs**: `docs/Formats.md`, `README.md`, `CHANGELOG.md`.
* **notes**: empty.

<a id="w-6"></a>
## W-6 - A writer of Protocol Buffers by a descriptor set

* **id**: W-6
* **goal**: `cf_schema_codec` makes a codec that writes a message too, and `convert --to protobuf --schema s.pb --message pkg.M` uses it.
* **why**: services speak it; it is the most used format here that is not written.
* **needs**: nothing
* **size**: large
* **version**: 2.17.0
* **status**: open
* **decided**:
  * The encoder reaches its schema through the codec: `cf_codec` gets, as its last member, `encoder_self`, taken in place of `encoder` where `size` reaches it, as `decode_self` is to `decode` (D-92).
  * The document is a tree (`cf_dom_write`): a length comes before what it measures, so sizes are counted first and bytes written after, in one pass each. No length is padded.
  * Fields in the order of their numbers, numbers of a repeated field packed as the schema says, a value of the wrong type or past its range refused with its path, a name the message has not refused, a missing `required` field refused. A field of proto3 without presence that has its default is written none.
* **files**: `lib/serialize/src/protobuf_emit.c`, new; `protobuf.c`, `schema_codec.c`, `cf_serialize.h`, `dom.c`; the unit test.
* **steps**:
  1. The test first: documents of every type, name and depth written and read again. See it fail: the codec has no writer.
  2. The writer, and what it refuses.
  3. The other reader over the same documents, and the round trip in `unit.test_fuzz`.
  4. The documents.
* **accept**: Google's `protobuf` reads random messages of every type to the same values, and writes them to the same bytes.
* **stop if**: the schema's tables cannot be shared by the reader and the writer.
* **docs**: `docs/Formats.md`, `README.md`, `CHANGELOG.md`.
* **notes**: empty.

<a id="w-7"></a>
## W-7 - A writer of Thrift by its compiler's JSON

* **id**: W-7
* **goal**: both protocols are written by `cf_schema_codec`'s codec.
* **why**: Thrift is read (D-264) and not written.
* **needs**: W-6
* **size**: medium
* **version**: 2.17.0
* **status**: open
* **decided**:
  * `encoder_self` of W-6. A list's and a map's count comes first, which the tree knows.
  * What D-264 refuses to read is refused to write.
* **files**: `lib/serialize/src/thrift_emit.c`, new; `thrift.c`; the unit test.
* **steps**:
  1. The test first: documents of every type, name and depth written and read again. See it fail: the codec has no writer.
  2. The writer, and what it refuses.
  3. The other reader over the same documents, and the round trip in `unit.test_fuzz`.
  4. The documents.
* **accept**: Apache's Python library reads random structs in both protocols to the same values.
* **stop if**: as W-6.
* **docs**: `docs/Formats.md`, `README.md`, `CHANGELOG.md`.
* **notes**: empty.

<a id="w-8"></a>
## W-8 - A writer of Avro's container file

* **id**: W-8
* **goal**: `convert --to avro` writes a file of one record.
* **why**: Avro is read (D-148) and not written.
* **needs**: nothing
* **size**: medium
* **version**: 2.17.0
* **status**: open
* **decided**:
  * The schema is made from the document: a record a table, an array's items of one type or a union of those there are, `long`, `double`, `string`, `boolean`, `null`.
  * A name that Avro does not allow is refused. One block, no compression, a sync marker made from the schema's bytes so that a document is always the same file.
* **files**: `lib/serialize/src/avro_emit.c`, new; `avro.c`; the unit test.
* **steps**:
  1. The test first: documents of every type, name and depth written and read again. See it fail: the codec has no writer.
  2. The writer, and what it refuses.
  3. The other reader over the same documents, and the round trip in `unit.test_fuzz`.
  4. The documents.
* **accept**: `fastavro` reads random documents to the same values.
* **stop if**: a union of records cannot be told apart by the reader here.
* **docs**: `docs/Formats.md`, `README.md`, `CHANGELOG.md`.
* **notes**: empty.

<a id="w-9"></a>
## W-9 - Writers of FlatBuffers and Cap'n Proto by their schemas

* **id**: W-9
* **goal**: both are written by `cf_schema_codec`'s codec.
* **why**: both are read (D-265, D-266) and not written.
* **needs**: W-6
* **size**: large
* **version**: 2.17.0
* **status**: open
* **decided**:
  * `encoder_self` of W-6. FlatBuffers is written from its end as `flatc` does, Cap'n Proto as one segment in the stream's framing, packed where the codec's kind is.
  * What the readers refuse is refused to write.
* **files**: `lib/serialize/src/flatbuffers_emit.c` and `capnp_emit.c`, new; `flatbuffers.c`, `capnp.c`; their unit tests.
* **steps**:
  1. The test first: documents of every type, name and depth written and read again. See it fail: the codec has no writer.
  2. The writer, and what it refuses.
  3. The other reader over the same documents, and the round trip in `unit.test_fuzz`.
  4. The documents.
* **accept**: `flatc --json` and `capnp convert` give the same values back.
* **stop if**: a sink that is written front to back cannot take FlatBuffers without the whole buffer in work storage, and none is lent.
* **docs**: `docs/Formats.md`, `README.md`, `CHANGELOG.md`.
* **notes**: empty.
