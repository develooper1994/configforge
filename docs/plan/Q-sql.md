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

<a id="q-5"></a>
## Q-5 - Both ways held together, on both databases, and fast

* **id**: Q-5
* **goal**: a gate turns random documents into SQL and back on SQLite and PostgreSQL and finds no difference, and the speed of both ways is measured beside the tools people use now.
* **why**: "both ways" is a promise about every document, and no list of examples shows it.
* **needs**: nothing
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
