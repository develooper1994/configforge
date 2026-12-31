# Q - documents as a database

The maintainer, 2026-12-27: every format that is read may be treated as a database, with SQL and
no language of our own. The study is
[data-as-a-database.md](../research/data-as-a-database.md) and, for many files at once,
[parallel-formats.md](../research/parallel-formats.md); the five cards chosen
from them are built, and this page is what came after. The cards before it
(Q-1 to Q-7), Q-8 (`UPDATE`), Q-9 (many files), Q-10 (JSON Lines), Q-11 (`--jobs`) and
Q-12 (a script for DuckDB), Q-13 (`UPDATE` of a table), Q-15 (texts),
Q-16 (texts in `UPDATE`) and Q-18-m (`codec repair`) are in
[Done.md](Done.md).

All of them are open for 2.16.0 (the maintainer, 2026-12-31: "add them all to the next version").

<a id="q-19-m"></a>
## Q-19-m - `codec format` that keeps comments

* **id**: Q-19-m
* **goal**: `configforge codec format app.yaml --write` tidies indentation and spaces, and every comment stays where it was.
* **why**: the maintainer's, 2026-12-28. `codec format` lays a document out again already, and says that it loses the comments of YAML and TOML, so nobody uses it on a file of settings.
* **needs**: nothing
* **size**: large
* **version**: 2.16.0
* **status**: open
* **decided**:
  * Only white space changes: no quotes, no order of keys, no spelling of a number. The result has the same values and the same comments in the same order, which is checked before it is written.
  * TOML first, whose lines stand alone; then JSON5 and JSON with comments; then YAML, where white space has meaning.
  * No options of style. A file that is tidy already is not written.
* **files**: `lib/serialize/src/docedit.c` for what it knows of the bytes between values; `tools/codec/tidy.c`, new; `tests/codec/tidy.cmake`, new; the documents.
* **steps**:
  1. The test: for each document of the conformance suites the values and the comments, before and after, and a second run that changes nothing. See it fail: `codec format` drops the comments.
  2. TOML, line by line. The comments are listed by the same scan before and after and compared, and the values through the reader.
  3. JSON5 and JSON with comments: indentation by depth, one value a line where the document has it so.
  4. YAML: the indentation of block collections only; a block scalar, a flow collection over lines and an anchor stay as they are.
  5. `codec format --keep-comments` with `--write`; without the flag the command is what it was.
  6. The documents; ACCEPT.
* **accept**: on the documents of the conformance suites the values and the comments are the same before and after, and a second run changes nothing.
* **stop if**: YAML cannot be held to that; then it is refused by name and the others stay.
* **docs**: `docs/Tools.md`.
* **notes**: empty.
