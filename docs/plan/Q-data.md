# Q - documents as a database

The maintainer, 2026-12-27: every format that is read may be treated as a database, with SQL and
no language of our own. The study is
[data-as-a-database.md](../research/data-as-a-database.md) and, for many files at once,
[parallel-formats.md](../research/parallel-formats.md); the five cards chosen
from them are built, and this page is what came after. The cards before it
(Q-1 to Q-7), Q-8 (`UPDATE`), Q-9 (many files), Q-10 (JSON Lines), Q-11 (`--jobs`) and
Q-12 (a script for DuckDB), are in
[Done.md](Done.md).

<a id="q-13"></a>
## Q-13 - `UPDATE` of a table in SQLite and PostgreSQL

* **id**: Q-13
* **goal**: `configforge query "UPDATE t SET port = 8081 WHERE name = 'web'" --source t=sqlite:app.db/t` changes the rows of a database's table, by the statement that changes a document today.
* **why**: the maintainer, 2026-12-27: the language that is like SQL has to reach a database of SQL too. It reads them already; this is the other half, and amends D-246, which let `query` only read.
* **needs**: nothing
* **size**: large
* **version**: 2.14.0
* **status**: open
* **decided**:
  * The grammar, the literals and the types are D-320's, and so is the order of things: without `--write` the changes are printed and exit 1 says that there are some; with it all of them are made or none. No `INSERT`, no `DELETE`, one table a statement.
  * A table and not a view, with one `--source`. `sqlite:<file>/<table>` and `postgres:<profile>/<schema>.<table>`.
  * The rows are found as `SELECT` finds them, by our own comparison of text and numbers, and a filter goes to the server only where it does today. Each row is then changed by its key: the primary key, or SQLite's `rowid` where the table has one. A table of PostgreSQL without a primary key is refused by name.
  * One transaction from the first read to the last change. A change carries the values the row had (`WHERE key = $1 AND port IS NOT DISTINCT FROM $2`) and has to reach one row exactly; none or two undoes everything, exit 2, naming the row. Every value is a bound parameter.
  * A profile of PostgreSQL has to say `write = yes`; without it `--write` is refused before anything is asked of the server. The connection stays read-only in every other run. A SQLite file is opened for writing with `--write` alone.
  * What the database refuses (a constraint, a trigger, a lock past the run's time) is its message, exit 2, and nothing is changed. Triggers run, as for any client; the output says how many the table has.
  * A value is refused before the transaction when the column's declared type cannot hold it (`text` for a `bigint`, a real for an integer, a boolean for text): the staged type of the column decides, as it does for a document's.
* **files**: `tools/query/update.c`, `update.h`, `lite.c`, `pg.c`, `provider.h`, `main.c`; `tests/query/update_db.cmake`, `tests/query/remote.cmake`, `tests/query/data/remote.sql`; touched last: `docs/Tools.md`, `CHANGELOG.md`, D-246's text, a decision of its own, the generated pages.
* **steps**:
  1. The test, over SQLite: shown and not written; written; a key of two columns; a `WITHOUT ROWID` table; a view; a constraint in the last row undoes the first; a file another program has locked; NULL; a table without rows that match. See it fail.
  2. A provider's `change`, and SQLite's.
  3. PostgreSQL's, with the profile's `write`; the same cases in `query.remote`, and a row that another session changes in between.
  4. Random statements against the same made with SQLite's own `UPDATE`, whole tables compared; the documents.
* **accept**: ACCEPT; no run without `--write` changes a byte of a database file; every refused run leaves the table as it was, asked of the database by its own program.
* **stop if**: a value that is written does not read back as the same value and type.
* **docs**: `docs/Tools.md` (`query`), D-246, `CHANGELOG.md` "Added".
* **notes**: empty.
