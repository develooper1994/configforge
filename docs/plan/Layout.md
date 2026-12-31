# The order of the plan

`docs/Plan.md`'s index lists the cards in the order in which this page first
names them (`scripts/work/index.py`). A card that is done is in
[Done.md](Done.md) and is not named here. The page of 2026-11-26, with every
module's cards, is in git: `git log -- docs/plan/Layout.md`.

## Open

1. {2.16.0}, in this order (the maintainer, 2026-12-31: all of them in the next version): Q-17-m (jq programs), Q-19-m (tidying with the comments kept), Q-14-m (C code from a query), P-20 (speed, the weakest cells first), P-21-m (many cores). The features come first; the speed, P-20 and P-21-m, is done last, just before 2.16.0 is released (the maintainer, the same day).

2.15.0 has no card left: what is to do before their releases is in
`HANDOFF.md`.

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
