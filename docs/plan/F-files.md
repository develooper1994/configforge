# F - writing files, and safety

The library writes no file of its own today. This group is what writing
one needs, in the order it can be built: a file replaced whole or not at
all (F-1), a file the library owns and keeps what a user changed (F-2),
every operation on a file's data written back in its own format, keeping
the layout where the format has one (F-3, wave 6), and the drawing of the
references (F-4). The Roadmap's items are "A file written whole or not at
all", "An override file the library owns", "Every operation on a file's
data, written back in its format" (wave 6) and "The references drawn".

Each card is read cold against the tree, by someone who did not write it,
before it opens (docs/Plan.md, "Read again after the layout changes"). Line
numbers are those of the tree at 2395d65; a card that finds them moved
finds the symbol by name, and a symbol that is gone is a "stop if".

Five choices that were the maintainer's were decided on 2026-11-27 under the
maintainer's standing approval, each by its card's recommendation: the public
shape of the file write (F-1b), of the override source (F-2a) and of the
document edit (F-3j), the internal tier for the codec tool's edit commands
(F-3i: option A), and whether `doctor graph` is built (F-4b: only for a want
F-4a's filters do not meet). Each card's "decided" bullets hold the choice
and what was rejected; no card waits on an answer.

Decisions of this group: D-127 (a file replaced whole or not at all, F-1a),
D-128 (the override file, F-2a), D-129 (an edit is a splice, checked by
reading it back, F-3a), D-130 (what each editor does, F-3a), D-131 (TLV
written, F-3h), D-132 (`doctor graph`, F-4b).

---
