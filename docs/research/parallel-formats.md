# Research: which formats can be read in parallel

2026-12-27, at commit `46cb4201`. No speed was measured here; this is what each
format's bytes allow. Support is [Formats](../Formats.md); refusals marked
"tried" were run. Facts about formats the library does not read are from
memory of their specifications and were not checked.

## The two ways

* **Across documents.** A file has certain borders, so every format is equal:
  a job a file, and nothing to guess. What must be kept is the order of the
  messages and of the result.
* **Inside one document.** A piece must start where a value or a record surely
  starts, and know what surrounds it. Four kinds of answer:
  *record end* (a byte that means only that), *length* (each part says how long
  it is, so the borders are walked without reading the parts), *index or
  marker* (a footer, or a marker written for splitting), and *speculation*
  (read from a guess and check it later).

A **first pass** is reading that must finish before the pieces can start. A
length walk is one, a cheap one. Whatever the format, the caller's events (or
the one tree) come in document order on one thread, which bounds the gain.

## The card P-21-m

[P-21-m](../plan/P-measured.md#p-21-m) is right in its order: many files first,
then lines, then CSV with quotes, then a list in JSON, and the library starts no
thread. Four things to change in it:

1. **"One JSON value a line" has no reader.** ConfigForge does not read JSON
   Lines. The easiest case for cores is a format to add first.
2. **CSV with quotes needs no two-state scan.** The reader refuses a quote
   inside a bare field (tried), so in every file it accepts, an even number of
   quotes before a line end means the line end ends a record. Each piece counts
   its quotes, a sum over the pieces gives each one its state, then they are
   read. A doubled quote keeps the count even. Scanning for both states, as the
   card says, is as right and costs a second set of positions.
3. **"YAML: not at all" holds for one document only.** `---` and `...` at the
   start of a line cannot occur inside any scalar (YAML 1.2.2, document
   markers), so a stream of documents cuts with certainty. The reader refuses a
   second document today (tried), so this needs the stream first.
4. **The 64 MiB threshold is a guess to be measured.** A pool that the program
   lends is already running; the cost of a split is then far below the reading
   of a few MiB. Measurement 3 of the card should say the size, not assume it.

One thing to add to the card's measurements: CSV and TSV refuse a name twice
and the other readers refuse a key twice. Pieces cannot see each other's keys,
so that check, and line numbers in errors, cost something when the pieces are
joined.

## The table

"Here": R read, W write, - not read. "Verdict" is for one large document.

| Format | Here | Where it can be cut | First pass | Verdict |
| --- | --- | --- | --- | --- |
| JSON | RW | the commas of a large list, once quotes and depth are known; else speculation | yes: quotes, escapes, depth; itself parallel | possible, for lists |
| JSON Lines | - | record end: a line feed never occurs inside a value | no | best case |
| CSV, TSV without quoted line ends | RW | record end | no, but it must be known that there are none | easy |
| CSV, TSV with them | RW | a line end after an even number of quotes | a quote count, itself parallel | easy |
| YAML, one document | RW | speculation: indentation, scalars and anchors reach back | - | no |
| YAML, many documents | - | record end: `---` | no | good |
| TOML | RW | a `[header]` line outside multi-line strings and arrays | yes: strings and brackets; tables joined after | possible, little to gain: files are small |
| INI | RW | any line end (a value does not span lines: tried); a piece needs the last `[section]` | the sections' places | easy |
| `.properties` | R, edit | a line end not after an odd run of `\` | no: looks back locally | easy |
| XML | RW | speculation: `<` inside CDATA and comments, namespaces from above | yes | no |
| HTML | R (its data) | speculation: the tokenizer's state | yes, the whole reading | no |
| HCL, HOCON, KDL | R | speculation; HOCON merges and refers across the file | - | no |
| CBOR | RW | items have counts, not byte lengths: walk them | yes: a skip of every item | possible, gain small: the walk is much of the work |
| CBOR sequences (RFC 8742) | - | the same, no marker | yes | possible, small |
| MessagePack | RW | as CBOR | yes | possible, small |
| UBJSON | RW | as CBOR | yes | no |
| BSON | RW | length: every document and array says its bytes | walk of one level | good |
| Smile | RW | a shared name refers to an earlier one | yes, all of it | no |
| Ion (binary) | R | length on every value; the symbol table comes first | walk of one level | good |
| Bencode | R | strings have lengths, containers do not | a skip | small |
| Avro container | R, one record | marker: a sync marker after each block, made for splitting | no | good in the format; nothing here, since several records are refused |
| Protobuf, delimited | - (one message by schema: R) | length: a varint before each message | a walk | very good |
| FlatBuffers | R (schema) | offsets: any table is reached directly | no | good for large vectors |
| Cap'n Proto | R (schema) | offsets and segment table | no | good |
| Thrift | R (schema) | no lengths for structs | a skip | small |
| Property list, XML | R | as XML | yes | no |
| Property list, binary | R | index: an offset table at the end | no | good |
| Parquet | - | index: the footer lists row groups and columns | the footer | very good |
| ORC | - | index: footer and stripes | the footer | very good |
| Arrow IPC | - | length (stream) and footer (file) | the footer | very good |
| SQLite | store R; `query` R | pages; ranges of rowid, one connection a thread | no | good, and SQLite's to do |
| TLV | R (layout) | length, by the program's layout | a walk | good |
| gzip, one member | read | speculation only | - | no |
| gzip of many members, bgzip | read, by its source | marker: each member's header; bgzip says its length | bgzip: a walk | bgzip good |
| zstd frames, seekable zstd | read | length: frames are walked by block headers; seekable has a seek table | a walk | good with many frames |
| lz4 frame | read | length: each block; blocks may depend on the one before | a walk | good when independent |
| xz | read | index of blocks | the index | good with many blocks |

A compressed file is often the larger cost: unpacking the frames of a `.zst` on
several cores would help every format at once. One frame or one gzip member, as
the usual tools write them, cannot be split.

## Unsupported formats worth adding for this reason

1. **JSON Lines**: the JSON reader per line, a certain cut, and it is also the
   stream that `query` and log pipelines lack.
2. **Multi-document YAML**: the reader exists, the markers are certain, and
   Kubernetes manifests are written so. It needs a decision on what the
   documents become (a list, or a source each).
3. **Delimited Protobuf**: the schema reader exists; lengths give the borders.
4. **CBOR sequences**: little code on the CBOR reader; worth it for the format
   more than for cores, since the borders must be walked.

Parquet, ORC and Arrow split best of all and are not worth it here: they are
analysis formats, large to implement, and DuckDB reads them.

## Many documents

Commands that take several files today:

| Command | With `--jobs` |
| --- | --- |
| `codec check <file>...` | the first place: files share nothing, a line a file, the exit is the worst |
| `gen check ... <file>...` | good: one contract, read once, then a job a file |
| `diff --all <file>...` | reading in parallel; the comparison after |
| `combine <file> <file>...` | reading in parallel; merging in the list's order |
| `doctor history`, `blame`, `drift` (`--files-from`) | good: many reports, then one pass in order |
| `codec train <file>...` | little: reading only |

`convert`, `format`, `patch`, `redact`, `select`, `split` and `diff` of two
files take one or two files; `xargs -P` or a build system already runs many of
them, and a start of a process each is what `--jobs` would save. `query` takes
several sources and could read them in parallel, if its limits stay the run's.

In a tool, `--jobs` needs no library change where each job has its own arena
and its own error: print each job's messages whole, in the order of the list,
so that the output does not depend on which finished first.

## Draft cards

<a id="x-p1"></a>
## X-? - `--jobs` for the commands that check many files

* **id**: X-?
* **goal**: `codec check` and `gen check` read their files on `--jobs <n>` threads, with the output of one.
* **why**: a repository's configuration files are many and independent.
* **needs**: nothing
* **size**: medium
* **version**: next
* **status**: open
* **decided**:
  * The threads are the tool's, from `lib/platform`; the library starts none.
  * Without `--jobs`, one. Output and exit code are the same for every `n`.
  * A build without threads takes `--jobs 1` only and says so.
* **files**: `tools/codec`, `tools/gen`, `docs/Tools.md`, tests.
* **steps**:
  1. Measure `xargs -P` against one process for 1,000 small files; stop if the gain is not there.
  2. Tests of the order and of errors; see them fail.
  3. The option.
  4. The documents.
* **accept**: ACCEPT; byte-equal output for 1, 2 and 8 jobs on the same list.
* **stop if**: less than twice the speed on 4 cores.
* **docs**: `docs/Tools.md`, `CHANGELOG.md`.
* **notes**: empty.

<a id="x-p2"></a>
## X-? - JSON Lines, read

* **id**: X-?
* **goal**: `.jsonl` and `.ndjson` are read: a list `rows`, one member a line, as CSV is.
* **why**: a common format with no reader here, and the one that splits best.
* **needs**: nothing
* **size**: medium
* **version**: next
* **status**: open
* **decided**:
  * To choose (the maintainer's): the list's name, and whether a line must be an object.
  * The JSON reader reads each line; an error names line and column of the file.
  * Read only; writing is a later card.
* **files**: `lib/serialize`, the registry, `docs/Formats.md`, tests, fuzz.
* **steps**:
  1. Corpus and refusals as tests; see them fail.
  2. The reader over the JSON scanner, without a second copy of it.
  3. The documents.
* **accept**: ACCEPT; `query` and `convert` read it.
* **stop if**: the JSON scanner must be copied.
* **docs**: `docs/Formats.md`, `CHANGELOG.md`.
* **notes**: empty.

<a id="x-p3"></a>
## X-? - A stream of YAML documents

* **id**: X-?
* **goal**: `query` and `convert` take a file of several documents, on request.
* **why**: Kubernetes manifests are such files, and are refused today.
* **needs**: nothing
* **size**: medium
* **version**: next
* **status**: open
* **decided**:
  * To choose (the maintainer's): a list of documents, or a source a document. A configuration's sources go on refusing a second document (D-39).
* **files**: `lib/serialize` (the built-in YAML reader), `tools/`, docs, tests.
* **steps**: to be written when the choice is made.
* **accept**: ACCEPT; yaml-test-suite's multi-document cases.
* **stop if**: a configuration's reading changes.
* **docs**: `docs/Formats.md`, a decision.
* **notes**: empty.

<a id="x-p4"></a>
## X-? - The three measurements of P-21-m, on a prototype outside the library

* **id**: X-?
* **goal**: the numbers that open or close P-21-m: memory speed, the share of the caller's events, the cost of a split, and the size from which four cores win.
* **why**: the card's threshold is assumed; a prototype of the CSV cut is small.
* **needs**: nothing
* **size**: small
* **version**: next
* **status**: open
* **decided**:
  * A program under `bench/`: cut a CSV by the quote count, read the pieces on threads, count events.
  * No change of `lib/`.
* **files**: `bench/`, `docs/Performance.md`.
* **steps**:
  1. The program; equal event counts for 1 and 4 threads on fixtures with quoted line ends.
  2. The table on a quiet machine.
* **accept**: the table in the card's notes for 1, 2, 4 and 8 cores.
* **stop if**: fewer than 4 quiet cores are there.
* **docs**: `docs/Performance.md`.
* **notes**: empty.
