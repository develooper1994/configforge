# The order of the plan

`docs/Plan.md`'s index lists the cards in the order in which this page first
names them (`scripts/work/index.py`). A card that is done is in
[Done.md](Done.md) and is not named here. The page of 2026-11-26, with every
module's cards, is in git: `git log -- docs/plan/Layout.md`.

## Open

2.16.0: the writers of the formats that describe themselves;
then speed again, and the release by `HANDOFF.md`.

2.17.0: the writers that need a schema or make one are done (W-6 to W-9);
then speed, reading first and writing after it, and the release.

2.18.0: the formats of a build in one list (D-342, done); an option and a
list of the same kind for every source (Y-85, done). Then the programs become plain
users of the SDK (Y-86), configuring and compiling get quicker (Y-87), and
rounds of shared code and speed go on to its end (Y-88, Y-89).

2.19.0: no new feature. It gathers gains in speed and changes until they are
worth an update (docs/Maintaining.md, "Versions"), by Y-90.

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
| 2.9.0 | what other libraries have: maps of structs, commands, a file chosen by a key, a struct written back; one load faster than theirs |

## Waits on the maintainer (written once; no session discusses them again)

Each has the status `parked: not now` or `parked: when asked`, and needs the
maintainer's own accounts, repository settings, hardware or word: Y-50-m
(OpenZL), G-12-m (the posting), M-37-m (the repository), L-30-m (MISRA C++),
L-17-m, L-19-m, P-15-m, M-19-m, M-23-m, M-25-m, M-29-m, M-30-m, G-9-m, M-38-m
(the release day of 2.2.0). The SIMD backend as a library of its own and the GPU
are not cards.
