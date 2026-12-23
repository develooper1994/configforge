# JSON reading modes: full tree, SAX-style events, projection, byte index

A Python 3.12.16 design probe, not a ConfigForge C implementation or a
comparison against other parsers. All four modes use the same scanner,
validate UTF-8 and grammar within the pilot's limits on the first pass,
and select server.port with last-key-wins semantics.

- DOM builds all containers and values before selecting.
- SAX-style scans and decodes all scalar tokens without storing an entire
  tree; only the selected subtree is materialized when needed.
- Validating projection scans the entire document but skips materializing
  unrelated values and irrelevant property names.
- Index construction does a validating projection to capture one exact byte
  range. Subsequent lookup reads that range from the same owned fixture.
  File identity/size/timestamps reject an ordinary changed file; they are not
  authentication. Reuse requires a trusted immutable snapshot. An arbitrary
  cached index is not validation of a new file. Prototype-only input is read
  into a byte buffer; this is not a bounded-memory streaming implementation.

Run python3 probe.py test, python3 crosscheck.py and python3 bench.py.
61 directed checks include duplicates and replaced objects, missing vs null,
escapes, corruption outside the projection, and an edited-file index rejection.
An independent json.loads oracle checked 1028 positive results, and all four
paths rejected trailing invalid content for 1028 negative comparisons.

Linux AMD EPYC 9V74, warm filesystem, per-mode fresh process; two generated
seeds per size, shuffled order, one warm-up round omitted and five measured
rounds per seed. The results below are medians; CPU is not wall clock. RSS is
whole process peak including bootstrap. Index queries are warm within a process
(100 samples per trial); bytes are application-level requests, not physical disk
I/O. Generated fixture files are not committed.

| Fixture | Mode | First CPU ms | Peak RSS MiB | Query bytes after first pass |
| --- | --- | ---: | ---: | ---: |
| ~28 KiB | DOM | 2.58 | 11.25 | full document |
| ~28 KiB | SAX-style | 2.40 | 11.25 | full document |
| ~28 KiB | Projection | 1.27 | 11.25 | full document |
| ~28 KiB | Index | 1.18 | 11.25 | 4 |
| ~6.82 MiB | DOM | 540.76 | 34.75 | full document |
| ~6.82 MiB | SAX-style | 516.51 | 18.00 | full document |
| ~6.82 MiB | Projection | 264.59 | 18.00 | full document |
| ~6.82 MiB | Index | 265.18 | 18.00 | 4 |

An indexed warm lookup took about 3.5 microseconds median in this probe;
creating the index required reading the entire document. This is not a
claim about production overhead or fresh-process query latency. No small-file
memory advantage was measured.

Next native experiment: use ConfigForge's strict JSON scanner and existing
event-sink boundary. Compare exact current diagnostics and output, include
escaped and duplicate keys, invalid data after the selection, number/UTF-8
semantics, hashes/versioning on the immutable source, allocation pressure,
multiple selected paths, and incremental IO. Do not ship parser defaults or
unvalidated skips from this prototype.
