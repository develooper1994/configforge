# Q - between SQL and the documents, both ways

The maintainer's, 2026-12-26: *"SQL and the other formats must convert in both
directions."* The scope and how related tables stand in a document are in
[Roadmap](../Roadmap.md), "2.11.0 and 2.12.0: between SQL and the documents".

What holds for every card here:

* **Two ways, and the same thing comes back.** What `convert --to sql` writes, the
  way back (Q-4) reads to the same tree: names, order of lists, types, and null
  apart from absent. The order of a table's keys is not kept by the records of Q-3
  (a table's columns have one order) and is by the nodes of Q-2. What a shape cannot carry back is an error that names its path
  and the shape that can (`nodes` carries every document), never a silent change.
* **From a database that ConfigForge did not write**, the document holds every table,
  row and value it can read, and the script made from that document holds the same
  rows again. Indexes, views, triggers and checks are not data: they are left out,
  and a note on stderr counts them.
* **A document holds no bytes.** The readers refuse a byte string and there is no event
  for one, so no script holds one, and a BLOB of a database is an error that names its
  row and column. `hex(c)` in a statement is the way round.
* **No tool here writes to a database.** A script is text; the user runs it.
* **Names and values are data.** A name is always in double quotes with `"` doubled,
  a text in single quotes with `'` doubled, for both dialects; nothing of the
  document reaches the script in another way.

<a id="q-1"></a>
## Q-1 - A result of `query` in every format that is written

* **id**: Q-1
* **goal**: `configforge query ... --format <name>` writes its rows in every format that has a writer, not only `table`, `json` and `csv`.
* **why**: SQL to a document is the first of the two directions; today it stops at JSON and needs a second program.
* **needs**: nothing
* **size**: medium
* **version**: 2.11.0
* **status**: open
* **decided**:
  * `table`, `json` and `csv` stay byte for byte as they are. Any other name is looked up with `cf_codec_by_name`; one that is unknown or has no writer is a usage error (exit 2) that lists the names that can be written.
  * The rows are given straight to the codec's writer, with no JSON between: the document is a list of tables, one a row, the columns in the statement's order.
  * `--name <key>` puts the list under that key. Formats whose top is a table (TOML, XML, HCL and the like) need it: without it, exit 2 and `query: <format> has no list at its top: give its key with --name`. With a format that has one it is allowed and does the same. A given `--name` with `table` or `csv` is a usage error.
  * A format that holds no list of tables even under a name (INI, `.properties`, `.env`: the table of D-109 says which; `tsv` holds one under `rows` alone, which `query` gives it by itself, `--name` being a usage error as for `csv`) is a usage error that says so. What a writer refuses is passed on with the row: XML has no list of one element or of none, so a result of 0 or 1 rows is refused there (exit 2).
  * Two columns of one name: exit 2 naming it, for these formats only; `AS` is the way round.
  * NULL is the format's null. A format with none (TOML, INI): exit 2, `query: row <n>, column '<c>' is NULL, which <format> cannot hold`. The same shape of message for a BLOB, in every format, and for any value the writer refuses.
  * Nothing is written to stdout before the whole result is held (`struct q_result` holds it already), so a refusal leaves no half document.
  * Rejected: an option that drops NULLs. `COALESCE` or a `WHERE` says it in the statement.
* **files**: `tools/query/main.c` (`enum q_format`, `usage`, `option`, `answer`), new `tools/query/result_doc.c` with its line in `tools/query/CMakeLists.txt`, `tests/query/pilot.cmake`; touched last: `docs/Tools.md`, `CHANGELOG.md`, the generated pages.
* **steps**:
  1. In `tests/query/pilot.cmake`, a two-row result as YAML, TOML with `--name`, XML with `--name` and CBOR, each compared with a kept file of its own, since XML reads back as text and a named list is not the bare one of `--format json`; the refusals above with their exact texts, XML with 0 and with 1 row among them. See it fail.
  2. `result_doc.c`: one function that takes the result, the codec and the name and fills a `cf_sink`.
  3. The option and the usage in `main.c`.
  4. ACCEPT; the documents; the shell completions, if they list the formats.
* **accept**: ACCEPT, with `CF_WITH_SQLITE` on; every written format that `configforge codec formats` lists is in the test, and one added later without a line there fails it.
* **stop if**: a writer cannot be driven without a document read first.
* **docs**: `docs/Tools.md` "configforge query"; `CHANGELOG.md` "Added"; the next free D-number, with its row.
* **notes**: empty.

---

<a id="q-2"></a>
## Q-2 - A document as a script of SQL, by its nodes

* **id**: Q-2
* **goal**: `configforge codec convert <file> --to sql --shape nodes` writes any document that can be read as a script that makes one table of its nodes.
* **why**: the shape that loses nothing comes first; the records of Q-3 refer to it for what they cannot hold.
* **needs**: nothing
* **size**: medium
* **version**: 2.12.0
* **status**: open
* **decided**:
  * `sql` is a target of `convert` and no codec: it is not in the table of formats, and `cf_codec_by_name` does not know it. The library gains nothing. `tools/codec` needs no SQLite for it.
  * `--dialect sqlite` (default) or `postgres`. `--shape records` (default from Q-3 on; until then only `nodes`) or `nodes`. `--table <name>` names the table; without it the file's stem.
  * The script: `BEGIN;`, `CREATE TABLE`, the rows, `COMMIT;`. An `INSERT` carries at most 500 rows. No `DROP` and no `IF NOT EXISTS`: a table that is there already stops the script, and the transaction leaves nothing behind.
  * Columns: `seq` (the order, from 0, the primary key), `path`, `type`, `value`, as `docs/Tools.md` describes them for `query`, `path` written by `q_path_put`'s rules. In `sqlite` `value` has no type and holds the scalar in its own; in `postgres` it is `text`, and `type` says how to read it.
  * Types are `convert`'s, not `query`'s: what a format without types gives as text stays text (INI's `port = 8080` is the text `8080`), so that it comes back as it was.
  * Values: an integer in digits; a real in the shortest digits that read back the same, with `.0` where it would read as an integer; a boolean `1`/`0`. Infinity is `9e999` in `sqlite`. A NaN, a text holding NUL, and a name past 63 bytes in `postgres` are errors with the path.
  * Two tables come with every script and are what the way back reads. `_configforge`: one row a table written, with `version` (`1`), `name`, `shape`, `parent`, `path` in the document and `key` (its key column). `_configforge_columns`, which Q-3 fills: one row a column, with `table`, `column`, `path` in the record, `type` (`int`, `real`, `bool`, `string`), `made` (1 when the document has no such value) and `null` (`null` or `absent`: what a NULL there is). A document whose own table would have one of the two names is an error.
  * `postgres` writes `standard_conforming_strings` on for the transaction, so that `\` in a text is a plain character. SQLite cannot read that line, so a `postgres` script is for PostgreSQL alone.
* **files**: new `tools/codec/sql_out.c` and `sql_out.h`, `tools/codec/convert.c` (the options, the usage), the codec tool's list of sources, new `tests/codec/sql.cmake` with its line in `tests/codec/CMakeLists.txt`, `tools/query/node_view.c` only if its path writer has to be shared; touched last: `docs/Tools.md`, `CHANGELOG.md`, the generated pages.
* **steps**:
  1. `tests/codec/sql.cmake`: a document with every type but bytes, names holding `"`, `'`, `;`, a line break and `--`, and one empty table and list; the script compared with a kept file for each dialect. See it fail.
  2. The writer, straight from the events of the reader where the order allows it, with no second tree.
  3. Where the build has SQLite, the script run in a database in memory by a test program and its rows compared with `query`'s view of the same document.
  4. The hostile names of step 1 as a fuzz target: whatever the document, SQLite reads the script as the statements that were meant and no other.
  5. ACCEPT; the documents.
* **accept**: ACCEPT; the fuzz target runs 10 minutes clean; the speed on `records` and `strings-plain` of 4 MiB is written in the notes.
* **stop if**: the script cannot be made without holding the whole of it in memory for a document of 256 MiB.
* **docs**: `docs/Tools.md` "Converting between formats"; `CHANGELOG.md` "Added"; the next free D-number, with its row.
* **notes**: empty.

---

<a id="q-3"></a>
## Q-3 - A document as related tables

* **id**: Q-3
* **goal**: `configforge codec convert <file> --to sql` writes each list of tables as a table, and what is nested in a record as a child table that refers to it.
* **why**: it is the form in which a person or a program uses the data in a database.
* **needs**: Q-2
* **size**: large
* **version**: 2.12.0
* **status**: open
* **decided**:
  * This is `--shape records`, and the default. Each key at the top that holds a list of tables is a table of that name. A list of tables at the top is named by `--table`, else by the file's stem. Anything else at the top (a scalar, a list of scalars) is an error that names its path and `--shape nodes`.
  * In a record: a scalar is a column; a table is columns named by their path in the record, a list is a child table named by its parent's name and that path, both as `q_path_put` writes a path: the key `a.b` is `"a.b"` with its quotes and the key `b` of `a` is `a.b`, so no two are one name. A child's rows hold `_parent` (the parent's key), and the record's columns, or one column `value` for a list of scalars.
  * Every table written has `_pos`, the place in its list from 0: with a key of the user's own the order would be lost otherwise.
  * What would leave no trace is an error that names its path and `--shape nodes`: an empty table in a record, a list at the top with nothing in it, a record with no value, a list in a list.
  * A record's key: `--key <table>=<column>` names one, and it has to be there, not null and different in every row. Without it a column `_id` from 1 is made, and `_configforge` says that it was. `_id`, `_pos`, `_parent` in the document's own names are an error.
  * `--ref <table>.<column>=<table>.<column>` makes a foreign key of a plain value; one that points at no row is an error with its path. Nothing is guessed from a name such as `customer_id`.
  * Tables are written parents first. References that go round are `DEFERRABLE INITIALLY DEFERRED` in both dialects.
  * Column types come from every value of the column: all integers `BIGINT`, all reals `REAL` (`DOUBLE PRECISION`), booleans `BOOLEAN`, texts `TEXT`; a column of nothing but null is `TEXT`, and `_configforge_columns` says `null` for its type. Any mix is an error, integers and reals too: 1 would come back as 1.0. A negative zero is an error in `sqlite` where the column gives it back without its sign. Types from a contract are not part of this card.
  * Null and absent: a column where some records have no key and others hold null is an error that names `--shape nodes`; else `_configforge_columns` says for the column which of the two NULL is. The same for a list that is empty in one record and absent in another.
  * Two names that differ only in case are an error in `sqlite`, which does not tell them apart.
* **files**: `tools/codec/sql_out.c`, new `tools/codec/sql_records.c`, `tools/codec/convert.c`, the codec tool's list of sources, `tests/codec/sql.cmake`; touched last: `docs/Tools.md`, `CHANGELOG.md`, the generated pages.
* **steps**:
  1. Tests for each row of Roadmap's table of relations: unrelated tables, one to one, one to many two levels deep, many to many with `--ref`, a cycle; then one for each error above. See them fail.
  2. The first pass: the tables, the columns and their types. The second: the rows.
  3. The keys and the references.
  4. ACCEPT; the documents, with the example of an order and its items.
* **accept**: ACCEPT; the scripts run in SQLite with `PRAGMA foreign_keys = ON`, and in PostgreSQL where the job has one.
* **stop if**: a document of the tests gives rows whose meaning changed and no error.
* **docs**: `docs/Tools.md` "Converting between formats"; `CHANGELOG.md` "Added"; the next free D-number, with its row.
* **notes**: empty.

---

<a id="q-4"></a>
## Q-4 - A database, or a script of SQL, as a document

* **id**: Q-4
* **goal**: `configforge query --document --source <what> --format <name>` writes whole tables with their relations as one document, and gives back exactly the document that Q-2 or Q-3 made a script of.
* **why**: the other direction. With Q-1 alone a result is one table, and the relations are lost.
* **needs**: Q-1, Q-3
* **size**: large
* **version**: 2.12.0
* **status**: open
* **decided**:
  * `--document` takes no statement, and `--format` has to be given: a format that is written, `json` too, always by its codec. `table` and `csv` are usage errors, and so is `--name`, since the top is a table. Its `--source` is one of these: `sqlite:<db>`, every table of it; `postgres:<profile>/<schema>`, every table of the schema; `sql:<file>`, a script; or one or more of `query`'s own table entries.
  * A script of `--dialect sqlite` comes back through `sql:` or `sqlite:`, one of `postgres` through `postgres:` after the user has run it.
  * Its limits are its own, since a document of 256 MiB is meant to go both ways and `query`'s 100,000 rows and 16 MiB are not: 10,000,000 rows and 1 GiB of values from a source, 1 GiB of SQLite's heap, 10 minutes. The three flags of `query` lower them.
  * **A script is read by SQLite itself**, in a database in memory: no reader of SQL is written here. An authorizer lets through these action codes: `SQLITE_CREATE_TABLE`, `SQLITE_CREATE_INDEX`, `SQLITE_REINDEX`, `SQLITE_TRANSACTION`, `SQLITE_INSERT`, `SQLITE_SELECT` (an `INSERT` of many rows reports it) and, on `sqlite_master` only, `SQLITE_UPDATE`; `SQLITE_READ` on `sqlite_master` and for an index. Every other is refused with the line, `SQLITE_FUNCTION`, `SQLITE_RECURSIVE`, `SQLITE_ATTACH`, `SQLITE_PRAGMA`, `SQLITE_CREATE_TRIGGER` and `SQLITE_CREATE_VTABLE` among them. `SQLITE_DBCONFIG_DEFENSIVE` is on and `load_extension` off. So it reads SQLite's dialect; a dump of another database that SQLite refuses is exit 2 with SQLite's message and the line, and the way for PostgreSQL is `postgres:`.
  * With a `_configforge` table: its shape is undone, so `nodes` gives the tree and `records` nests the child tables, drops what was made, and tells null from absent. A version it does not know is exit 2, and so is a script where only one of its two tables is there.
  * Without one: the flat form. Each table is a key at the top with a list of its rows in the order of the primary key, else of `rowid`; a foreign key stays the plain value it is.
  * `--nest <child>.<column>` puts the rows of `child` as a list inside the row their foreign key names, and drops that column. A child whose key is null or points at no row, one asked under two parents, and a cycle are errors: no row is lost and none is written twice.
  * A column declared `BOOLEAN` whose values are all 0, 1 or NULL is a boolean. NULL in a format with none is Q-1's error.
  * Everything is read in one read transaction, so that the tables agree with each other.
* **files**: `tools/query/main.c`, `tools/query/source.c`, `tools/query/lite.c`, `tools/query/result_doc.c`, new `tools/query/whole.c` and `tools/query/script.c` with their lines in `tools/query/CMakeLists.txt`, new `tests/query/document.cmake` with its line in `tests/query/CMakeLists.txt`; touched last: `docs/Tools.md`, `docs/Safety.md`, `CHANGELOG.md`, the generated pages.
* **steps**:
  1. The test that decides the card: each document of Q-2's and Q-3's tests to SQL and back, compared by value. See it fail.
  2. `sql:<file>` with its authorizer: first a script of Q-2 with 500 rows in one `INSERT`, then one test for each statement it refuses.
  3. The whole database, flat; then `--nest` with its errors.
  4. The undoing of `_configforge`, both shapes. Its rows are input like any other: one that names a table or a column that is not there is an error.
  5. A fuzz target over a script of any bytes.
  6. ACCEPT; the documents.
* **accept**: ACCEPT; step 1 holds for every readable format of `tests/codec/data` in the shape `nodes`; the fuzz target runs 10 minutes clean.
* **stop if**: the authorizer cannot tell a statement of the allowed kinds from another on the oldest SQLite the build accepts.
* **docs**: `docs/Tools.md` "configforge query"; `docs/Safety.md`, what a script may do; `CHANGELOG.md` "Added"; the next free D-number, with its row.
* **notes**: empty.

---

<a id="q-5"></a>
## Q-5 - Both ways held together, on both databases, and fast

* **id**: Q-5
* **goal**: a gate turns random documents into SQL and back on SQLite and PostgreSQL and finds no difference, and the speed of both ways is measured beside the tools people use now.
* **why**: "both ways" is a promise about every document, and no list of examples shows it.
* **needs**: Q-4
* **size**: medium
* **version**: 2.12.0
* **status**: open
* **decided**:
  * A target of the `diffs` job: a random tree, `--shape nodes` always, `--shape records` where Q-3 takes it, back, compared by value. A refusal is counted and printed by its reason, so that a shape that refuses nearly all is seen.
  * The other way: random tables in SQLite, without BLOBs, to a document in JSON, YAML and CBOR, to a script, to a second database; the rows of the two compared.
  * The `diffs` job's configure line gets `CF_WITH_SQLITE`. PostgreSQL is held by a `ctest` of fixed seeds in the job `query-remote`, which has a server and runs no fuzz target.
  * `COPY ... FROM stdin` in place of `INSERT` for `postgres`, by `--copy`: `psql` reads it and a driver may not, so it is asked for.
  * The rivals, with their newest versions: `sqlite-utils`, `sqlite3`'s own `.import` and `.mode insert`, `pg_dump --inserts` and DuckDB. The numbers go in `docs/Performance.md` with what each one checks and loses. Where one is faster, the reason is found with `scripts/bench/counters.py` before the card closes.
* **files**: new `tests/fuzz/fuzz_sql_both.c` with its line in `tests/fuzz/CMakeLists.txt`, `tools/codec/sql_out.c` (`--copy`), `.github/workflows/ci.yml`, `docs/Performance.md`.
* **steps**:
  1. The target, with a fault put in by hand (a list's `_pos` left out) to see it found; the fault taken out.
  2. The second direction.
  3. `--copy`, with a test on the server.
  4. The measurements; what is slow, mended.
  5. ACCEPT; the documents.
* **accept**: ACCEPT; the target runs 30 minutes clean under the sanitizers.
* **stop if**: a difference is found whose mending changes a decision of Q-2 to Q-4.
* **docs**: `docs/Performance.md`; `CHANGELOG.md` "Added"; `docs/Safety.md`, where the fuzz targets are named.
* **notes**: empty.

---

<a id="q-7"></a>
## Q-7 - CSV and TSV, read and written

* **id**: Q-7
* **goal**: a `.csv` or `.tsv` file is read and written as a document like any other: `convert`, `query`, a source of a configuration, and the SQL of Q-2 to Q-4 work with it.
* **why**: the maintainer's, 2026-12-26: *"support table formats that resemble SQL, such as CSV and TSV"*. They are what most tables are kept in, and the bridge to SQL is not whole without them.
* **needs**: nothing
* **size**: large
* **version**: 2.11.0
* **status**: open
* **decided**:
  * Two codecs, `csv` (`.csv`) and `tsv` (`.tsv`, `.tab`), one reader and one writer with the separator as the only difference: a tab in place of the comma, the same quotes. No escape by `\`: `C:\temp` in a file of Excel's or Python's would become another text without a word.
  * Behind `CF_WITH_CSV`, which holds both, on and off in the profiles where `CF_WITH_INI` is on and off.
  * The document is a table with the one key `rows`, a list of tables, one a record. The top of every document here is a table, and a fixed name makes both ways the same. The writer takes that shape and no other: another key, a second key, a table or a list in a record, are errors that name the path. `convert --rows <key>` gives the name at the tool: from CSV the list is put under it, to CSV the list under it is written.
  * The first record is the header. A name is one key whatever it holds, a dot too. An empty name, one given twice, and one past the key limit are errors with their place.
  * Values are texts, as in INI: `00123` stays `00123`. `CF_CODEC_TYPED` is not set.
  * **Absent and empty are two things**: a field of nothing is a key that is not there, `""` is the empty text. So a list whose records lack keys comes back as it was. Null is an error in the writer, as in TOML.
  * RFC 4180: a quoted field may hold the separator, line ends and `""`; text after a closing quote, a quote inside a field that did not begin with one, a quote never closed, and a record with fewer or more fields than the header are errors with line and column. CRLF and LF end a record, also mixed; a lone CR is an error outside quotes. The last record may lack its line end. A byte order mark at the start is passed over. NUL is an error.
  * A line of nothing is passed over, but where the header has one column it is a record without its value.
  * The writer: columns are the keys in the order they are first met over all records, which needs two passes, so it holds the events of the document until the end and says so in the header. CRLF ends each record (RFC 4180). A field is quoted where it holds the separator, `"`, CR or LF, where it is the empty text, and where it is the first of the first line and begins with a byte order mark. No record at all is an error: the columns are not known.
  * A cell that begins with `=`, `+`, `-` or `@` is written as it is: a file is data, and a changed cell would not come back. `docs/Formats.md` says what a spreadsheet does with one.
  * `query --format csv` stays byte for byte as it is; `--format tsv` is Q-1's, by this codec. In `query --source`, both are formats like the others.
  * Another separator (`;`) and a file without a header are not read, and nothing is guessed.
* **files**: new `lib/serialize/src/csv.c` and `lib/serialize/tests/test_csv.c`, `lib/serialize/src/codec.c`, `codecs_internal.h`, `lib/serialize/include/configforge/cf_codec*.h` (where the others are declared), `lib/serialize/CMakeLists.txt`, every place that names `CF_WITH_INI`, `tools/codec/convert.c` (`--rows`), a fuzz target; touched last: `docs/Formats.md`, `docs/Tools.md`, `CHANGELOG.md`, the generated pages.
* **steps**:
  1. `test_csv.c`: a line for each rule above, the page cut at every byte, and every document written and read again. See it fail.
  2. The reader, whole and by a stream, on the scans of `lib/text`: the run up to the next separator, quote or line end is found by vectors, never byte by byte.
  3. The writer. Then every gate that lists the formats.
  4. A fuzz target: read, write, read gives the same document; a difference with Python's `csv` (strict) is explained or mended.
  5. The speed beside csv-parser, libcsv, rapidcsv and DuckDB's or Polars' reader on one thread: records, long texts, quotes in every field, 1000 columns. What each one checks is written beside its number.
  6. ACCEPT; the documents.
* **accept**: ACCEPT; the fuzz target runs 10 minutes clean; no other reader is more than 1% slower.
* **stop if**: a rule above gives a document that does not come back and no error.
* **docs**: `docs/Formats.md`; `docs/Tools.md`; `CHANGELOG.md` "Added"; the next free D-number, with its row.
* **notes**: empty.

---

<a id="q-6"></a>
## Q-6 - The settings inside an HTML page

* **id**: Q-6
* **goal**: a `.html` or `.htm` file is read as the data it carries: its JSON scripts and its `meta` values.
* **why**: the maintainer's, 2026-12-26. A page's own data is what a program looks for in it, and it stands here because it is the other bridge of 2.11.0.
* **needs**: nothing
* **size**: large
* **version**: 2.11.0
* **status**: open
* **decided**:
  * A codec `html`, read only, for `.html` and `.htm`, behind `CF_WITH_HTML`, on where `CF_WITH_XML` is on, off in the profiles that leave XML out. It needs the JSON reader.
  * `<script type="application/json">`: its content by the JSON reader, under its `id`. One such script in the page, without an `id`, is the top level; a second beside it without an `id` is an error. `application/ld+json` is not read.
  * `<meta name="..." content="...">`: a text under `meta.<name>`, where the name is one key whatever it holds. A `meta` without `name` or `content` is passed over. Character references in `content`: the numeric ones and `amp`, `lt`, `gt`, `quot`, `apos`; another stays as it is written.
  * Two values for one key are an error with the place of the second.
  * Passed over: every other element and all text. Known of HTML's syntax: comments, the doctype, attributes in double quotes, single quotes and none, names without regard to case, and the elements whose content is text (`script`, `style`, `textarea`, `title`), which end only at their own end tag. A script's JSON ends at the first `</script`, as in a browser, also inside a JSON string; a page cut short inside a script, a tag or a comment is an error.
  * UTF-8 only; a `charset` that names another is an error. Nothing is fetched and nothing is run. A page with neither kind of data is an empty document.
  * The place of each value is that of the page, not of the script.
* **files**: new `lib/serialize/src/html.c`, `lib/serialize/CMakeLists.txt`, `cmake/ConfigForgeOptions.cmake`, the table of formats in `lib/serialize/src/codec.c`, new `lib/serialize/tests/test_html.c`, a fuzz target; touched last: `docs/Formats.md`, `CHANGELOG.md`, the generated pages.
* **steps**:
  1. The tests: each rule above, and the hard inputs, kept: `</script>` in a JSON string, `<!--` in a script, an attribute without quotes that holds `>`, upper-case names, a page cut at every byte. See them fail.
  2. The scan from one `<` to the next by the vector scans of `lib/text`; the JSON by the reader there is, with its places moved.
  3. Every gate that lists the formats.
  4. The speed beside lexbor and gumbo asked for the same two things.
  5. ACCEPT; the documents.
* **accept**: ACCEPT; the fuzz target runs 10 minutes clean; no other reader is more than 1% slower.
* **stop if**: the JSON reader cannot start in the middle of a document with right places and without a copy.
* **docs**: `docs/Formats.md`; `CHANGELOG.md` "Added"; the next free D-number, with its row.
* **notes**: empty.
