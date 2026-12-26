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

<a id="q-4"></a>
## Q-4 - A database, or a script of SQL, as a document

* **id**: Q-4
* **goal**: `configforge query --document --source <what> --format <name>` writes whole tables with their relations as one document, and gives back exactly the document that Q-2 or Q-3 made a script of.
* **why**: the other direction. With Q-1 alone a result is one table, and the relations are lost.
* **needs**: nothing
* **size**: large
* **version**: 2.11.0
* **status**: open
* **decided**:
  * `--document` takes no statement, and `--format` has to be given: a format that is written, `json` too, always by its codec. `table` and `csv` are usage errors, and so is `--name`, since the top is a table. Its `--source` is one of these: `sqlite:<db>`, every table of it; `postgres:<profile>/<schema>`, every table of the schema; `sql:<file>`, a script; or one or more of `query`'s own table entries.
  * A script of `--dialect sqlite` comes back through `sql:` or `sqlite:`, one of `postgres` through `postgres:` after the user has run it.
  * Its limits are its own, since a document of 256 MiB is meant to go both ways and `query`'s 100,000 rows and 16 MiB are not: 10,000,000 rows and 1 GiB of values from a source, 1 GiB of SQLite's heap, 10 minutes. The three flags of `query` lower them.
  * **A script is read by SQLite itself**, in a database in memory: no reader of SQL is written here. An authorizer lets through these action codes: `SQLITE_CREATE_TABLE`, `SQLITE_CREATE_INDEX`, `SQLITE_REINDEX`, `SQLITE_TRANSACTION`, `SQLITE_INSERT`, `SQLITE_SELECT` (an `INSERT` of many rows reports it) and, on `sqlite_master` only, `SQLITE_UPDATE`; `SQLITE_READ` on `sqlite_master` and for an index. Every other is refused with the line, `SQLITE_FUNCTION` (but for `replace` and `char`, which a script of Q-2 writes a carriage return with), `SQLITE_RECURSIVE`, `SQLITE_ATTACH`, `SQLITE_PRAGMA`, `SQLITE_CREATE_TRIGGER` and `SQLITE_CREATE_VTABLE` among them. `SQLITE_DBCONFIG_DEFENSIVE` is on and `load_extension` off. So it reads SQLite's dialect; a dump of another database that SQLite refuses is exit 2 with SQLite's message and the line, and the way for PostgreSQL is `postgres:`.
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
* **version**: 2.11.0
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
