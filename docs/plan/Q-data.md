# Q - documents as a database

The maintainer, 2026-12-27: every format that is read may be treated as a database, with SQL and
no language of our own. The study is
[data-as-a-database.md](../research/data-as-a-database.md) and, for many files at once,
[parallel-formats.md](../research/parallel-formats.md); the five cards chosen
from them are built, and this page is what came after. The cards before it
(Q-1 to Q-7), Q-8 (`UPDATE`), Q-9 (many files), Q-10 (JSON Lines), Q-11 (`--jobs`) and
Q-12 (a script for DuckDB), Q-13 (`UPDATE` of a table), Q-15 (texts) and
Q-16 (texts in `UPDATE`) are in
[Done.md](Done.md).

No card is open here; two are parked.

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
  * No language of our own beyond that small subset (the maintainer, 2026-12-28: a language like SQL would become very complicated). A statement outside it is refused, and `query` runs it as today.
  * SQLite helps where the program is made and is not put into it: it says whether the statement is right, and the tests hold the generated code to its rows. Put into the program it would want the statement as a text, which is what this is to be without, and about 1 MB. Its own program of a statement (`EXPLAIN`) is no promised interface, so the subset is read here.
  * What it is for, beside speed: no SQL is read when the program runs, so none can be injected, and its text is not in the program. The names of the keys stay in it, for the document is searched by them; it makes reading the program harder and is no protection of a secret.
  * A small first step if it opens: one source, `SELECT` of columns, `WHERE` with comparisons, `AND` and `OR`, `LIMIT`. A join, a group and an order want tables in memory, which is an engine; they are refused by name.
  * `configforge gen` already writes C from a contract. The code goes through its writer and its rules for names, and is no second generator.
* **files**: to be written when the card opens.
* **steps**: to be written when the card opens.
* **accept**: the generated function gives the rows of `query` on random documents, and is ahead of it in time by enough to be worth keeping.
* **stop if**: the three programs written by hand show no gain that matters.
* **docs**: `docs/Tools.md`.
* **notes**: empty.

<a id="q-17-m"></a>
## Q-17-m - `configforge jq`: a jq program over any format, with no JSON between (parked)

* **id**: Q-17-m
* **goal**: `configforge jq '.services[].name |= ascii_upcase' app.yaml --to yaml` runs a program of jq over a document of any format that is read and writes any that is written.
* **why**: the maintainer's, 2026-12-28: with readers of every format here, nobody should have to go through JSON to use jq; and what exists is to be used, not written again.
* **needs**: nothing
* **size**: medium
* **version**: 2.15.0
* **status**: parked: when asked
* **Resume plan** (preparation only until the maintainer opens the card):
  * **Start when.** The maintainer says so: it was put after Q-16 because it is the larger work.
  * **Prepare in the repository.** Nothing.
  * **Record to close.** The command and its tests.
* **decided**:
  * The language and its engine are jq's own library, `libjq` (MIT), found by CMake as SQLite is and never a dependency of the libraries. Without it the command says so and exits 2.
  * The readers' events make the values of `libjq` (`jv_object_set`, `jv_array_append`) with no text of JSON, and its results go to the writers. An integer past 53 bits is given with its digits (`jv_number_with_literal`, jq 1.7).
  * A plain scalar of YAML is typed as the library types such text (D-24), as `query` does, so that a port stays a number.
  * The document is written again, so its comments are lost, which the command says; `UPDATE` (D-320, D-328) keeps them.
* **files**: to be written when the card opens.
* **steps**: to be written when the card opens.
* **accept**: to be written when the card opens: the same answers as `convert --to json | jq` on random documents.
* **stop if**: `libjq` cannot be held to a limit of time and memory.
* **docs**: `docs/Tools.md`.
* **notes**: empty.
