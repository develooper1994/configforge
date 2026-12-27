# Q - documents as a database

The maintainer, 2026-12-27: every format that is read may be treated as a database, with SQL and
no language of our own. The study is
[data-as-a-database.md](../research/data-as-a-database.md) and, for many files at once,
[parallel-formats.md](../research/parallel-formats.md); this page is the five cards chosen from
them, in the maintainer's order. The cards before them
(Q-1 to Q-7), Q-8 (`UPDATE`), Q-9 (many files), Q-10 (JSON Lines) and Q-11 (`--jobs`), are in
[Done.md](Done.md).

<a id="q-12"></a>
## Q-12 - `convert --to sql --dialect duckdb`

* **id**: Q-12
* **goal**: a script that DuckDB runs, in both shapes, for every document that the `postgres` dialect takes.
* **why**: DuckDB is where people analyse data, and no library is needed to serve it: none of the scripts written now loads there unchanged (the study).
* **needs**: nothing
* **size**: medium
* **version**: 2.13.0
* **status**: open
* **decided**:
  * `SQ_DUCKDB` beside the two dialects: PostgreSQL's types and its script without the `SET LOCAL` lines, one transaction. `--copy` is refused, since it is psql's.
  * A table that is there already stops the script and leaves the database as it was, as in the other dialects.
  * DuckDB is not linked and not a source of `query`. The way back is its own `COPY ... TO` in JSON or CSV, which `convert` reads; docs/Tools.md says so.
  * The test runs DuckDB when it finds the program or the Python package, and says that it was skipped when not. CI installs it for the job that has PostgreSQL.
* **files**: `tools/codec/sql_out.c`, `sql_out.h`, `convert.c`; `tests/codec/duckdb.cmake`; `.github/workflows/ci.yml`; touched last: `docs/Tools.md`, `CHANGELOG.md`, the generated pages.
* **steps**:
  1. The test: both shapes of D-315's documents loaded and compared, reals, integers past 64 bits, `-0.0`, carriage returns, a NUL, a table that is there. See it fail.
  2. The dialect.
  3. CI; the documents.
* **accept**: ACCEPT; every value read back from DuckDB is the document's.
* **stop if**: a value that D-315 holds cannot be held without loss; then it is refused by name, and the card says which.
* **docs**: `docs/Tools.md` (convert), D-315, `CHANGELOG.md` "Added".
* **notes**: empty.
