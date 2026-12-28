# Q - documents as a database

The maintainer, 2026-12-27: every format that is read may be treated as a database, with SQL and
no language of our own. The study is
[data-as-a-database.md](../research/data-as-a-database.md) and, for many files at once,
[parallel-formats.md](../research/parallel-formats.md); the five cards chosen
from them are built, and this page is what came after. The cards before it
(Q-1 to Q-7), Q-8 (`UPDATE`), Q-9 (many files), Q-10 (JSON Lines), Q-11 (`--jobs`) and
Q-12 (a script for DuckDB), are in
[Done.md](Done.md).

No card is open here; one is parked.

<a id="q-14-m"></a>
## Q-14-m - A query becomes C code that uses the library (parked)

* **id**: Q-14-m
* **goal**: `configforge query "<statement>" --emit-c <name>` writes a C file with one function that does what the statement does, by calls of this library, so that a program has the query built in, without SQLite and without SQL at run time.
* **why**: the maintainer's, 2026-12-28: *"a very far idea, only parked for now: to produce C code that uses the library from the SQL-like language"*.
* **needs**: nothing
* **size**: large
* **version**: 2.15.0
* **status**: parked: when asked
* **Resume plan** (preparation only until the maintainer opens the card):
  * **Start when.** A program has a fixed query that it runs often, or on a device where SQLite has no room.
  * **Prepare in the repository.** Three programs written by hand for one document, `SELECT name, port FROM s WHERE port > 8000`: over SQLite as `query` does it, over the document tree, and over the reader's events with no tree. Their time and their size say whether the generated one is worth a compiler.
  * **Record to close.** The table of the three, and the statements that somebody asked for.
* **decided**:
  * Nothing yet: what stands here is where a design would start. `query` has no parser of SQL of its own, SQLite is it (D-246), so the first question is what reads the statement: a small grammar here, or SQLite's program of the statement (`EXPLAIN`), which is no promised interface.
  * A small first step if it opens: one source, `SELECT` of columns, `WHERE` with comparisons, `AND` and `OR`, `LIMIT`. A join, a group and an order want tables in memory, which is an engine; they are refused by name.
  * `configforge gen` already writes C from a contract. The code goes through its writer and its rules for names, and is no second generator.
* **files**: to be written when the card opens.
* **steps**: to be written when the card opens.
* **accept**: the generated function gives the rows of `query` on random documents, and is ahead of it in time by enough to be worth keeping.
* **stop if**: the three programs written by hand show no gain that matters.
* **docs**: `docs/Tools.md`.
* **notes**: empty.
