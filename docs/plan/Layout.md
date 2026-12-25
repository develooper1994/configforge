# The order of the plan

`docs/Plan.md`'s index lists the cards in the order in which this page first
names them (`scripts/work/index.py`). A card that is done is in
[Done.md](Done.md) and is not named here. The page of 2026-11-26, with every
module's cards, is in git: `git log -- docs/plan/Layout.md`.

## Open

1. {2.8.0} **what was noted for after 2.7.0** (cards of 2026-12-25), in the
   order to do them:
   * X-28, TOML numbers of any length: small, and a valid document is refused today;
   * X-27, the codec tool reads by a schema: the library has it all, and
     only the tool changes;
   * Y-57, `cf_field` with a list of values and the program's own check: the
     next card is built the way it is;
   * Y-58, `cf_field` with a list of structs: after Y-57;
   * Y-60, an array of tables from `gen build --target c`: an empty one is refused
     since 2.7.0, and nothing waits for the rest;
   * Y-61, an array of tables in the draft of `gen schema --from`: small;
   * Y-59a, lists in the C++ structs that `gen` writes: it makes the shape;
   * Y-59b, the same for Rust and Python: after Y-59a;
   * P-18a, whole libraries compared, the harness and libconfig: after Y-58, so
     that it measures the one-struct call as it will stay;
   * P-18b, libucl, libConfuse and the page: after P-18a;
   * X-29, Protocol Buffers extensions: last of the formats, since the fewest will ask for it;
   * Y-62, Doctor holds a report to a contract: the last idea of 2026-11-05 that
     was not built;
   * Y-64, at most one of several keys: small;
   * Y-63, an environment variable of a chosen name: decided in D-06, not built;
   * Y-65, an include that may be absent, and one of several files;
   * Y-66, a text in a contract has a format;
   * Y-67, `$ref`, `uniqueItems` and `multipleOf` in a contract;
   * Y-68, a contract for tables whose names the user picks: the largest, last.

   These came out of a comparison with fifteen other libraries, feature by
   feature (2026-12-25). What it also found is the next version's.
* 2.9.0, in this order: the ideas under "After 2.8.0" in `docs/Roadmap.md`,
  each with a card when its turn comes, then
   * P-19, one load faster than every other library's: what P-18b showed, and
     after every feature.

A new card is named here, under its version, when it is written.

## Interim releases

Tags stay the maintainer's.

| Version | Scope |
| ------- | ----- |
| 1.9.0 | the work tools, the options with defaults, the file layer |
| 2.0.0 | the error model, and what 2.0 breaks |
| 2.1.0 | configuration for the people who change it |
| 2.2.0 | `gen build`, and serialization: one table, correct |
| 2.3.0 | compression |
| 2.4.0 | files written back, the stream and the ways to read |
| 2.5.0 | one struct in one call, and more formats |
| 2.6.0 | formats by a schema, the contract of a list's tables, distribution |
| 2.7.0 | the MISRA backlog worked down, and `CF_WITH_MEMBERS` |
| 2.8.0 | schemas in the codec tool, lists in the structs of C and of `gen`, whole libraries compared |

## Waits on the maintainer (written once; no session discusses them again)

Each has the status `parked: not now` or `parked: when asked`, and needs the
maintainer's own accounts, repository settings, hardware or word: Y-50-m
(OpenZL), G-12-m (the posting), M-37-m (the repository), L-30-m (MISRA C++),
L-17-m, L-19-m, P-15-m, M-19-m, M-23-m, M-25-m, M-29-m, M-30-m, G-9-m, M-38-m
(the release day of 2.2.0). The SIMD backend as a library of its own and the GPU
are not cards.
