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
