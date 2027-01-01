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
* **notes**:
  * 2027-01-01, before step 2: the tables can be shared. `pb_load` makes them of the schema alone, with room that a `cfi_bin` lends, and no byte of a message is asked.
  * upb writes a message from its end to its start: a length is known when its message has been written, so nothing is counted in a pass of its own. The document is a tree here, so the same can be done, and it takes the place of the two passes decided above.
  * An encoder gets events in the order of the document and cannot go backwards. So the codec's last member is not `encoder_self` but one that takes the tree (`encode_tree`), which `cf_dom_write` asks first. `cf_emit`, which has events only, refuses such a codec and names `cf_dom_write`.
  * Steps 1 and 2 are done (D-339): `protobuf_emit.c`, and random messages of random schemas have the bytes of Google's protobuf. Left: `codec convert --to protobuf --schema`, whose tool still refuses a codec without an `encoder`, the round trip in `unit.test_fuzz`, and step 4.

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
