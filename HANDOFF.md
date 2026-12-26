# Handoff

State of 2026-12-25, after the review of PR 368, by Claude-Platform. Check each line against
the tree and the runs before you build on it. Delete this file in the commit
that finishes its last step (docs/Plan.md, "The loop").

## 1. 2.9.0: its last commit is on `claude/batch-18`, not yet on `dev`

The review of PR 368 (`dev` to `main`) found six faults in what 2.9.0 adds. They are
fixed with tests in `8f9aa1e5` and before it, and the six threads are answered. Do not
merge PR 368 while its head is `91dda46c`.

1. Full CI run 51865870429 and rehearsal 51865872724 are on `8f9aa1e5`. The rehearsal is
   green, and so is the run but for `valgrind`, where `unit.test_fuzz` passed its 120
   seconds on a slow runner (2.10.0 has 600): run the failed job once more. Then
   `git push origin 8f9aa1e5:dev` (a fast-forward), and PR 368 follows.
2. Merge PR 368 when `mergeable_state` is `clean` or `unstable`, never `blocked`.
3. The merge deletes `dev`: push it again from main's commit.
4. Tag main's commit v2.9.0 (below), note in issue 151, then remove the merged
   `claude/batch-18`.

Tags that do not exist yet, as far as last seen (v2.5.0 was the newest):

| Tag | Commit |
| --- | ------ |
| v2.6.0 | 29eac5afdcc0b8c3f55e215716d5ac3aa15ddcf5 |
| v2.7.0 | 605227838610fc67148698ec28667ae709cb7fc5 |
| v2.8.0 | 8fa666339480a32f99cba89334ccc9cefc064f55 |

This session's token may not push a tag nor delete a branch (403). SECURITY.md
holds: what the "Security" lines of an unreleased version are about is not
explained in public before the release.

## 2. 2.10.0: `claude/batch-19`, no PR yet

It has batch-18 merged into it, up to `8f9aa1e5`: merge again what 2.9.0 still gets.

Done, each with tests:

- **JSON**: numbers in one step where they fit (Lemire), escapes, white space
  and UTF-8 by words, the common separator first.
- **Loading a list of records with a contract**: 1000 records 4.05 to 2.33 ms,
  10,000 about 70 to 34 ms, peak memory 57.5 to 34 MB.
- **XML without expat**: `lib/serialize/src/xml.c` is a reader of our own, one
  pass, on by default. On the 4 MiB documents of bench/compare it is 2.5 to 11
  times as fast as it was over expat (array-huge 45 to 220 MiB/s, strings-plain
  265 to 2867, table-wide 7.7 to 66), and 1.2 to 4 times as fast as expat itself
  (the table is in D-306). Twelve million random documents gave the same events as the
  reader over expat; all that differs is letters of XML's fifth edition, which
  expat does not know. The old reader is `git show 8fa6663:lib/serialize/src/xml.c`.

- **TOML**: six shorter ways (D-307). Whole numbers, arrays and deep headers are read
  twice as fast, records by a quarter. Proven on 2.7 million random documents beside
  2.9.0's reader. bench/hard.json is still of 2.8.0: take it again with bench.yml's
  numbers before choosing the next document.

The whole suite passed after the last change, but for `gate.format.cmake` and
`gate.cmake.lint`, which fail on this machine only.

To do, in this order:

1. The version is 2.10.0 already, with its changelog, D-306 (XML), D-307 (JSON
   and lists of records) and 2.9's functions as `CF_API`. The next free decision
   is D-308.
2. bench/compare's numbers with the new XML reader: run bench.yml by hand
   (`-f sizes=1,16 -f publish=true`), then `scripts/bench/page.py`.
3. Checks. Made on this machine: clang-tidy, cppcheck, iwyu, the MISRA records, the
   parts alone, MinGW, i386 and arm, the small profiles, the SDK of each format. The
   strict UBSan build is quiet but for `unit.test_wrapper_cxx20`, which is the C++
   library's own `<format>` on this machine.
   Infer, s390x, the build without an OS and MSan with XML too; CI's Infer and MSan now
   see the XML reader. fuzz_xmldiff against the pinned libxml2: 1.76 million inputs, no
   difference without a reason. Not made: EVA, MSVC, and CI.
4. Then speed where a rival is ahead: TOML (nest-deep 41 MiB/s, table-wide 54,
   array-huge 92), JSON table-wide and escapes against yyjson, writing real
   numbers (Dragonbox or xjb tables). Keep a change only with 5% in its cell with
   both compilers and nothing else 1% worse. `bench/hard.json` and
   `scripts/bench/hard.py` hold the documents that resist.
5. Last before the release, always: bug hunt, CWE round, optimization round.

SQL stays as it is (the maintainer). Parked for the maintainer: the `-m` cards.
