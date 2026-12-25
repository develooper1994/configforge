# C - for the people who change configuration (continued)

Five of the Roadmap's items for the people who change configuration: a profile
chosen by name, a read of a key the contract does not have, a value migrated
and not only renamed, a running program asked for its report, and a program's
files where its platform keeps them. The cards C-1 to C-6 (diff of arrays of
arrays, durations and sizes, the PR comment's contract, drift's remainder,
textconv, help and completions) are written at the same time by another hand;
none of these cards needs one of them. Each card is read cold
against the tree before it opens (docs/Plan.md, "Read again after the layout
changes"); a line number below is the tree of 2395d65.

Shared by every card here:

* A new function of the library comes in as `CF_EXPERIMENTAL(2, 1)` (D-89),
  not as `CF_API`: the shape of what a first user needs is often only right
  after it. The card says which names, and `cmake/configforge.experimental.symbols`
  gets them from `cmake -DSRC=. -DWRITE=ON -P cmake/gates/GateAbi.cmake` (the
  diff of that file and of `cmake/configforge.internal.symbols` is checked
  against the names the card lists). A function the tests call and no program
  should is declared `CF_API` inside `#if CF_INTERNAL_API` (D-51, D-88) and
  lands in the internal list the same way.
* A new `.c` file is added to its component's `SOURCES` and to
  `scripts/generate/amalgamate.py:62-81` (one translation unit: every `static`
  name in it carries the file's prefix, so that it cannot meet another file's).
* The closing steps of every card, in this order, on Linux: `python
  scripts/work/work.py format`; `cmake -P scripts/generate/codemap.cmake`;
  `cmake -P scripts/generate/apiref.cmake`; `git add -A`. Where a card adds a
  `.c` file to `lib/`, also `ctest --preset misra -R gate.misra` where
  cppcheck is installed: a report in the new file is fixed, or recorded as
  `backlog` by the gate's own `-DWRITE` (D-112), and the diff of
  `docs/compliance/deviations.txt` is part of the commit.
* The dev loop inside a step: `cmake --preset default && cmake --build --preset
  default -j && ctest --test-dir build -R <name> --output-on-failure`. The
  card is accepted by ACCEPT, not by this.
