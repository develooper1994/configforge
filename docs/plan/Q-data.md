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

All of them are open for 2.16.0 (the maintainer, 2026-12-31: "add them all to the next version").

<a id="q-14-m"></a>
## Q-14-m - A query becomes C code that uses the library

* **id**: Q-14-m
* **goal**: `configforge query "<statement>" --emit-c <name>` writes a C file with one function that does what the statement does, by calls of this library, so that a program has the query built in, without SQLite and without SQL at run time.
* **why**: the maintainer's, 2026-12-28: *"a very far idea, only parked for now: to produce C code that uses the library from the SQL-like language"*.
* **needs**: nothing
* **size**: large
* **version**: 2.16.0
* **status**: open
* **decided**:
  * No language of our own beyond that small subset (the maintainer, 2026-12-28: a language like SQL would become very complicated). A statement outside it is refused, and `query` runs it as today.
  * SQLite helps where the program is made and is not put into it: it says whether the statement is right, and the tests hold the generated code to its rows. Put into the program it would want the statement as a text, which is what this is to be without, and about 1 MB. Its own program of a statement (`EXPLAIN`) is no promised interface, so the subset is read here.
  * What it is for, beside speed: no SQL is read when the program runs, so none can be injected, and its text is not in the program. The names of the keys stay in it, for the document is searched by them; it makes reading the program harder and is no protection of a secret.
  * A small first step if it opens: one source, `SELECT` of columns, `WHERE` with comparisons, `AND` and `OR`, `LIMIT`. A join, a group and an order want tables in memory, which is an engine; they are refused by name.
  * `configforge gen` already writes C from a contract. The code goes through its writer and its rules for names, and is no second generator.
* **files**: `tools/query/subset.c` for the statement as it is read today; `tools/query/emit_c.c`, new; `tests/query/emit_c.cmake`, new; the documents.
* **steps**:
  1. Three programs by hand for one document and `SELECT name, port FROM s WHERE port > 8000`: over SQLite as `query` does it, over the document tree, and over the events of the reader. Their time and size in the notes; the card stops here when nothing is gained.
  2. The test: a statement, its C compiled and run, and its rows beside those of `query`. See it fail.
  3. The writer for one source, columns, comparisons, `AND`, `OR` and `LIMIT`, by the names and the escaping of `configforge gen`; everything else refused by name.
  4. Random statements of the subset on random documents: the rows are those of `query`.
  5. The documents; ACCEPT.
* **accept**: the generated function gives the rows of `query` on random documents, and is ahead of it in time by enough to be worth keeping.
* **stop if**: the three programs written by hand show no gain that matters.
* **docs**: `docs/Tools.md`.
* **notes**: empty.

<a id="q-17-m"></a>
## Q-17-m - `configforge jq`: a jq program over any format, with no JSON between

* **id**: Q-17-m
* **goal**: `configforge jq '.services[].name |= ascii_upcase' app.yaml --to yaml` runs a program of jq over a document of any format that is read and writes any that is written.
* **why**: the maintainer's, 2026-12-28: with readers of every format here, nobody should have to go through JSON to use jq; and what exists is to be used, not written again.
* **needs**: nothing
* **size**: medium
* **version**: 2.16.0
* **status**: open
* **decided**:
  * The engine is jq's own library, `libjq` (MIT), enabled in tool builds with `-DCF_WITH_JQ=ON`. The option defaults to `OFF`. An off build does not look for or link libjq, even when it is installed, and the command reports that jq support is disabled and exits 2.
  * When enabled, CMake requires the libjq headers and library, including `jv_number_with_literal` from jq 1.7. A missing or incompatible libjq fails configuration with a message naming the option and dependency. Only the jq tool links libjq.
  * Treat libjq as a [tool dependency](../research/sdk-tool-boundary.md). `CF_BUILD_TOOLS=OFF` never discovers it. The `configforge-jq` executable owns the dependency. The SDK feature header, CMake exports, pkg-config files, amalgamation and bindings stay independent. An enabled distribution records libjq under the tool in its dependency manifest or SBOM.
  * The readers' events make the values of `libjq` (`jv_object_set`, `jv_array_append`) with no text of JSON, and its results go to the writers. An integer past 53 bits is given with its digits (`jv_number_with_literal`, jq 1.7).
  * A plain scalar of YAML is typed as the library types such text (D-24), as `query` does, so that a port stays a number.
  * The document is written again, so its comments are lost, which the command says; `UPDATE` (D-320, D-328) keeps them.
* **files**: `tools/jq/` for the command and libjq adapter, `tests/jq/` for CLI coverage. Register the tool and tests in `tools/CMakeLists.txt` and `tests/CMakeLists.txt`. Add the build option in `CMakeLists.txt`.
* **steps**:
  1. Add CLI tests for the disabled build, format-preserving YAML and TOML, typed scalars, large integer literals, and jq compile and runtime errors. Run `ctest --test-dir build -R '^jq[.]' --output-on-failure` and see the missing command fail.
  2. Verify that the proposed jq execution path can enforce time and memory limits, including for a filter that keeps computing and one that keeps allocating. Stop here if the limits cannot be enforced.
  3. Wire the opt-in tool and dependency check into CMake. Configure with `-DCF_WITH_JQ=OFF` and `-DCF_WITH_JQ=ON` and check dependency handling in both builds.
  4. Connect reader events to libjq values and jq results to the serializers. Run the CLI tests in both builds and compare generated inputs with the reference pipeline.
  5. Run the installed SDK consumer and the staged jq checks in ACCEPT. Document the option, limits and comment loss in the tool guide and the tool dependency in `docs/Dependencies.md`.
* **accept**: check an off build on a machine with libjq installed and one without it. Check that an on build fails configuration without a compatible libjq and runs with one. Install the SDK from both configurations, verify unchanged SDK dependency metadata and run the installed consumer with no libjq. Check dependencies and notices for the installed jq tool separately. Compare against `convert --to json | jq` on random documents.
* **stop if**: `libjq` cannot be held to a limit of time and memory.
* **docs**: `docs/Tools.md`.
* **notes**: empty.

<a id="q-18-m"></a>
## Q-18-m - `configforge codec repair`: a broken document, with what was changed

* **id**: Q-18-m
* **goal**: `configforge codec repair broken.json` shows the document mended and one line for each change with its place, and writes it only with `--write`.
* **why**: the maintainer's, 2026-12-28. A file typed by hand, cut off in a copy, or printed by Python is refused today with the first fault and no help to mend it.
* **needs**: nothing
* **size**: medium
* **version**: 2.16.0
* **status**: open
* **decided**:
  * What works already is no part of it: `convert broken.json --as json5 --to json` mends a trailing comma, a comment, single quotes and a key with no quotes (tried 2026-12-28).
  * JSON first, and only faults with one meaning: a comma missing between two lines, `True`, `False` and `None`, curly quotes, a fence of Markdown around the document. Then, for YAML, a tab that indents.
  * A document that was cut off is closed only with `--truncated`: what is missing is not known, and a list that lost its end reads as a whole one.
  * A fault with two meanings is refused with its place. A setting that was guessed is worse than a file that is refused.
  * Only in the tool. No reader of the library mends anything: a configuration is never loaded from a guess.
  * Never in silence: each change is a line, and the result is read again by the strict reader before it is shown.
* **files**: `tools/codec/repair.c`, new; its line in `tools/codec/codec.c`, `tools/codec/codec.h` and `tools/codec/CMakeLists.txt`; `tests/codec/repair.cmake`, new, over the documents of `tests/codec/repair_cases`; the documents.
* **steps**:
  1. The test over the collection, each document to the one meant or refused, and see it fail: there is no such command.
  2. JSON: one pass over the bytes that knows strings and comments, copies what is right and mends the faults decided above, with a line and a column for each.
  3. The result through the strict reader; one that does not read is refused with the place of the fault that is left, and nothing is shown.
  4. YAML: a tab in the indentation becomes spaces to the next stop of the lines around it, and is refused where two readings are possible.
  5. `--truncated`, `--write` and `--out`, as the editing commands have them; exit 0 for a valid document, 1 for one that would change without `--write`, 2 for a refusal.
  6. Random valid documents broken by one known fault each: the values come back, or it is refused. Random bytes under the sanitizers.
  7. The documents; ACCEPT.
* **accept**: every document of the collection becomes the one meant or is refused; a valid document is given back byte for byte.
* **stop if**: a repair gives a valid document of another meaning for a document of the collection.
* **docs**: `docs/Tools.md`, `docs/Scenarios.md`.
* **notes**: empty.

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
