# The order of the plan

`docs/Plan.md`'s index lists the cards in the order in which this page first
names them (`scripts/work/index.py`). A card that is done is in
[Done.md](Done.md) and is not named here. The page of 2026-11-26, with every
module's cards, is in git: `git log -- docs/plan/Layout.md`.

## Open

1. {2.8.0} **what is left of the cards of 2026-12-25**, in this order:
   * Y-67, `$ref`, `uniqueItems` and `multipleOf` in a contract;
   * Y-68, a contract for tables whose names the user picks: the largest, last.

   These came out of a comparison with fifteen other libraries, feature by
   feature (2026-12-25). What it also found is the next version's.
* 2.9.0, in this order: Y-69 and Y-70, a map of structs in the program's own
  struct, Y-71, one under a key, Y-72, one table of a file, Y-73, a path
  relative to its file, Y-74, arguments and letters of the command line, Y-75,
  commands, Y-76, a program's struct written back, Y-77, a search up to the project's
  root, Y-78, a text for an
  absent key in a reference, Y-79, a function
  that decodes one text, Y-80, a profile's
  settings in the file itself, Y-81, a file that a
  value chooses, Y-82, texts for tables and
  commands, and hidden keys, Y-83, a null as
  absence, Y-84, relations
  within a list's tables, then the other ideas under
  "After 2.8.0" in `docs/Roadmap.md`, each with a card when its turn comes, then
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
