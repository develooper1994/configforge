# Q - documents as a database

The maintainer, 2026-12-27: every format that is read may be treated as a database, with SQL and
no language of our own. The study is
[data-as-a-database.md](../research/data-as-a-database.md) and, for many files at once,
[parallel-formats.md](../research/parallel-formats.md); this page is the five cards chosen from
them, in the maintainer's order. The cards before them
(Q-1 to Q-7), Q-8 (`UPDATE`), Q-9 (many files) and Q-10 (JSON Lines), are in
[Done.md](Done.md).

<a id="q-11"></a>
## Q-11 - `--jobs` where a command checks many files

* **id**: Q-11
* **goal**: `configforge codec check` and `configforge gen check` read their files on `--jobs <n>` threads, with the output and the exit code of one.
* **why**: the maintainer, 2026-12-27: many cores help where the borders are certain, and many files are that. It is the first step of P-21-m's order.
* **needs**: nothing
* **size**: medium
* **version**: 2.13.0
* **status**: open
* **decided**:
  * Measured first: `xargs -P 4` beside one process, over 1,000 files of 1 to 100 KiB and over 40 of 10 MiB, on a machine with 4 cores. Below twice the speed for both, the card is closed with its numbers and nothing is built.
  * The threads are the tools' (one file under `tools/`, POSIX threads and Win32, and one without). The library starts none (P-21-m).
  * A job is a file. Each writes into its own buffer; the main thread prints the buffers in the order of the arguments. The largest exit code is the run's, as now.
  * `--jobs` is 1 without the option; `--jobs 0` is the number of processors, at most 64. A build without threads takes 1 and refuses more by name.
  * Everything a job uses is its own: arena, error, buffers. A `static` on the way (`static cf_error err` in the tools) is moved before a thread is started, in a commit of its own.
* **files**: `tools/jobs.c`, `tools/jobs.h`, `tools/codec/detect.c`, `tools/gen/contract.c`, the two `CMakeLists.txt`; tests; touched last: `docs/Tools.md`, `CHANGELOG.md`, the generated pages.
* **steps**:
  1. The measurement; its table in the notes.
  2. A test: the same list with 1, 2 and 8 jobs, with files that fail among them, byte for byte. See it fail.
  3. The statics; the threads; the option.
  4. The tests under ThreadSanitizer; the documents.
* **accept**: ACCEPT; ThreadSanitizer clean; twice the speed on 4 cores for one of the two lists.
* **stop if**: the measurement says no, or a global of the library is met.
* **docs**: `docs/Tools.md` (codec check, gen check), `CHANGELOG.md` "Added"; P-21-m's notes get the table.
* **notes**: empty.

---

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
