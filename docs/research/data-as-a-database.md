# Research: every format as a database

2026-12-27, at commit `46cb4201`. A proposal, not a decision. The idea, the
maintainer's: an SQL-like language that treats every data format the library
reads as a database. A first half exists: [`configforge query`](../Tools.md#configforge-query)
(D-246, D-314 to D-318). Everything said of it below was run with a `full`
build on Linux.

## What it does today

One read-only statement of a [portable subset](../Tools.md#the-portable-subset)
over documents, SQLite tables and PostgreSQL tables; the rows go out as a
table, CSV, or any written format that holds a list of tables. A document is
the table `(path, type, value, present)` of its nodes; `#selector` makes a list
of tables into a table with one column a member.

### Which formats SQL can read

Each with a small file holding the same two or three values:

| Format | Read by `query` | What to know |
| --- | --- | --- |
| JSON, JSON5, TOML, YAML, CBOR, MessagePack, BSON, UBJSON, Smile, HCL, HOCON, KDL, plist, binary plist, bencode, Avro | yes | the same paths and types for the same content |
| INI | yes | sections are tables; a number comes out as `int` |
| `.properties` | yes | `server.port` is one quoted key, `"server.port"`, so it does not join with the `server.port` of another format |
| CSV, TSV | yes | the file is the list `rows`, one member a line |
| XML | yes | the root element's name is not in the path |
| Ion | binary only | a text Ion file is refused |
| HTML | only its data | `<meta>` values and JSON scripts; a page without them is an empty table |
| YAML with a second document | no | `a second document: one file is one configuration` |
| JSON Lines | no | there is no reader |
| `.env` | no | `no reader in this build reads 'a.env'` |
| Protobuf, Thrift, FlatBuffers, Cap'n Proto | no | they need a schema, and `query` takes none; `convert` does |
| TLV | no | the library only |
| a compressed file, standard input | no | `x.json.gz` and `-` are refused |
| a glob | no | `*.json` is a file name that is not there |

### Joins and output

Two formats join as two tables do, documents with each other and with a
database:

```sh
configforge query "SELECT s.name, s.port, r.port AS reg
    FROM s LEFT JOIN reg AS r ON r.name = s.name ORDER BY s.name" \
  --source 's=s.json#services,reg=sqlite:inv.db/reg'
```

```text
name  port  reg
api   443   444
web   80    NULL
```

`--format toml --name services` writes the rows of one source as
`services = [{ name = "api", port = 443 }, ...]`, so a flat transform between
formats works today. `query --document` goes the other way, from a whole
database or SQL script to a nested document (`--nest`).

### What cannot be done

`UPDATE`, `INSERT`, `DELETE` and `CREATE` are refused (`the statement only
reads`). The subset has no subquery, `WITH`, `UNION`, `DISTINCT`, window,
arithmetic, `||`, `CASE`, `CAST`, or function beyond the five aggregates.
`source()` reads only inside the current directory. Sources are read whole, to
16 MiB and 100,000 rows each.

## What is missing for the idea

### Writing

The parts that write without losing comments exist, under another name:
`configforge codec get|set|unset` and the library's `cf_docedit`
([Editing a document](../Tools.md#editing-a-document)). There is no
`configforge set` or `configforge edit`.

| | Today |
| --- | --- |
| Change a value that is there, comments and layout kept | yes: JSON, JSON5, TOML, YAML (built-in parser), INI, `.properties`, CBOR, MessagePack; TLV from C |
| Add a key to a table | yes (tried in TOML) |
| Remove a key | yes; a table is refused, its members are removed |
| Add or remove an element of a list | no: `an array's length is changed by writing the array` |
| Edit XML, CSV, TSV, HCL and the other formats | no: `it has no editor` |
| Change many values as one | `cf_docedit` commits them together, and reads the result back before it writes |
| `configforge patch`, `convert`, `redact`, `select` | rewrite the file; comments are lost, and a note says so |

So `UPDATE` is a small step, and `INSERT` and `DELETE` of rows are not: a row
is an element of a list, and no editor changes a list's length.

**A fault to fix first.** `query` writes a path as `services[1].port`; `codec
set` takes `services.1.port`. Given the first spelling, `set` does not refuse:
it adds a new top-level key.

```text
$ configforge codec set e.yaml 'services[1].port' 82 && tail -n 2 e.yaml
"services[1]":
  port: 82
```

### The rest

* **Nested writing and `CREATE`.** A statement makes one flat list. A new
  document with nesting has no spelling except `--document --nest` from a
  database. `CREATE` is not needed for a file: `--format` and a redirect make
  one.
* **Many files as one table.** `--source 'hosts=conf/*.yaml#server'`, with a
  column `file`, is the most useful addition after writing: it is the question
  "which of these differs". Today each file is its own source with its own
  name.
* **Streams.** JSON Lines and multi-document YAML need a reader first;
  [parallel-formats.md](parallel-formats.md) puts JSON Lines at the head for
  another reason too. Standard input needs `--source name=-` and `--as`.
* **A REPL.** `sqlite3` and `duckdb` have one. Here a source is read once a
  run, so a REPL saves only that reading. Later, if ever.

## Others

"README" is what the project's own README on GitHub says, read on 2026-12-27;
"memory" is the author's recollection and was not checked.

| Tool | Licence | Query language | Changes a file | Source |
| --- | --- | --- | --- | --- |
| DuckDB | MIT | full SQL; CSV, Parquet, JSON; attaches SQLite, PostgreSQL, MySQL | writes new files (`COPY`), does not edit a document | README; the last part memory |
| dasel | MIT | its own selectors; JSON, YAML, TOML, XML, CSV, HCL, INI, KDL | yes, "modify in place"; its README says nothing of comments | README |
| yq | MIT | jq-like; YAML, JSON, TOML, XML and more | yes, keeping comments, "though there are issues with whitespace" | README |
| jq | MIT | its own; JSON only | no | README; the last part memory |
| Miller (`mlr`) | BSD 2-clause | its own verbs; CSV, TSV, JSON, JSON Lines | rewrites in place with `-I` | README; `-I` memory |
| dsq | Apache 2.0 | SQLite's SQL over many formats, with joins | no | README; "not under active development" |
| octosql | MPL 2.0 | SQL with joins across files and databases; streaming | no | README |
| trdsql | MIT | the database's SQL (SQLite, MySQL, PostgreSQL); CSV, LTSV, JSON, YAML, TBLN | `UPDATE` changes the loaded table, which a `SELECT` then prints | README |
| textql | MIT | SQLite's SQL over delimited text | no | licence file; memory |
| q | GPL 3 | SQLite's SQL over delimited text and SQLite files | no | README |

The query half is crowded, and DuckDB is better at analysis than anything
built on SQLite for it. What no tool of this list states for itself: SQL that
**changes** a YAML, TOML or INI file and leaves its comments, checked against
a contract. That is where ConfigForge already has the parts (`cf_docedit`,
`cf_edit`, `doctor check`).

## The language

| Choice | For | Against |
| --- | --- | --- |
| A language of our own | paths and nesting read naturally | one more language to learn, document and fuzz; assistants do not know it; D-246 rejected it once |
| SQL as it is | known by people and assistants; the parser and the tests exist | rows are flat; a nested path needs a selector or the node view |
| SQL with extensions | the same, with a few spellings for what files need | each extension needs a lowering or is not portable |

**Recommendation: SQL as it is in the grammar, extensions only in the names of
sources.** The statement stays the portable subset plus `UPDATE`, then `INSERT`
and `DELETE`. What is particular to files goes into `--source`, which SQL never
sees:

```sh
# today
configforge query "SELECT name, port FROM s ORDER BY name" \
  --source 's=app.yaml#services'
# proposed: a change, shown as a diff unless --write is given
configforge query "UPDATE s SET port = 8443 WHERE name = 'api'" \
  --source 's=app.yaml#services' --write
# proposed: many files as one table
configforge query "SELECT file, value FROM h WHERE path = 'port' AND value <> 443" \
  --source 'h=conf/*.yaml'
```

Writing must not be SQLite's: SQLite runs the `SELECT` that finds the rows,
each row knows the path it came from, and `cf_docedit` makes the changes and
checks the result. Then what is refused stays refused by one rule (a list
element added, a value the format cannot hold), and nothing is half written.
Smallest first step: card 2 below.

## Databases

What the library takes: nothing. A tool may link one behind an option that is
off, as `query` does with SQLite and libpq. Installed sizes are Ubuntu 24.04's
packages; licences of DuckDB, LevelDB, RocksDB and LMDB are their repositories'
licence files.

| Engine | Licence | Size | C interface | Needs a dependency? | For configuration | Verdict |
| --- | --- | --- | --- | --- | --- | --- |
| SQLite (have) | public domain | 1.7 MiB | yes | to read: yes | settings stores, the coordinator | have |
| PostgreSQL (have) | PostgreSQL licence | libpq 0.4 MiB, plus its own | yes | to read: yes | inventories | have |
| DuckDB, the SQL | MIT | none | - | **no** | analysis of exported configuration | **yes**: a dialect of `convert --to sql` |
| DuckDB, its files | MIT | the Python wheel's library is 66 MiB (2.0.1) | `duckdb.h` | yes | little: DuckDB reads SQLite and the formats itself | no |
| LevelDB | BSD 3-clause | 0.3 MiB and snappy; C++ inside | `leveldb/c.h` | yes | little; **no SQL**, keys and bytes; one process opens a store at a time (memory) | no |
| RocksDB | GPL 2 or Apache 2.0 | 9.4 MiB and five compression libraries | `rocksdb/c.h` | yes | little; **no SQL** | no |
| LMDB | OpenLDAP 2.8 | 0.1 MiB | `lmdb.h`, plain C | yes | stores in embedded programs; **no SQL** | later, if someone brings a store |
| MySQL, MariaDB, the SQL | - | none | - | **no** | schema loading | later: a dialect |
| MySQL, MariaDB, a server | MariaDB Connector/C LGPL 2.1, `libmysqlclient` GPL 2 (memory) | 0.6 and 6.5 MiB | yes | yes | as PostgreSQL | later, when asked |

A key-value store would be the table `(key, value)` of bytes, and a value is
a document only when somebody says its format (`convert --decode` does this for
a value inside a document). Without a user with such a store, it is a
dependency and a security surface for nothing.

**The DuckDB dialect.** DuckDB 2.0.1 was given the four scripts that
`convert --to sql` wrote of one document: none loads as written. The
`postgres` scripts with `INSERT` load, with all rows, once the two `SET LOCAL`
lines are taken out; `--copy` still fails there, and the `sqlite` dialect fails
on a column without a type. So the dialect is small (the `postgres` writer
without those lines and without `COPY`), but it is not nothing, and it needs
its own test with values the sample did not have (large integers, reals,
bytes).

**MySQL and MariaDB** differ, from memory, in quoting of names (backticks
unless `ANSI_QUOTES`), backslashes in strings (escapes unless
`NO_BACKSLASH_ESCAPES`) and keys over `TEXT` columns (refused without a
length). Each is a way to load a value changed; it needs a server in CI.

## Draft cards

<a id="x-q1"></a>
## X-? - A path that `query` writes, `set` understands or refuses

* **id**: X-?
* **goal**: `codec set`, `codec unset` and `cf_docedit` never make a key out of a path written with `[n]`.
* **why**: `codec set e.yaml 'services[1].port' 82` adds the key `services[1]`; `query` prints exactly that spelling.
* **needs**: nothing
* **size**: small
* **version**: next
* **status**: open
* **decided**:
  * To choose (the maintainer's): read `[n]` as `.n`, or refuse it. A key that holds a bracket is still reachable by the quoted form, if one is defined.
* **files**: `lib/serialize` (`cf_docedit`), `tools/codec`, their tests, `docs/Tools.md` "Editing a document".
* **steps**:
  1. A test that shows the new key being made; see it fail.
  2. The rule; the same in every editor.
  3. The documents.
* **accept**: ACCEPT; the command above changes the element or exits with 2 and the file untouched.
* **stop if**: a documented use depends on brackets in a key.
* **docs**: `docs/Tools.md`; `CHANGELOG.md` "Fixed".
* **notes**: empty.

<a id="x-q2"></a>
## X-? - `UPDATE` of one document, comments kept

* **id**: X-?
* **goal**: `configforge query "UPDATE t SET c = <literal> [WHERE ...]" --source t=<file>[#sel]` shows the change, and with `--write` makes it, every comment kept.
* **why**: the query tools found read; none states that SQL changes a commented YAML or TOML file.
* **needs**: the card above
* **size**: medium
* **version**: next
* **status**: open
* **decided**:
  * Our parser reads `UPDATE`; SQLite only selects the rows; `cf_docedit` writes. SQLite never gets a writing statement.
  * One source, one file; literals and `NULL`; formats that have an editor; a database source is refused.
  * Without `--write`, the diff and exit 1 when something would change.
  * An absent member of a list element is refused, as `cf_docedit` refuses it.
  * All rows or none.
* **files**: `tools/query`, `docs/Tools.md`, tests under `tests/`.
* **steps**:
  1. Tests of the grammar and of refusals; see them fail.
  2. Rows that carry their paths.
  3. The edit and the diff.
  4. The documents.
* **accept**: ACCEPT; in YAML, TOML, JSON5 and INI files with comments only the changed values differ, byte by byte.
* **stop if**: a path of a selected row cannot be written for `cf_docedit` without loss.
* **docs**: `docs/Tools.md`, a decision.
* **notes**: `INSERT` and `DELETE` wait for editors that change a list's length, a card of its own.

<a id="x-q3"></a>
## X-? - Many files as one table

* **id**: X-?
* **goal**: `--source name=<pattern>[#sel]` is one table with a column `file`.
* **why**: the question across hosts or environments is which file differs.
* **needs**: nothing
* **size**: medium
* **version**: next
* **status**: open
* **decided**:
  * The tool expands the pattern itself, the same on every system; names sorted by bytes; a pattern with no file is exit 2.
  * The limits are of the run, not of one file.
  * Columns are the union of the members, NULL where a file lacks one. A member named `file` is exit 2.
* **files**: `tools/query`, `lib/platform` only if no directory walk is there, `docs/Tools.md`.
* **steps**:
  1. Tests; see them fail.
  2. The expansion and the column.
  3. `--emit-sql`'s manifest lists the files.
* **accept**: ACCEPT; the same output on Linux, Windows and macOS.
* **stop if**: the manifest cannot stay deterministic.
* **docs**: `docs/Tools.md`.
* **notes**: empty.

<a id="x-q4"></a>
## X-? - `convert --to sql --dialect duckdb`

* **id**: X-?
* **goal**: a script that DuckDB runs, of every document the `postgres` dialect takes.
* **why**: DuckDB is where people analyse; no library is needed to serve it.
* **needs**: nothing
* **size**: small
* **version**: next
* **status**: open
* **decided**:
  * The `postgres` writer without the `SET LOCAL` lines; `--copy` is refused.
  * Tested in CI with a pinned-by-name `duckdb` package, not linked into a tool.
* **files**: `tools/codec`, `tests/`, `docs/Tools.md`.
* **steps**:
  1. A test that loads the script into DuckDB; see it fail.
  2. The dialect.
  3. The values of D-315: reals, large integers, carriage returns, NUL.
* **accept**: ACCEPT; the document read back from DuckDB equals the one written.
* **stop if**: a value of D-315 cannot be held without loss.
* **docs**: `docs/Tools.md`, `CHANGELOG.md`.
* **notes**: empty.
