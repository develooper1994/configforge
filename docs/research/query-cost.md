# Research: what `configforge query` costs

Item 4 of "Pilot and acceptance" in [query.md](query.md), card Y-46,
D-246: the pilot's statement, run by the tool and run after importing the
document into a database first. It records a cost and gates nothing.

## What is compared

The statement of `query.pilot` - which configured services are missing from
the inventory or registered on another port - over the pilot's document with
more services in it, as YAML, TOML and CBOR, and an inventory in SQLite. Of
every hundred services three differ, so the answer is 3 rows in 100.

* **`configforge query`** reads the document with its own reader, copies the
  records and the inventory's table into SQLite in memory, and runs the
  statement there: one command.
* **Staged import** is what one does without it: `configforge codec convert`
  writes the document as JSON, the `sqlite3` shell imports that into a
  database file with `json_each`, and the shell runs the same statement over
  the file and the inventory: three commands and two files left behind.

Both give the expected rows, names, numbers and nulls, or no figure is
written.

Two things differ from the card. It named CSV as the staged form, which the
converter does not write; JSON is the nearest it has, and it keeps numbers
as numbers. It named 100,000 services as the largest size, which the tool
refuses: a source may have 100,000 nodes, a service is three, and the limit
is meant (D-246, "Safety"). 33,000 services are the most it takes.

## The figures

A phase's memory is the most the process held during it. The tool's phases
are those of `--stats`; the baseline's are its three processes, and its
elapsed time is their sum, starting each of them included. "Staged bytes"
are the values copied into the coordinator, or the JSON and the database
file.

<!-- query-cost -->

5 runs each, medians. Intel(R) Xeon(R) Processor @ 2.10GHz, Linux 6.18.44-fc-v5705, sqlite3 shell 3.45.1. Every reader buffers its whole input: no figure here is a claim about streaming.

| Services | Format | Document | Pipeline | Elapsed ms | Phases, ms | Peak MiB | Phases, MiB | Staged bytes |
| ---: | --- | ---: | --- | ---: | --- | ---: | --- | ---: |
| 1,000 | yaml | 39,010 | `configforge query` | 9 | 2 decode + 1 staging + 1 operators | 9.3 | 9.3 decode, 9.3 staging, 9.2 operators | 54,640 |
| 1,000 | yaml | 39,010 | staged import | 17 | 5 convert + 7 import + 4 query | 4.4 | 2.6 convert, 4.4 import, 4.4 query | 71,782 |
| 1,000 | toml | 48,000 | `configforge query` | 9 | 1 decode + 1 staging + 1 operators | 9.5 | 9.5 decode, 9.5 staging, 9.4 operators | 54,640 |
| 1,000 | toml | 48,000 | staged import | 16 | 6 convert + 6 import + 4 query | 4.5 | 2.9 convert, 4.5 import, 4.5 query | 69,782 |
| 1,000 | cbor | 30,013 | `configforge query` | 9 | 0 decode + 1 staging + 1 operators | 9.2 | 9.1 decode, 9.2 staging, 9.1 operators | 54,640 |
| 1,000 | cbor | 30,013 | staged import | 17 | 5 convert + 8 import + 4 query | 4.5 | 2.4 convert, 4.5 import, 4.4 query | 69,782 |
| 10,000 | yaml | 390,010 | `configforge query` | 29 | 9 decode + 8 staging + 6 operators | 12.5 | 12.5 decode, 11.9 staging, 10.2 operators | 546,400 |
| 10,000 | yaml | 390,010 | staged import | 43 | 19 convert + 15 import + 8 query | 7.8 | 7.8 convert, 4.9 import, 4.9 query | 639,870 |
| 10,000 | toml | 480,000 | `configforge query` | 33 | 12 decode + 8 staging + 6 operators | 15.6 | 15.6 decode, 12.9 staging, 11.1 operators | 546,400 |
| 10,000 | toml | 480,000 | staged import | 45 | 22 convert + 15 import + 7 query | 10.8 | 10.8 convert, 4.9 import, 4.8 query | 619,870 |
| 10,000 | cbor | 300,013 | `configforge query` | 24 | 5 decode + 7 staging + 5 operators | 11.8 | 11.8 decode, 11.8 staging, 10.1 operators | 546,400 |
| 10,000 | cbor | 300,013 | staged import | 34 | 13 convert + 14 import + 7 query | 6.9 | 6.9 convert, 4.9 import, 4.9 query | 619,870 |
| 33,000 | yaml | 1,287,010 | `configforge query` | 83 | 28 decode + 26 staging + 20 operators | 21.0 | 21.0 decode, 18.8 staging, 12.9 operators | 1,803,120 |
| 33,000 | yaml | 1,287,010 | staged import | 104 | 52 convert + 33 import + 16 query | 21.4 | 21.4 convert, 7.2 import, 6.8 query | 2,110,310 |
| 33,000 | toml | 1,584,000 | `configforge query` | 98 | 44 decode + 25 staging + 19 operators | 33.6 | 33.6 decode, 19.3 staging, 13.3 operators | 1,803,120 |
| 33,000 | toml | 1,584,000 | staged import | 122 | 74 convert + 33 import + 16 query | 33.6 | 33.6 convert, 7.1 import, 6.9 query | 2,044,310 |
| 33,000 | cbor | 990,013 | `configforge query` | 68 | 14 decode + 25 staging + 20 operators | 18.7 | 18.6 decode, 18.7 staging, 12.8 operators | 1,803,120 |
| 33,000 | cbor | 990,013 | staged import | 85 | 37 convert + 32 import + 17 query | 18.7 | 18.7 convert, 7.1 import, 6.8 query | 2,044,310 |

<!-- /query-cost -->

## What they say

* The tool takes four fifths of the baseline's time at the largest size and
  half at the smallest, where starting three processes is most of the
  baseline.
* Reading the document sets the peak of both, by the same reader, so at
  33,000 services both hold the same. Below that the tool holds more, the
  coordinator and the reader being in one process: 9 MiB against 4.5 for
  1,000 services. Memory is no reason to prefer it.
* TOML costs the most to read, CBOR the least, in time and in memory.
* The tool leaves no file behind, and a refused value is named by its path
  in the document. The baseline's import kept no such thing, and would take
  a port that is a word as text.
* The first measurement showed more than half the tool's time in staging:
  every row was a transaction of its own. One for all took staging from 66
  ms to 25 at 33,000 services, and the run from 124 ms to 83 for YAML. The
  table is the one after it.

## Made by

```sh
cmake --preset full && cmake --build --preset full
python3 scripts/bench/query_cost.py --bin build-full/tools/bin
```

on a quiet machine with the `sqlite3` shell (3.38 or later, for `->>`) and
GNU `time`. The raw figures are in `scripts/bench/query_cost.json`. The
staging copy stays the reference: a virtual table replaces it only by a card
that shows the same rows and a gain against this table.
