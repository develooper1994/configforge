# Research: querying configuration sources

Design proposal, 2026-12-11. Not an implementation, a release commitment, or a
decision to add a dependency to the core.

## Why

A Doctor provenance report is already useful with jq. Keep those recipes.
Querying a report, however, is different from asking one question of a YAML
document, a CBOR payload, and a live database. The proposed tool reads the
original sources and presents their data as relations. It does not require a
JSON export, a custom query language, or a DuckDB installation. Tools such as
[sqlite-utils](https://sqlite-utils.datasette.io/en/stable/cli.html) already
join imported data with SQLite. The useful difference to demonstrate here is
direct use of ConfigForge's text and binary readers, with typed results and
original diagnostics.

## The command

```sh
configforge query ports.sql --source 'docs.services=services.yaml#services,inventory.registrations=postgres:inventory/registrations' --format table
```

`ports.sql` is positional. `--source` is singular: it can be repeated, take
a comma-separated list, or use both forms in one call. The forms bind sources
in order and are equivalent when given the same entries. Inside a quoted
argument, `\,` denotes a literal comma; other backslashes, including those
in Windows paths, are not escapes. Empty entries are errors. No separate
option or operating mode is needed for database, document, or key/value
sources. `--format` selects the output, not an input reader.

An entry is a locator, optionally prefixed by `name=` or `schema.name=`.
For a document the default table name is its file stem or the explicitly
selected collection name; for a database it is the selected relation name.
Unqualified names go in the default namespace. A collision is an error, with
both candidates named; a caller can resolve it with an alias. The document
selector after `#` is an adapter selector, not part of the SQL language.
A source profile may bind names and column mappings before invocation, so
`configforge query ports.sql --format table` is sufficient when all names
are known. A profile such as `inventory` refers to a configured connection;
credentials are not written into commands, queries, or exported bindings.

```sql
SELECT s.name, s.port AS configured_port, r.port AS registered_port
FROM docs.services AS s
LEFT JOIN inventory.registrations AS r ON r.name = s.name
WHERE r.name IS NULL OR r.port IS NULL OR r.port <> s.port
ORDER BY s.name;
```

In this example both sides have non-null unique names, and the configured
port is non-null. The query finds a missing registration, an unreported
port, or a different port. It does not rely on the result of `NULL <> 443`.
The same statement works if the source binding changes from YAML to TOML
or CBOR and the new binding presents the same columns and types.

## SQL and an optional extension

The public common contract is a documented read-only subset of standard
SQL, not a claim of full ISO SQL conformance. Start with projection,
predicates, joins, common aggregates, grouping, and ordering. Use
`FROM schema.table` and `JOIN` to select logical sources. Keep data source
locators and credentials outside portable SQL. Pin the supported subset
with positive and negative tests; do not expose a coordinator's dialect
as the compatibility contract merely because it happens to parse it.

Also offer an explicit, nonportable `source()` table-valued convenience:

```sql
SELECT d.path, d.type, d.value
FROM source('services.yaml#services') AS d
ORDER BY d.path;
```

By default this has a stable generic column set. Named, wide columns require
a mapping bound before the engine prepares the statement; a locator argument
alone does not give SQLite a different result schema after preparation.
The function uses the same bindings, codecs and permission checks as
`--source`; it is never an unrestricted file or network reader. See
[SQLite virtual tables and table-valued functions](https://sqlite.org/vtab.html).

Provide an export, for example `--emit-sql standard`, that returns:

1. A statement using the supported portable SQL subset. In the example,
   `source(...)` becomes a named relation in `FROM`.
2. A separate binding manifest for relation names, adapter and profile
   references, declared column types and typed parameters. The manifest
   contains no credentials. Replaying it must use the same access policy.

Lower extensions after parsing and binding, never by textual substitution.
Allow only equivalences with tests for nulls, types, collation and order.
Point to the offending expression when no lossless lowering is defined.
Emitting SQL does not transfer a file to another engine or make that
engine able to read a ConfigForge format; the target still needs the
named relations bound. Exports should be deterministic for the same plan.

## One provider contract

Resolve a source to a relation description, then open a bounded scan that
yields typed rows in batches. A descriptor records column names and types,
capabilities, and diagnostic identity. Sources share planning, limits and
error reporting; they need not implement identical operations internally.

| Source family | Proposed relation |
| --- | --- |
| JSON/JSON5/JSONC, YAML, TOML, INI, XML, Java properties, dotenv and CBOR | Read via existing codecs. A generic node view has `path, type, value, present`, with array position and container rows where the codec carries them. An explicit record mapping exposes typed columns. |
| Schema-driven TLV and custom codecs | Same view or mapped records, with the required layout supplied at binding. Unsupported structures retain their existing diagnostics. |
| ConfigForge image, replay report and SQLite settings store | Adapt their existing public snapshot, replay or store contracts. Source kind and provenance stay explicit; these are not arbitrary SQL databases. |
| SQLite, PostgreSQL, SQL Server, DuckDB and other SQL engines | Bind declared tables or views through a driver and discover their columns. Use the server only through an approved connection profile. |
| LevelDB and other key/value stores | Expose `key, value`; interpreting value bytes as a structure requires a declared codec or schema. LevelDB itself is [a key/value library](https://github.com/google/leveldb), not a SQL executor. |

Metadata may require the adapter to preserve structures that the effective
configuration key space would flatten away. For codecs, use the existing
document-event boundary (`cf_doc_sink`), including table and array events;
do not reconstruct the document from dotted keys or convert it through JSON.
See [formats and their limits](../Formats.md) and [the architecture](../Architecture.md).
“All formats” means a path for every supported reader and a test of the
shapes it actually represents. It does not mean inventing an array in a
format without arrays or claiming that unimplemented database drivers ship.

Validate explicit mappings at the boundary. Preserve text, integers, reals,
booleans, null and binary data that the source can represent. Distinguish
an absent field from explicit null in the generic view and when presence is
requested in a record projection. Do not silently round wide numbers or
decode binary as text. Range overflow or an unsupported value is an error
unless a declared lossless representation was chosen. Ordinary SQL evaluation
still has the coordinator's [type and affinity rules](https://sqlite.org/datatype3.html);
strict mapping is not a promise that SQL comparisons never coerce values.

## Execution and boundaries

1. Bind the declared sources and validate the schema. Build one logical
   plan for the statement. A candidate coordinator is optional, in-memory
   SQLite in the query CLI, with a per-source registered relation. The C89
   core and fixed-memory profiles do not gain a required dependency.
2. Read native document rows; send eligible, parameterized SQL scans to
   database providers. Push down projections or filters only when the
   provider can preserve null, type, collation and comparison semantics.
   Otherwise evaluate locally within budget or reject the query explicitly.
   Cross-provider joins, sorts and groups are coordinator operations until
   an equivalent alternative is proved. No mode switch in the command.
3. Publish results only after successful completion, within a bounded
   output policy. A missing table, failed connection, or unreadable document
   is an error, never an empty relation. Use explicit time, input, memory,
   result and remote-scan budgets with cancellation. Measure decoder,
   relation staging and SQL operators separately. Existing whole-buffer
   readers can still buffer input; this proposal makes no streaming claim.
4. Allow one read-only query at a time. The application opens permitted
   files and registered profiles; reject writes, attachment commands,
   extension loading, and unapproved functions or file access even when
   expressed inside a query. Use read-only connections, bound parameters,
   a [query authorizer](https://sqlite.org/c3ref/set_authorizer.html) and
   provider-side least privilege. Report source identity without leaking
   secrets. One query is not a distributed, transactional snapshot.

An effective-configuration relation with winning values and provenance
is a later source. Keep it distinct from inspecting one raw document.
Write operations, cross-source transactions, arbitrary vendor SQL execution
and a new SQL grammar are out of scope.

## Pilot and acceptance

These are prospective work slices, with no release assigned.

1. **Native document and SQLite pilot.** Bind equivalent YAML, TOML and
   CBOR fixtures with no intermediate JSON and join each against a real
   SQLite table. With configured values `same:443`, `changed:443`,
   `missing:443`, `unreported:443` and inventory values `same:443`,
   `changed:444`, `unreported:NULL`, return exactly `changed`,
   `missing`, `unreported` in that order. Check output types, not just text.
2. **Portable replay.** Exercise both standard names and `source()`.
   Compare extension results to exported SQL plus the bindings. Test
   absent versus null, text versus number, unmappable values, nested and
   empty containers, array indices, source-name collisions, quoted paths,
   both `--source` list forms, and unsupported SQL. Require safe refusal
   of write or unapproved access and explicit failures at resource limits.
3. **Remote proof.** Run the same query against PostgreSQL without editing
   the SQL. Verify that an eligible predicate reached the server, and that
   a case with different ordering or comparison semantics returns the same
   result with pushdown on and off, or is explicitly refused. Treat
   connection failure and timeout as errors. Add subsequent drivers and
   all-reader coverage from the same contract and fixture matrix.
4. **Measure the cost.** Compare the native pipeline with a staged import
   baseline using the same accepted results. Record peak memory by phase,
   elapsed time and bytes transferred. Retain a simpler bounded staging
   reference until any virtual-table optimization proves equivalent.
   Measured: [query-cost.md](query-cost.md).

The prototype is useful if it can answer a real cross-source question
without format-specific SQL or intermediate files. Do not count a passing
pilot as complete reader coverage or ship on a release milestone without
the corresponding acceptance evidence.
