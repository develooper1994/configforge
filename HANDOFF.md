# Handoff

State of 2026-12-26, by Claude-Platform. Check each line against the tree and the runs
before you build on it. Delete this file in the commit that finishes its last step
(docs/Plan.md, "The loop").

## 1. 2.9.0

`dev` is at `f760e9d6`: PR 369, 370 and 371 are in it, and its tree had a green full CI
(run 51911869128). PR 368 takes it to `main`. The third review of PR 368 found three
faults more (a NaN over a float, a list emptied in the same edit, a null for a .NET
property that takes none); `claude/bold-bell-vnym56` has their fixes.

1. Its PR green, the full CI too: merge it to `dev`.
2. Merge PR 368 when `mergeable_state` is `clean` or `unstable`, never `blocked`. The
   merge deletes `dev`: push it again from main's commit.
3. The tags, by whoever may push them (a cloud session gets 403): v2.6.0 `29eac5af`,
   v2.7.0 `60522783`, v2.8.0 `8fa66633`, then v2.9.0 on main's new commit.

## 2. 2.10.0

`claude/batch-19`, no PR yet; its own `HANDOFF.md` says what is done (a faster JSON
reader, lists of records, XML without expat, TOML) and which checks are not made (EVA,
MSVC, CI). PR 369 merges into it without a conflict, and the suite passes there. Take
that file's text for its part when the two meet, but for the order of its step 4:

- TOML and INI have no rival ahead that was seen. tomlc17 refuses the documents it seemed
  to win ("array too large", "too many key parts"), and inih refuses `records`; the time
  to a refusal was counted as a speed. `scripts/bench/hard.py` no longer does.
- What is left is JSON beside simdjson, measured at 4 MiB with GCC on `claude/batch-19`:
  `whitespace` 1.6 of 9.3 GiB/s, `strings-utf8` 0.8 of 5.1, the others about a half. Beside
  yyjson: `nest-deep` 126 of 332 MiB/s, `table-wide` 540 of 1027. Start with those.

The `-m` cards of the plan wait for the maintainer; no other card is open.
