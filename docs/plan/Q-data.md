# Q - documents as a database

The maintainer, 2026-12-27: every format that is read may be treated as a database, with SQL and
no language of our own. The study is
[data-as-a-database.md](../research/data-as-a-database.md) and, for many files at once,
[parallel-formats.md](../research/parallel-formats.md); this page is the five cards chosen from
them, in the maintainer's order. The cards before them (Q-1 to Q-7) are in [Done.md](Done.md).

<a id="q-8"></a>
## Q-8 - `UPDATE` of a document, its comments kept

* **id**: Q-8
* **goal**: `configforge query "UPDATE t SET c = <literal> [WHERE ...]" --source t=<file>[#<selector>]` shows what would change, and with `--write` changes the file, every other byte as it was.
* **why**: `query` reads every format and changes none; no tool in the study states that SQL changes a commented YAML or TOML file.
* **needs**: nothing
* **size**: large
* **version**: 2.13.0
* **status**: open
* **decided**:
  * Our parser (`tools/query/subset.c`) reads the statement. SQLite only selects the rows, by a `SELECT` made from the same `WHERE`; the authorizer goes on refusing every statement that writes. `cf_docedit_bytes` makes the change.
  * One source, a document; a database table, `source()` and a second source are refused. `SET` takes literals and `NULL`, several columns with commas; no expression, no `FROM`, no `RETURNING`, no `LIMIT`.
  * A row carries the key of its table in the document (`services.1`), made when the row is read. A key that `cf_docedit` cannot name (a name with a dot in it) is exit 2 before anything is changed: never another key.
  * A column whose member is absent in a selected row is refused with that row's path. Adding a member is not in this card.
  * The type is the literal's; a format that has only text gets its text, as `codec set` does. What the format cannot hold is refused.
  * Without `--write`: the lines that differ, in the form of `configforge diff`, and exit 1 when there are any, 0 when none. With `--write`: the file replaced whole or not at all (D-127), exit 0, and the number of rows on stderr. An `UPDATE` without `WHERE` is allowed; the dry run is its guard.
  * Formats: those `codec set` edits. Any other is refused by name. A compressed file is packed again as it was.
  * `INSERT` and `DELETE` stay refused, with a message that names them: they need editors that change a list's length.
* **files**: `tools/query/subset.c`, `query.h`, `main.c`, `node_view.c`, a new `tools/query/update.c`, `tools/query/CMakeLists.txt`; `tests/query/update.cmake`; touched last: `docs/Tools.md`, `docs/AI.md`, `CHANGELOG.md`, the generated pages.
* **steps**:
  1. `tests/query/update.cmake`: a YAML, TOML, JSON5 and INI file with comments, one value and many, the dry run, each refusal above. See it fail.
  2. The statement in the parser; the refusals with line and column.
  3. The key of each row; the `SELECT`; the changes given to `cf_docedit_bytes` in one call.
  4. The dry run, then `--write`.
  5. The documents, and a decision.
* **accept**: ACCEPT; in every fixture only the bytes of the changed values differ, and after `--write` the same statement's dry run is exit 0.
* **stop if**: `cf_docedit` cannot take all the changes in one call.
* **docs**: `docs/Tools.md` (query), a new decision, `CHANGELOG.md` "Added".
* **notes**: empty.

---

<a id="q-9"></a>
## Q-9 - Many files as one table

* **id**: Q-9
* **goal**: `--source name=<pattern>[#<selector>]` is one table over every file that matches, with a column `file`.
* **why**: across hosts and environments the question is which file differs.
* **needs**: nothing
* **size**: medium
* **version**: 2.13.0
* **status**: open
* **decided**:
  * A pattern is a path whose last part holds `*` or `?`; a directory part that holds one is refused. The tool expands it itself, the same on every system, and case counts everywhere. A file whose real name holds the characters is taken first, as it is written.
  * Names are sorted by their bytes. Names that begin with a dot are left out unless the pattern begins with one. No match is exit 2.
  * `file` is the first column, the path as the pattern spells it. A member called `file` is exit 2 naming the file, never hidden.
  * The columns are the union of the files' members, NULL where a file has none; the type rule is the one a list's rows have now.
  * The limits (`--max-input-bytes`, `--max-rows`, `--timeout-ms`) are of the run. One unreadable file is exit 2 naming it: a missing row is never silent.
  * `UPDATE` (Q-8) refuses a pattern.
  * `--emit-sql`'s manifest lists the files.
* **files**: `tools/query/source.c`, `source.h`, `documents.c`, `emit.c`; the directory walk of `lib/platform` as it is; `tests/query/files.cmake`; touched last: `docs/Tools.md`, `CHANGELOG.md`, the generated pages.
* **steps**:
  1. `tests/query/files.cmake`: order, union, NULL, each refusal. See it fail.
  2. The expansion; the column; the budget shared by the files.
  3. The manifest.
  4. The documents.
* **accept**: ACCEPT; the same output on Linux, Windows and macOS for one directory of files.
* **stop if**: the platform layer has no walk that a tool may call and one must be added to the library's interface.
* **docs**: `docs/Tools.md` (query), `CHANGELOG.md` "Added".
* **notes**: empty.

---

<a id="q-10"></a>
## Q-10 - JSON Lines

* **id**: Q-10
* **goal**: `.jsonl` and `.ndjson` are read and written: a list `rows`, one JSON object a line, as CSV's records are.
* **why**: logs and exports are written so, there is no reader for it here, and it is the format that splits best over cores.
* **needs**: nothing
* **size**: medium
* **version**: 2.13.0
* **status**: open
* **decided**:
  * The codec is `jsonl`, extensions `.jsonl;.ndjson`, option `CF_WITH_JSONL` (needs `CF_WITH_JSON`). The document is a table with one key, `rows`, as CSV's (D-312), so `query`, `convert` and `diff` need nothing new.
  * A line is one strict JSON object, by the reader JSON has; an array or a scalar at the top of a line is refused with its line. Line ends are LF or CRLF; the last may be missing. A line of white space alone is refused except at the end of the file; an empty file is an empty list. A byte order mark at the start is taken as JSON takes it.
  * An error has the line and column of the file. The depth and size limits are JSON's, a line each.
  * As a stream, a line at a time, so a file larger than memory is read.
  * Written: each row on one line without spaces, LF. A document that is not a table with only the list `rows` of tables is refused, as CSV refuses it.
  * It is told by its extension or `--as`, never guessed from the bytes: a file of one line is JSON.
* **files**: `lib/serialize/src/jsonl.c` and its writer, `json.c` (an entry for one value at a place), `codec.c`, `CMakeLists.txt`, the profiles, `scripts/generate/amalgamate.py`; tests, `tests/fuzz`; touched last: `docs/Formats.md`, `docs/Build.md`, `CHANGELOG.md`, the generated pages.
* **steps**:
  1. `lib/serialize/tests/test_jsonl.c`: accepted, refused with places, whole and in windows of 1 to 64 bytes. See it fail.
  2. The reader over JSON's; the writer.
  3. A fuzz target: a file read as JSON Lines gives the events of its lines read one by one as JSON.
  4. `query` and `convert` tests; the documents.
* **accept**: ACCEPT; the fuzz target clean for 10 minutes; JSON's own cells of `bench/compare` not more than 1% worse with either compiler.
* **stop if**: JSON's scanner must be copied.
* **docs**: `docs/Formats.md`, a new decision, `CHANGELOG.md` "Added".
* **notes**: empty.

---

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
